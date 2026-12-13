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
    /* Bahnschrift (the HUD's face, Windows 10 and later): capitals about 0.71 of the em. GDI's otmsCapEmHeight says 12
     * at 24 px, which drew BOOST READY too big for its plate (2026-12-13). */
    float b = cap_of(L"Bahnschrift", 24);
    if (b != -1) {
        CHECK_NEAR(b, 17, 1);
        CHECK_NEAR(cap_of(L"Bahnschrift", 100), 70, 2);
    }
    else
        printf("  (Bahnschrift not installed: skipped)\n");
    CHECK_NEAR(cap_of(L"Arial", 100), 72, 2); /* Arial's capitals: 0.716 of the em */
}
