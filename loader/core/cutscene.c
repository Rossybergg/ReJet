/* Hold Start to skip a cutscene (docs/SUBSYSTEMS.md, "Cutscenes"). No setting: not holding Start leaves the game as
 * it was (the user, 2026-12-15).
 *
 * The game plays its cutscenes (story scenes, and the fly-over that opens an area) as a task object (vtable 0x1C5668,
 * update 0x23C20, the cutscene's number at +0x8C) that moves the camera with captions and narration while the flow
 * waits; entering an area, the flow (state 18, 0x52CA0) starts its fly-over this way. The game ends a cutscene at the
 * end of its path, or early when A or Start is pressed (bits 0x04 / 0x01 of the buttons pressed this frame, 0x258788),
 * but only if the cutscene's "seen" bit is set in the progress object (0x1F5C50 + 0x34CC, a bit per cutscene): so a
 * first viewing can't be skipped. Either way the end is 0x1E890, which sets that bit, fades, frees the task and lets
 * the flow go on.
 *
 * ReJet wraps the update (its vtable slot) and, once Start has been held for PADKIT_SKIP_FRAMES, shows the update what
 * its own skip looks for: the seen bit (which its ending sets anyway) and Start pressed, for that call only. The
 * game's own code then ends the cutscene its own way. Runs on the game's thread, inside its update. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "cutscene.h"
#include "d3d/d3d.h"
#include "input/padkit.h"
#include "kernel.h"
#include "disc.h"

#define CUTSCENE_UPDATE_SLOT GA(0x1C5678u) /* vtable 0x1C5668, slot 4 */
#define CUTSCENE_UPDATE GA(0x23C20u)
#define CUTSCENE_NUMBER 0x8C
#define PROGRESS_SEEN GA(0x1F911Cu) /* the progress object 0x1F5C50 + 0x34CC: a seen bit per cutscene (512) */
#define PAD_PRESSED GA(0x258788u)   /* the active controller's buttons pressed this frame (one frame each) */
#define PAD_HELD GA(0x258780u)      /* and held down (0x25878C: let go this frame) */
#define PAD_START 0x01u

typedef void(__fastcall *UpdateFn)(void *self, void *edx_unused);
static UpdateFn g_update;
static volatile LONG g_frame;  /* the frame a cutscene last updated (0: none yet) */
static void *g_scene_obj;      /* the cutscene it was */
static DWORD g_scene;          /* and its number */
static PadSkip g_skip;         /* the hold (padkit_skip: one hold, one cutscene) */

static void __fastcall cutscene_update(void *self, void *edx)
{
    LONG frame = (LONG)d3d_frame();
    DWORD *pressed = (DWORD *)(UINT_PTR)PAD_PRESSED, scene = *(const DWORD *)((const unsigned char *)self + CUTSCENE_NUMBER);
    int fresh = frame - g_frame > 2 || self != g_scene_obj || scene != g_scene; /* another cutscene */
    g_frame = frame ? frame : 1;
    g_scene_obj = self, g_scene = scene;
    if (padkit_skip(&g_skip, fresh, (*(const DWORD *)(UINT_PTR)PAD_HELD & PAD_START) != 0) && scene < 512) {
        DWORD before = *pressed, *seen = (DWORD *)(UINT_PTR)PROGRESS_SEEN + (scene >> 5);
        static LONG logged = -1;
        if (logged != (LONG)scene) {
            logged = (LONG)scene;
            log_printf("cutscene: Start held: cutscene %lu skipped the game's way, frame %ld\n", scene, frame);
        }
        *seen |= 1u << (scene & 31);
        *pressed = before | PAD_START;
        g_update(self, edx);
        *pressed = before;
        return;
    }
    g_update(self, edx);
}

int cutscene_install(void)
{
    void **slot = (void **)(UINT_PTR)CUTSCENE_UPDATE_SLOT;
    DWORD old;
    if (g_update)
        return 1;
    if ((UINT_PTR)*slot != CUTSCENE_UPDATE) {
        log_printf("cutscene: the cutscene player isn't where expected; no skipping\n");
        return 0;
    }
    g_update = (UpdateFn)*slot;
    VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &old);
    *slot = (void *)cutscene_update;
    VirtualProtect(slot, sizeof *slot, old, &old);
    return 1;
}

float cutscene_skip_prompt(void)
{
    LONG frame = (LONG)d3d_frame();
    if (!g_frame || frame - g_frame > 2 || g_scene >= 512) /* none playing, or one past the seen bits: no skip */
        return -1;
    return g_skip.spent ? 0 : (float)g_skip.frames / PADKIT_SKIP_FRAMES;
}
