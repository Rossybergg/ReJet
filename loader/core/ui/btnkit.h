/* The game's own button pictures, redrawn for the controller in use (pure, so it is tested; ui/btnart.c has the rest).
 * They are parts of one 512x512 picture, the same on both discs: a big A and B (the A turns in the dialogue box), a
 * small A B X Y, and L and R. */
#pragma once
#include <stdint.h>

#include "input/padmap.h"

#define BTNKIT_SHEET 0xECD6A33B0D0BACCCull /* the picture's content name (tex.h) */
#define BTNKIT_SIZE 512
#define BTNKIT_SCALE 2 /* the redrawn sheet is this much finer */
#define BTNKIT_OUT (BTNKIT_SIZE * BTNKIT_SCALE)

/* Is this an Xbox controller with the usual letters? Then the game's own pictures are right already. */
int btnkit_original(const PadLook *look);
/* A number for a look: two looks with the same one have the same pictures. 0 = the original's. */
unsigned btnkit_id(const PadLook *look);

/* Distance in pixels from (px, py) to PlayStation symbol `face` (FACE_CROSS on), 0,0 being the middle of a button h
 * tall; below 0 is inside. The ReJet menu's icons use it too. */
float btnkit_symbol(int face, float px, float py, float h);

/* Draws `s` in the middle of a w x h coverage map (0 to 255), already cleared. */
typedef void (*BtnText)(const char *s, unsigned char *cover, int w, int h);

/* The sheet at BTNKIT_OUT square (A8R8G8B8) from the original at BTNKIT_SIZE square. Only the buttons are redrawn; the
 * rest is the original, enlarged smoothly. */
void btnkit_build(const uint32_t *src, uint32_t *dst, int dst_pitch_px, const PadLook *look, BtnText text);
