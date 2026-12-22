/* Right-stick camera (Controls > Right-stick camera; docs/SUBSYSTEMS.md, "Camera", the gameplay camera).
 *
 * The game's camera object (vtable 0x1CED08) has modes (+0x208; per-mode handler tables at 0x21B034 / 0x21B070 /
 * 0x21B0AC); mode 3 follows the skater. Its eye is at +0x20C and what it looks at (the skater) at +0x218. Each frame
 * its slot 2 (0xA3150) copies them into the fields the game draws and steers by, and works out the view's heading
 * (+0x228). Standing still, the game has its own look-around (mode 13 and on, 0xA5260), which reads the skater's
 * dead-zoned right stick (skater +0x8CC across, +0x8C8 up and down; the skater is [[camera+0x24]+0x24]).
 *
 * Slot 2 first runs the mode's post step (table 0x21B0AC; mode 3's is 0xA69A0), then copies. Mode 3 is a tether:
 * each frame it wants the eye 33-38 units from the skater along the line to where its eye already was (+0x1E4, kept
 * from frame to frame; 0xA3C00), moves 20% of the way there, and keeps it out of walls. It never looks at the
 * skater's facing, so it trails round only as it's dragged, and never moves by itself.
 *
 * ReJet wraps mode 3's post step. Before it, the right stick turns the tether round the skater, so the game keeps the
 * camera where it's put (and out of walls) as its own. After it, the up-and-down tilt (the game sets the height each
 * frame) goes on the eye for the copy only, and slot 2's wrapper puts the game's eye back. Auto recentre (off unless
 * chosen) swings the tether behind the skater after 3 s without the right stick, using the game's own steering lock
 * (camera +0x234/+0x238, as LT's recentre does: 0xA671D, 0xA8230) so holding a direction keeps it until let go.
 * Runs on the game's thread. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>

#include "camera.h"
#include "camkit.h"
#include "d3d/d3d.h"
#include "kernel.h"
#include "photo.h"
#include "settings.h"
#include "disc.h"

#define CAMERA_FINISH_SLOT GA(0x1CED10u) /* vtable 0x1CED08, slot 2 */
#define CAMERA_FINISH GA(0xA3150u)
#define FOLLOW_POST_SLOT GA(0x21B0B8u) /* the post-step table 0x21B0AC, mode 3 */
#define FOLLOW_POST GA(0xA69A0u)
#define CAM_MODE 0x208
#define CAM_EYE 0x20C
#define CAM_TARGET 0x218
#define CAM_OWNER 0x24
#define CAM_SMOOTH_EYE 0x1E4 /* the eye mode 3 keeps from frame to frame (its tether) */
#define CAM_HEADING 0x228    /* the view's heading, worked out by the finish (binary angle, 0x10000 a turn) */
#define CAM_STEER_LOCK 0x234 /* steering keeps this heading while +0x238 is set, until the stick is let go */
#define CAM_STEER_LOCKED 0x238
#define PLAYER_POS 0xCA4     /* the skater's position, in the camera's owner */
#define PLAYER_FACING 0xCC0  /* and the way they face (binary angle) */
#define SKATER_PAD 0x8AC     /* which player, in the skater's input: its pad is PAD_PORT[this] */
#define PAD_PORT GA(0x21B270u)
#define PAD_STICK_L GA(0x2586B8u) /* the left stick's push, 0..1, per pad (0x40 apart) */
#define CAM_NEARBY 0xBC     /* the geometry near the skater that mode 3 gathers each frame (within its 38 units) */
#define AREA GA(0x236588u)      /* the area's collision */
#define SEGMENT_TEST GA(0x18230u)
#define NEAREST_HIT GA(0x19480u)
#define CAMERA_MASK 0x33B7u /* what the game's camera keeps out of */
#define SKATER_STICK_X 0x8CC
#define SKATER_STICK_Y 0x8C8
#define MAX_CAMERAS 4 /* split screen: one each */

typedef void(__fastcall *FinishFn)(void *self, void *edx_unused);
static FinishFn g_finish, g_post;
static int g_forced; /* photo mode has the camera in mode 3 for this call (camera_finish) */
#define STALE_FRAMES 30 /* a camera not seen for this long is gone (an area change): a new one there starts fresh */
static struct {
    void *cam;
    long seen; /* the frame it last ran */
    CamOrbit o;
} g_cams[MAX_CAMERAS];

