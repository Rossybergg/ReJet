/* Font measurements GDI gets wrong, measured from the glyphs instead. */
#pragma once
#include <windows.h>

/* The height of the capitals of the font selected into dc, in pixels: the top of H's outline above the baseline.
 * GDI's own figure (OUTLINETEXTMETRIC otmsCapEmHeight) is wrong for some faces: 12 for Bahnschrift at 24 px, whose
 * capitals are 17. `fallback` if the face has no outline. */
float font_cap_height(HDC dc, float fallback);

/* How far to move a font's glyphs down (pixels; negative = up) so that text placed by its line height, (box - height)
 * / 2 from a box's top, has its capitals centred in the box. Barlow's capitals sit lower in the line than Bahnschrift's
 * did, which put menu and toast text visibly low (2026-12-14). height, ascent: GDI's tmHeight and tmAscent. */
float font_centre_shift(float height, float ascent, float cap);
