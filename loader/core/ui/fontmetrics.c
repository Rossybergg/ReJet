#include "ui/fontmetrics.h"

float font_cap_height(HDC dc, float fallback)
{
    static const MAT2 one = {{0, 1}, {0, 0}, {0, 0}, {0, 1}};
    GLYPHMETRICS gm;
    if (GetGlyphOutlineW(dc, L'H', GGO_METRICS, &gm, 0, NULL, &one) == GDI_ERROR || gm.gmptGlyphOrigin.y <= 0)
        return fallback;
    return (float)gm.gmptGlyphOrigin.y;
}

float font_centre_shift(float height, float ascent, float cap)
{
    return height / 2 - (ascent - cap / 2);
}
