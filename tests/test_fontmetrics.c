/* Font measurements (loader/core/ui/fontmetrics.c): the capital height scales HUD words to sit beside HUD digits. */
#include "test.h"
#include "ui/fontmetrics.h"

/* The capital height of `face` at px pixels, or -1 if Windows doesn't have it. */
static float cap_of(const WCHAR *face, int px)
{
    HDC dc = CreateCompatibleDC(NULL);
    HFONT f = CreateFontW(-px, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                          ANTIALIASED_QUALITY, DEFAULT_PITCH, face);
    HGDIOBJ old = SelectObject(dc, f);
    WCHAR got[64] = {0};
    float cap = -1;
    GetTextFaceW(dc, 64, got);
    if (lstrcmpiW(got, face) == 0)
        cap = font_cap_height(dc, -2);
    SelectObject(dc, old);
    DeleteObject(f);
    DeleteDC(dc);
    return cap;
}

void test_fontmetrics(void)
{
    /* Bahnschrift (the HUD's face up to 0.7; Windows 10 and later): capitals about 0.71 of the em. GDI's otmsCapEmHeight
     * says 12 at 24 px, which drew BOOST READY too big for its plate (2026-12-13). */
    float b = cap_of(L"Bahnschrift", 24);
    if (b != -1) {
        CHECK_NEAR(b, 17, 1);
        CHECK_NEAR(cap_of(L"Bahnschrift", 100), 70, 2);
    }
    else
        printf("  (Bahnschrift not installed: skipped)\n");
    CHECK_NEAR(cap_of(L"Arial", 100), 72, 2); /* Arial's capitals: 0.716 of the em */

    /* Centring on the capitals: a line 100 tall, baseline 80 down, capitals 70 tall puts them from 10 to 80, centre 45,
     * so the glyphs move 5 down to centre them at 50. Barlow Medium at 100 px (invented round figures near its own:
     * height 136, ascent 111, capitals 70) sits its capitals 8 px low, which the menu drew visibly low (2026-12-14). */
    CHECK_NEAR(font_centre_shift(100, 80, 70), 5, 0.001);
    CHECK_NEAR(font_centre_shift(136, 111, 70), -8, 0.001);
    CHECK_NEAR(font_centre_shift(100, 85, 70), 0, 0.001);
}