static CamOrbit *orbit_for(void *cam)
{
    int free_slot = -1;
    long now = (long)d3d_frame();
    for (int i = 0; i < MAX_CAMERAS; i++) {
        if (g_cams[i].cam == cam) {
            if (now - g_cams[i].seen > STALE_FRAMES) /* the same address, but a new camera */
                memset(&g_cams[i].o, 0, sizeof g_cams[i].o);
            g_cams[i].seen = now;
            return &g_cams[i].o;
        }
        if (!g_cams[i].cam && free_slot < 0)
            free_slot = i;
    }
    if (free_slot < 0) { /* cameras come and go with areas: reuse the oldest */
        memmove(&g_cams[0], &g_cams[1], sizeof g_cams[0] * (MAX_CAMERAS - 1));
        free_slot = MAX_CAMERAS - 1;
    }
    g_cams[free_slot].cam = cam;
    g_cams[free_slot].seen = now;
    memset(&g_cams[free_slot].o, 0, sizeof g_cams[free_slot].o);
    return &g_cams[free_slot].o;
}

static float rate(void)
{
    static const float RATES[] = {0.025f, 0.045f, 0.07f}; /* radians a frame at full stick: about 85, 155, 240 deg/s */
    int i = g_settings.camera_speed;
    return RATES[i < 0 ? 0 : i > 2 ? 2 : i];
}

typedef int(__fastcall *SegmentFn)(void *area, void *edx, void *nearby, const float *from, const float *to,
                                   void *hits, DWORD mask, DWORD all);
typedef int(__stdcall *NearestFn)(void *hits, unsigned char **best);

/* Keeps the tilted eye out of walls the way the game keeps its own (0xA68A5): a segment from the skater to the eye
 * against the geometry the camera gathered; on a hit the eye goes to the nearest hit point. */
static void keep_out_of_walls(unsigned char *cam, float eye[3])
{
    DWORD hits[16] = {0};
    unsigned char *best = NULL;
    const float *at;
    if (!((SegmentFn)(UINT_PTR)SEGMENT_TEST)((void *)(UINT_PTR)AREA, NULL, cam + CAM_NEARBY,
                                             (const float *)(cam + CAM_TARGET), eye, hits, CAMERA_MASK, (DWORD)-1))
        return;
    at = ((NearestFn)(UINT_PTR)NEAREST_HIT)(hits, &best) ? (const float *)(best + 0x50) : (const float *)(best + 0x2C);
    if (best)
        memcpy(eye, at, 3 * sizeof *eye);
}

/* The camera being finished, and its eye as the game left it (put back after the copy). */
static unsigned char *g_turned;
static float g_saved[3];

/* Auto recentre: swings the tether behind the skater; holding a direction keeps steering by the old view. */
static void recentre(CamOrbit *o, unsigned char *cam, unsigned char *owner, unsigned char *skater)
{
    float *tether = (float *)(cam + CAM_SMOOTH_EYE);
    const float *pos = (const float *)(owner + PLAYER_POS);
    float behind = (float)(*(const int *)(owner + PLAYER_FACING) & 0xFFFF) * (6.2831853f / 65536.0f) + 3.1415927f;
    float off = behind - camkit_angle(tether, pos);
    unsigned port = *(const unsigned *)(skater + SKATER_PAD);
    while (off > 3.1415927f)
        off -= 6.2831853f;
    while (off < -3.1415927f)
        off += 6.2831853f;
    int lock = camkit_recentre_lock(o, off); /* once a swing, and it notes when one ends */
    if (off < CAMKIT_SWING_DONE && off > -CAMKIT_SWING_DONE && o->pitch == 0)
        return;
    if (lock && port < 4 && *(const DWORD *)(cam + CAM_STEER_LOCKED) == 0 &&
        *(const float *)(UINT_PTR)(PAD_STICK_L + ((const DWORD *)(UINT_PTR)PAD_PORT)[port] * 0x40) > 0) {
        *(DWORD *)(cam + CAM_STEER_LOCK) = *(const DWORD *)(cam + CAM_HEADING);
        *(DWORD *)(cam + CAM_STEER_LOCKED) = 1;
    }
    camkit_toward(tether, pos, behind, CAMKIT_RECENTRE_SHARE);
    o->pitch -= o->pitch * CAMKIT_RECENTRE_SHARE;
    if (o->pitch < 0.001f && o->pitch > -0.001f)
        o->pitch = 0;
}

