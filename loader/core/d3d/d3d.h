/* What the renderer (d3d.c) offers the rest of the loader. */
#pragma once
#include <stdio.h>

struct IDirect3DDevice9Ex;

unsigned long d3d_frame(void);
struct IDirect3DDevice9Ex *d3d_device(void); /* NULL before the device exists */
/* High frame rate mode: whether the display is fast enough, and its rate (0 = not known yet); pictures shown so far. */
int d3d_hfr_display(unsigned *hz);
unsigned long d3d_hfr_extra(void);
/* The game is drawing its boost composite: a boost is on. */
int d3d_boosting(void);
/* 1 while the game draws split screen (a viewport narrower than the screen in the last frames). */
int d3d_split_screen(void);
/* Set by the HUD while the ReJet HUD draws every item itself: the game's item slot draws nothing. */
extern volatile int g_flat_page;
extern volatile int g_drop_draws;
/* The first texture a dropped draw would have used since this was last set to NULL (hud.c, the caller's picture). */
extern struct IDirect3DBaseTexture9 *g_dropped_tex;
/* Where the first draw dropped with g_drop_draws at 3 would have been (the talk icon): a point (x, y) of its flat model is at
 * (x p[0] + y p[3] + p[6]) / w across the viewport and (x p[1] + y p[4] + p[7]) / w down it (0..1), w = x p[2] + y p[5] + p[8].
 * 0 if nothing has been dropped so since this was last called. */
int d3d_dropped_place(float place[9]);
/* The ReJet title menu is about to draw in the middle of the game's frame, under what the game draws next: makes sure
 * the frame has begun. Returns 0 if the game is drawing into a texture, not the screen. */
int d3d_begin_overlay(void);
/* Cuts what the game draws next at the sides of a wide screen, `how` far (0 not at all, 1 to the 4:3 middle). */
void d3d_clip_sides(float how);
/* While the game draws a 3D view ReJet has placed: how much wider than square its pixels are shown (0: no longer). */
void d3d_own_view(float stretch);
/* Until it's called with 0, the game's flat pictures (transformed vertices) are narrowed by this much about the screen's
 * middle, menu screen or not. */
void d3d_own_flat(float stretch);
/* While `f` is set, the game's plain lit draws (the map) are ReJet's to paint: `f` gets the material's colour and where the
 * object's own origin lands on the screen (pixels), and gives the new colour, or 0 to leave the draw out. How much of the
 * colour the light doesn't touch is `flat`. A 2 draws it larger, about that origin (the map's targets, which are tiny). They're drawn `scale` as large and moved by dx, dy (of half the screen,
 * y up); `depth` 0: over everything, leaving no depth; 2: over everything so far. NULL ends it. */
typedef int (*D3dPaintFn)(const float material[4], float x, float y, DWORD *colour, float *flat);
void d3d_own_paint(D3dPaintFn f, float scale, float dx, float dy, int depth);
/* Until it's called with NULL, nothing is drawn: `box` gets the left, bottom, right and top of the vertices instead, in the
 * models' own units. */
void d3d_measure(float box[4]);
/* The game's current viewport and screen size (Xbox pixels). */
void d3d_viewport(unsigned long *x, unsigned long *y, unsigned long *w, unsigned long *h, unsigned long *sw,
                  unsigned long *sh);
/* End of a bug capture: the render targets into dir, the device's summary into info (may be NULL). */
void d3d_capture_details(const char *dir, FILE *info);
