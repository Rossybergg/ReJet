/* Based on ReJet (https://github.com/Rossybergg/ReJet). HUD and menu designs by the ReJet project.
 * This code is GPL-3.0 with additional terms (LICENSE-ADDITIONAL-TERMS.md): keep this notice. ReJet's artwork,
 * and its designs recreated other than through this code, are not open source (ASSETS-LICENSE.md). */

/* Smooth shapes and pictures drawn in memory, for the setup window: it opens before there is any Direct3D, and GDI's own
 * shapes have jagged edges as soon as they lean. Colours are 0xRRGGBB; the canvas is 32-bit, its first row at the top. */
#pragma once

typedef struct {
    unsigned long *px;
    int w, h;
} SoftCanvas;

/* A shape of `n` corners (up to 64, x and y in turn), in pixels. */
void softdraw_shape(const SoftCanvas *to, const float *p, int n, unsigned long rgb);
void softdraw_box(const SoftCanvas *to, float x0, float y0, float x1, float y1, unsigned long rgb);
void softdraw_disc(const SoftCanvas *to, float x, float y, float r, unsigned long rgb);
void softdraw_line(const SoftCanvas *to, float x0, float y0, float x1, float y1, float w, unsigned long rgb);

/* The part of a picture (its alpha only: 0xAA......, sw x sh) from u0 to u1 of its width, in one colour, w x h with its
 * corner at (x, y), turned `degrees` (the right side up) around (cx, cy). */
void softdraw_picture(const SoftCanvas *to, const unsigned long *src, int sw, int sh, float u0, float u1, float x, float y,
                      float w, float h, float degrees, float cx, float cy, unsigned long rgb);

/* Turns points as softdraw_picture turns a picture. */
void softdraw_turn(float *p, int n, float degrees, float cx, float cy);