/* Mode 3's post step (the first thing the finish runs): the turn goes on the tether before it, the tilt after. */
static void __fastcall follow_post(void *self, void *edx)
{
    unsigned char *cam = (unsigned char *)self, *owner, *skater;
    float *eye = (float *)(cam + CAM_EYE), sx, sy, turn;
    CamOrbit *o;
    if (!(owner = *(unsigned char **)(cam + CAM_OWNER)) || !(skater = *(unsigned char **)(owner + CAM_OWNER))) {
        g_post(self, edx);
        return;
    }
    if (photo_camera(cam, (const float *)(owner + PLAYER_POS)) || g_forced) /* photo mode's free camera instead; */
        return; /* in another mode, the frame photo mode ends leaves the game's camera as photo mode put it back */
    o = orbit_for(self);
    if (g_settings.camera) {
        sx = *(const float *)(skater + SKATER_STICK_X), sy = *(const float *)(skater + SKATER_STICK_Y);
        if (g_settings.camera_invert_x)
            sx = -sx;
        if (g_settings.camera_invert_y)
            sy = -sy;
        turn = camkit_step(o, sx, sy, rate());
        if (turn != 0)
            camkit_turn((float *)(cam + CAM_SMOOTH_EYE), (const float *)(owner + PLAYER_POS), turn);
        else if (g_settings.camera_recentre && o->idle >= CAMKIT_RECENTRE_FRAMES)
            recentre(o, cam, owner, skater);
    }
    g_post(self, edx);
    if (!g_settings.camera || o->pitch == 0)
        return;
    memcpy(g_saved, eye, sizeof g_saved);
    camkit_tilt(o, g_saved, (const float *)(cam + CAM_TARGET), eye);
    keep_out_of_walls(cam, eye);
    g_turned = cam;
}

/* The finish copies the (tilted) eye into what's drawn and steered by; then the game's own eye goes back, so its
 * follow logic never sees the tilt. */
static void __fastcall camera_finish(void *self, void *edx)
{
    int *mode = (int *)((unsigned char *)self + CAM_MODE), was = *mode;
    g_turned = NULL;
    /* photo mode's camera goes in mode 3's post step: grinding, wall rides and the like use other modes, so for
     * this call the camera is in mode 3, and its own mode is back straight after */
    if (photo_wanted() && was != 3 && *(void **)((unsigned char *)self + CAM_OWNER))
        *mode = 3, g_forced = 1;
    g_finish(self, edx);
    *mode = was;
    g_forced = 0;
    if (g_turned == (unsigned char *)self)
        memcpy(g_turned + CAM_EYE, g_saved, sizeof g_saved);
    g_turned = NULL;
}

static int wrap_slot(UINT_PTR at, UINT_PTR expect, void *with, void **orig)
{
    void **slot = (void **)at;
    DWORD old;
    if ((UINT_PTR)*slot != expect)
        return 0;
    *orig = *slot;
    VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &old);
    *slot = with;
    VirtualProtect(slot, sizeof *slot, old, &old);
    return 1;
}

int camera_install(void)
{
    if (g_finish)
        return 1;
    if (*(const UINT_PTR *)(UINT_PTR)CAMERA_FINISH_SLOT != CAMERA_FINISH ||
        *(const UINT_PTR *)(UINT_PTR)FOLLOW_POST_SLOT != FOLLOW_POST) {
        log_printf("camera: the camera's code isn't where expected; no right-stick camera\n");
        return 0;
    }
    wrap_slot(FOLLOW_POST_SLOT, FOLLOW_POST, (void *)follow_post, (void **)&g_post);
    wrap_slot(CAMERA_FINISH_SLOT, CAMERA_FINISH, (void *)camera_finish, (void **)&g_finish);
    return 1;
}
