/* Font measurements GDI gets wrong, measured from the glyphs instead. */
#pragma once
#include <windows.h>

/* The height of the capitals of the font selected into dc, in pixels: the top of H's outline above the baseline.
 * GDI's own figure (OUTLINETEXTMETRIC otmsCapEmHeight) is wrong for some faces: 12 for Bahnschrift at 24 px, whose
 * capitals are 17. `fallback` if the face has no outline. */
float font_cap_height(HDC dc, float fallback);
