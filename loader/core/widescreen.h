/* Widescreen (Hor+) maths, used by d3d/d3d.c: pure functions so tests/ can check them. */
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d9types.h>

/* How much wider than 4:3 a w x h picture is (1 = 4:3). */
float ws_k(unsigned w, unsigned h);

/* The engine's view-frustum side planes (1/cos, -tan, 1/cos, tan of the half angle), widened
 * so the half angle's tangent is k times larger; k <= 1.01 leaves them alone. */
void ws_widen_planes(float planes[4], float k);

/* A perspective projection's x scale divided by k, in place (the matrix is game memory and may
 * be patched again): a matrix already patched is recognised, so the scale is never divided
 * twice, and a new k re-applies from the original. Other matrices are left alone. */
typedef struct WsProjection {
    float original, patched;
} WsProjection;
void ws_patch_projection(WsProjection *st, D3DMATRIX *m, float k);

/* Game code that sets the camera of a front-end or pause screen: a 3D set built for 4:3, which
 * is shown stretched instead of widened (d3d.c, menu_on_stack). The menu block 0x110000-0x11FFFF;
 * Now Loading's FUN_00066D10; and the Garage's Graffiti and System pages, FUN_00120880 and
 * FUN_00120B50 just past the block (issue 3, 12-07). */
int ws_is_menu_code(DWORD addr);

/* Game code that draws a 2D menu screen without setting a camera of its own, so ws_is_menu_code
 * never sees it: its 2D is stretched with its full-screen frame instead of squeezed to 4:3
 * (d3d.c, drawn_by_flat_menu). The versus setup screen, 0x1383D0-0x13B010: its text, icons and
 * dimming boxes were squeezed while its frame was stretched (12-14). */
int ws_is_flat_menu_code(DWORD addr);

/* Whether a camera set with menu code near the top of the stack marks a menu screen. Not while ReJet itself draws
 * one of the game's HUD pieces (the item slot showing a pickup): the stack then runs through ReJet's own frames, where
 * old menu-code addresses linger, and races flicked to stretched 4:3 every few seconds (user, 2026-12-14). */
int ws_counts_as_menu(int menu_code_near, int drawing_hud_piece);

/* Whether the code just before p is a call (E8 rel32, or FF /2 through a register or memory): p is then a return
 * address, not a stale value. In versus Flag, stale menu-code values on the stack within the nearest callers flicked
 * the picture to 4:3 every ~2.4 s (2026-12-14); none of them followed a call. */
int ws_after_call(const unsigned char *p);

/* Whether the call just before return address `ret` (its code at p) leads to the function holding `inner`, the next
 * return address down the stack: a direct call's target must be at most WS_MAX_FUNCTION bytes before it; a call through
 * a pointer is taken as linking. A return address left over from an earlier call doesn't link: in practice Flag,
 * 0x11E4C7 (after a call to the getter 0x67B40) stretched the picture to 4:3 now and then (2026-12-14). */
#define WS_MAX_FUNCTION 0x2000u
int ws_call_links(const unsigned char *p, DWORD ret, DWORD inner);

/* Where squeezed 2D goes in split screen: each player's viewport keeps 4:3 proportions around its own centre, as the
 * whole screen does (user, 2026-12-14: the right player's HUD was pulled toward the screen's middle). For the viewport
 * vl..vr (vl = vr = 0: the whole screen) on a screen w wide, at widescreen factor k: the pivot, and the band left
 * visible (*bl..*br), all in the same pixels. */
float ws_2d_pivot(long vl, long vr, long w);
void ws_2d_band(long vl, long vr, long w, float k, long *bl, long *br);

/* Where a rw x rh picture goes in a cw x ch window, keeping its shape (centred, black bars
 * around it), into *out. Returns 1 when it fills the window, 0 when there are bars: then
 * d3d.c presents a window-sized frame instead of a destination rectangle (issue 5: under
 * Proton a picture smaller than the window ran slow and the bars kept old screens). */
int ws_fit(long cw, long ch, unsigned rw, unsigned rh, RECT *out);
