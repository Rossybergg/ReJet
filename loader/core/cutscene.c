/* Hold Start to skip an area's fly-over (docs/SUBSYSTEMS.md, "Area fly-overs"). No setting: not holding Start leaves
 * the game as it was (the user, 2026-12-15).
 *
 * Entering an area for the first time, the flow (state 18, 0x52CA0) starts a fly-over: a task object (vtable 0x1C5668,
 * update 0x23C20, the area at +0x8C) that flies the camera round the area with captions and narration, while the flow
 * waits. The game ends it at the end of its camera path, or early when A or Start is pressed (bits 0x04 / 0x01 of the
 * buttons pressed this frame, 0x258788), but only if the area's "fly-over seen" bit is set in the progress object
 * (0x1F5C50 + 0x34CC, bit per area): so a first visit can't be skipped. Either way the end is 0x1E890, which sets that
 * bit, fades, frees the fly-over and lets the flow go on.
 *
 * ReJet wraps the update (its vtable slot) and, once Start has been held for PADKIT_SKIP_FRAMES, shows the update what
 * its own skip looks for: the area's seen bit (which its ending sets anyway) and Start pressed, for that call only. The
 * game's own code then ends the fly-over its own way. Runs on the game's thread, inside its update. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "cutscene.h"
#include "d3d/d3d.h"
#include "input/padkit.h"
#include "kernel.h"

#define FLYOVER_UPDATE_SLOT 0x1C5678u /* vtable 0x1C5668, slot 4 */
#define FLYOVER_UPDATE 0x23C20u
#define FLYOVER_AREA 0x8C
#define PROGRESS_SEEN 0x1F911Cu /* the progress object 0x1F5C50 + 0x34CC: a fly-over seen bit per area (512) */
#define PAD_PRESSED 0x258788u   /* the active controller's buttons pressed this frame (one frame each) */
#define PAD_HELD 0x258780u      /* and held down (0x25878C: let go this frame) */
#define PAD_START 0x01u

typedef void(__fastcall *UpdateFn)(void *self, void *edx_unused);
static UpdateFn g_update;
static volatile LONG g_frame;  /* the frame the fly-over last updated (0: none yet) */
static volatile LONG g_held;   /* frames Start has been held during it */

static void __fastcall flyover_update(void *self, void *edx)
{
    LONG frame = (LONG)d3d_frame();
    DWORD *pressed = (DWORD *)(UINT_PTR)PAD_PRESSED, area = *(const DWORD *)((const unsigned char *)self + FLYOVER_AREA);
    if (frame - g_frame > 2) /* a new fly-over: a hold from before it doesn't count */
        g_held = 0;
    g_frame = frame ? frame : 1;
    g_held = padkit_hold(g_held, (*(const DWORD *)(UINT_PTR)PAD_HELD & PAD_START) != 0);
    if (g_held >= PADKIT_SKIP_FRAMES && area < 512) {
        DWORD before = *pressed, *seen = (DWORD *)(UINT_PTR)PROGRESS_SEEN + (area >> 5);
        static LONG logged_area = -1;
        if (logged_area != (LONG)area) {
            logged_area = (LONG)area;
            log_printf("cutscene: Start held: the fly-over of area %lu skipped the game's way, frame %ld\n", area, frame);
        }
        *seen |= 1u << (area & 31);
        *pressed = before | PAD_START;
        g_update(self, edx);
        *pressed = before;
        return;
    }
    g_update(self, edx);
}

int cutscene_install(void)
{
    void **slot = (void **)(UINT_PTR)FLYOVER_UPDATE_SLOT;
    DWORD old;
    if (g_update)
        return 1;
    if ((UINT_PTR)*slot != FLYOVER_UPDATE) {
        log_printf("cutscene: the fly-over's update isn't where expected; no skipping\n");
        return 0;
    }
    g_update = (UpdateFn)*slot;
    VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &old);
    *slot = (void *)flyover_update;
    VirtualProtect(slot, sizeof *slot, old, &old);
    return 1;
}

float cutscene_skip_prompt(void)
{
    LONG frame = (LONG)d3d_frame();
    if (!g_frame || frame - g_frame > 2)
        return -1;
    return (float)g_held / PADKIT_SKIP_FRAMES;
}
