/* Widescreen maths (loader/core/widescreen.c). */
#include <math.h>

#include "test.h"
#include "widescreen.h"

static D3DMATRIX perspective(float xscale)
{
    D3DMATRIX m = {0};
    m._11 = xscale;
    m._22 = 1.3333f;
    m._33 = 1.0f;
    m._34 = 1.0f; /* perspective: w = z */
    m._43 = -0.5f;
    return m;
}

/* The projection is patched in game memory, and the game may pass the same matrix again: the
 * x scale must be divided once, not again on every call (widening once compounded, 10-28). */
static void projection_patched_once(void)
{
    WsProjection st = {0};
    D3DMATRIX m = perspective(1.5f);
    float k = ws_k(1920, 1080);
    CHECK_NEAR(k, 4.0 / 3.0, 1e-5);
    ws_patch_projection(&st, &m, k);
    CHECK_NEAR(m._11, 1.5 / k, 1e-6);
    ws_patch_projection(&st, &m, k); /* the same, already patched matrix */
    CHECK_NEAR(m._11, 1.5 / k, 1e-6);
    ws_patch_projection(&st, &m, ws_k(2560, 1080)); /* aspect changed in the menu */
    CHECK_NEAR(m._11, 1.5 / ws_k(2560, 1080), 1e-6);
    ws_patch_projection(&st, &m, 1.0f); /* back to 4:3: the original */
    CHECK_NEAR(m._11, 1.5, 1e-6);
    {
        D3DMATRIX fresh = perspective(2.0f); /* a new projection (another fov) */
        ws_patch_projection(&st, &fresh, k);
        CHECK_NEAR(fresh._11, 2.0 / k, 1e-6);
    }
}

/* Orthographic and other non-perspective matrices (2D, shadows) are never touched. */
static void other_matrices_untouched(void)
{
    WsProjection st = {0};
    D3DMATRIX m = perspective(1.5f);
    m._34 = 0.0f;
    m._44 = 1.0f;
    ws_patch_projection(&st, &m, 4.0f / 3.0f);
    CHECK_NEAR(m._11, 1.5, 0);
}

/* Culling planes: objects at the widened edges popped in and out while the planes stayed 4:3
 * (10-28). Widened, they describe a half angle whose tangent is k times the original. */
static void culling_planes(void)
{
    float half = 0.5f, t = tanf(half);
    float planes[4] = {1.0f / cosf(half), -t, 1.0f / cosf(half), t};
    float k = ws_k(2560, 1080), tw = t * k;
    ws_widen_planes(planes, k);
    CHECK_NEAR(planes[3], tw, 1e-6);
    CHECK_NEAR(planes[1], -tw, 1e-6);
    CHECK_NEAR(planes[0], 1.0 / cos(atan(tw)), 1e-5);
    CHECK_NEAR(planes[2], planes[0], 0);
    {
        float p43[4] = {1.0f / cosf(half), -t, 1.0f / cosf(half), t};
        ws_widen_planes(p43, 1.0f); /* 4:3: unchanged */
        CHECK_NEAR(p43[3], t, 0);
    }
}

/* Issue 3: the Garage's Graffiti and System pages showed 4:3 with black sides in widescreen.
 * Their cameras are set from FUN_00120880 and FUN_00120B50, just past the menu block; only
 * those two functions are added, not the code around them (gameplay must stay widened). */
static void menu_code(void)
{
    CHECK(ws_is_menu_code(0x0011CA8Au)); /* the Garage's top page, in the menu block */
    CHECK(ws_is_menu_code(0x00066D3Cu)); /* Now Loading */
    CHECK(ws_is_menu_code(0x001208DBu)); /* Garage pages (log, 12-07) */
    CHECK(ws_is_menu_code(0x00120AD8u));
    CHECK(ws_is_menu_code(0x00120C69u));
    CHECK(ws_is_menu_code(0x00120C83u));
    CHECK(!ws_is_menu_code(0x00120000u)); /* the block's end */
    CHECK(!ws_is_menu_code(0x001201A0u)); /* a neighbour that isn't one of them */
    CHECK(!ws_is_menu_code(0x00120CA6u));
    CHECK(!ws_is_menu_code(0x00127E07u)); /* draws the Garage panel, never sets the camera */
    CHECK(!ws_is_menu_code(0x0001DA85u)); /* gameplay cameras */
    CHECK(!ws_is_menu_code(0x00077FCCu));
    CHECK(!ws_is_menu_code(0x000FF80Du));
}

/* Issue 5: on a 16:10 Steam Deck screen, 16:9 and 4:3 leave bars and must take the
 * window-sized path; every 16:10 size fills the screen and keeps the old one. */
