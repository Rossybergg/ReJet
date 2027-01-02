/* Manual-testing aids (docs/TESTING.md): F12 screenshots, F9 bursts, F10 log markers, bug captures
 * (F11, the ReJet menu's "Report a bug", REJET_CAPTURE_AT) and REJET_SHOTS. */
#pragma once

struct IDirect3DSurface9;

void capture_init(void);
/* 1 if vk is one of F9 to F12. */
int capture_key(unsigned vk);
/* A screenshot at the end of this frame, as F12. */
void capture_screenshot(void);
void capture_request(const char *note);
/* Each frame's end, either side of ReJet's overlay. */
void capture_before_overlay(void);
void capture_after_overlay(void);
void capture_f12_screenshot(void);
void capture_menu_shot(void); /* the ReJet menu, open: REJET_SHOTS' pictures go on while the game is stopped */
/* The frame being captured: callers check capture_active(), then write its draws.txt with capture_printf. */
int capture_active(void);
void capture_printf(const char *fmt, ...);
void capture_save_surface(struct IDirect3DSurface9 *surface, const char *path);

/* If F9 saved this frame: where, without the ".bmp" (once). */
int capture_burst_shot(char *path, size_t cap);
