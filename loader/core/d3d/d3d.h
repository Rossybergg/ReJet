/* What the renderer (d3d.c) offers the rest of the loader. */
#pragma once
#include <stdio.h>

struct IDirect3DDevice9Ex;

unsigned long d3d_frame(void);
struct IDirect3DDevice9Ex *d3d_device(void); /* NULL before the device exists */
/* The game is drawing its boost composite: a boost is on. */
int d3d_boosting(void);
/* 1 while the game draws split screen (a viewport narrower than the screen in the last frames). */
int d3d_split_screen(void);
/* Set by the HUD while the ReJet HUD draws every item itself: the game's item slot draws nothing. */
extern volatile int g_hide_game_item_slot;
/* The ReJet title menu is about to draw in the middle of the game's frame, under what the game draws next: makes sure
 * the frame has begun. Returns 0 if the game is drawing into a texture, not the screen. */
int d3d_begin_overlay(void);
/* Cuts what the game draws next at the sides of a wide screen, `how` far (0 not at all, 1 to the 4:3 middle). */
void d3d_clip_sides(float how);
/* The game's current viewport and screen size (Xbox pixels). */
void d3d_viewport(unsigned long *x, unsigned long *y, unsigned long *w, unsigned long *h, unsigned long *sw,
                  unsigned long *sh);
/* End of a bug capture: the render targets into dir, the device's summary into info (may be NULL). */
void d3d_capture_details(const char *dir, FILE *info);