static void fit_in_window(void)
{
    RECT r;
    CHECK(!ws_fit(1280, 800, 1280, 720, &r)); /* 16:9 on the Deck: bars above and below */
    CHECK_EQ(r.left, 0);
    CHECK_EQ(r.top, 40);
    CHECK_EQ(r.right, 1280);
    CHECK_EQ(r.bottom, 760);
    CHECK(!ws_fit(1280, 800, 960, 720, &r)); /* 4:3 on the Deck: bars left and right */
    CHECK_EQ(r.left, 107);
    CHECK_EQ(r.top, 0);
    CHECK_EQ(r.right, 1173);
    CHECK_EQ(r.bottom, 800);
    CHECK(ws_fit(1280, 800, 1280, 800, &r)); /* the recommended setting */
    CHECK(ws_fit(1280, 800, 1152, 720, &r)); /* 16:10 scaled up: fills, no bars */
    CHECK_EQ(r.right - r.left, 1280);
    CHECK_EQ(r.bottom - r.top, 800);
    CHECK(ws_fit(1920, 1080, 1280, 720, &r)); /* 16:9 on a 16:9 monitor */
    CHECK(!ws_fit(2560, 1080, 1920, 1080, &r)); /* 16:9 on an ultrawide: bars at the sides */
    CHECK_EQ(r.left, 320);
    CHECK(ws_fit(0, 0, 1280, 720, &r)); /* minimised: nothing to fit, the plain present */
}

/* The versus setup screen sets no camera of its own; its 2D is recognised by who draws it. */
static void flat_menu_code(void)
{
    CHECK(ws_is_flat_menu_code(0x00139CD3u)); /* the dimming boxes */
    CHECK(ws_is_flat_menu_code(0x0013ADA8u)); /* the screen's draw function */
    CHECK(ws_is_flat_menu_code(0x001383D0u)); /* the block's first function */
    CHECK(!ws_is_flat_menu_code(0x001383C0u)); /* shared with gameplay code: not part of it */
    CHECK(!ws_is_flat_menu_code(0x0013B010u)); /* the next block, called from elsewhere */
    CHECK(!ws_is_flat_menu_code(0x00135BF7u)); /* the shared code that sets the camera there */
    CHECK(!ws_is_flat_menu_code(0x00011220u)); /* the HUD */
}

/* Drawing the game's item slot from ReJet's HUD flicked races to 4:3: those cameras never mark a menu (12-14). */
static void hud_piece_cameras(void)
{
    CHECK(ws_counts_as_menu(1, 0)); /* a menu screen's own camera */
    CHECK(!ws_counts_as_menu(1, 1)); /* menu code seen while a HUD piece draws: stale, not a menu */
    CHECK(!ws_counts_as_menu(0, 0));
    {
        static const unsigned char rel[] = {0x90, 0x90, 0xE8, 0x10, 0x20, 0x30, 0x40, 0x8B}; /* call rel32; mov */
        static const unsigned char reg[] = {0x90, 0x90, 0x90, 0x90, 0x90, 0xFF, 0xD0, 0x8B};  /* call eax; mov */
        static const unsigned char mem[] = {0x90, 0x90, 0x90, 0x90, 0xFF, 0x50, 0x14, 0x8B};  /* call [eax+14h] */
        static const unsigned char none[] = {0x90, 0x8B, 0x45, 0x08, 0x83, 0xC4, 0x0C, 0x8B}; /* mid-function data */
        CHECK(ws_after_call(rel + 7));
        CHECK(ws_after_call(reg + 7));
        CHECK(ws_after_call(mem + 7));
        CHECK(!ws_after_call(none + 7));
    }
    {
        /* a call E8 rel32 ending at 0x11E4C7 to 0x67B40 (the getter): rel = 0x67B40 - 0x11E4C7 */
        DWORD rel = 0x67B40u - 0x11E4C7u;
        unsigned char c[8] = {0x90, 0x90, 0xE8, (unsigned char)rel, (unsigned char)(rel >> 8), (unsigned char)(rel >> 16),
                              (unsigned char)(rel >> 24), 0x8B};
        CHECK(ws_call_links(c + 7, 0x11E4C7u, 0x67B52u));  /* the getter's own return address: linked */
        CHECK(!ws_call_links(c + 7, 0x11E4C7u, 0x13947u)); /* elsewhere: left over */
        CHECK(!ws_call_links(c + 7, 0x11E4C7u, 0x67B30u)); /* just before the target */
        {
            static const unsigned char ind[] = {0x90, 0x90, 0x90, 0x90, 0xFF, 0x50, 0x14, 0x8B};
            CHECK(ws_call_links(ind + 7, 0x11E744u, 0x13947u)); /* through a pointer: taken */
        }
    }
}

/* Split screen: each half's 2D is squeezed around its own centre (2026-12-14). */
static void split_screen_2d(void)
{
    long l, r;
    CHECK(ws_2d_pivot(0, 0, 1280) == 640.0f);        /* the whole screen */
    CHECK(ws_2d_pivot(0, 640, 1280) == 320.0f);      /* the left player */
    CHECK(ws_2d_pivot(640, 1280, 1280) == 960.0f);   /* the right player */
    ws_2d_band(0, 0, 1280, 4.0f / 3.0f, &l, &r);
    CHECK(l == 160 && r == 1120);                   /* 16:9: the middle 4:3 */
    ws_2d_band(640, 1280, 1280, 4.0f / 3.0f, &l, &r);
    CHECK(l == 720 && r == 1200);                   /* the right half's own middle */
}

void test_widescreen(void)
{
    split_screen_2d();
    hud_piece_cameras();
    flat_menu_code();
    fit_in_window();
    projection_patched_once();
    other_matrices_untouched();
    culling_planes();
    menu_code();
}
