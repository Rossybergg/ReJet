/* Based on ReJet (https://github.com/Rossybergg/ReJet). HUD and menu designs by the ReJet project.
 * This code is GPL-3.0 with additional terms (LICENSE-ADDITIONAL-TERMS.md): keep this notice. ReJet's artwork,
 * and its designs recreated other than through this code, are not open source (ASSETS-LICENSE.md). */

/* The ReJet menu (see menu.h).
 *
 * Drawn with the game's own Direct3D 9Ex device at the end of each frame: a font atlas made
 * with GDI at start-up (no outside libraries), coloured parallelograms for the JSRF look, all
 * as pre-transformed quads in one texture. The device state is saved and restored around it
 * with a state block, so the game's next draws are unaffected. While the menu is open the game
 * thread stays inside Swap (the game is paused: no frames, no vblanks), and the menu redraws
 * over a frozen copy of the last frame. Music keeps playing, quieter.
 *
 * Layout is designed on a 1280x960 canvas and scaled to the back buffer. */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <shellapi.h>
#include <wincodec.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "d3d/d3d.h"
#include "d3d/tex.h"
#include "disc.h"
#include "env.h"
#include "kernel.h"
#include "platform.h"
#include "settings.h"
#include "audio/radio.h"
#include "d3d/capture.h"
#include "d3d/statecache.h"
#include "d3d/texconv.h"
#include "ui/hud.h"
#include "ui/hudkit.h"
#include "ui/achievements.h"
#include "ui/graffiti.h"
#include "ui/graffkit.h"
#include "ui/letters.gen.h"
#include "ui/talk_letters.gen.h"
#include "ui/tape.h"
#include "ui/uisound.h"
#include "ui/pickit.h"
#include "ui/menu.h"
#include "cutscene.h"
#include "ui/fontmetrics.h"
#include "ui/debugkit.h"
#include "ui/btnkit.h"
#include "ui/titlekit.h"
#include "ui/fonts.h"
#include "input/padkit.h"
#include "input/pads.h"
#include "input/xpp.h"
#include "flow.h"
#include "stagetrace.h"
#include "ui/gametext.h"
#include "version.gen.h"
#include "photo.h"

static MenuHost g_host;
#define DEV ((IDirect3DDevice9Ex *)g_host.dev)

/* ------------------------------------------------------------------ colours (ARGB) */

#define C_LIME    0xFFC8F01Eu /* JSRF's yellow-green */
#define C_PINK    0xFFFF2D8Au
#define C_TEAL    0xFF19C8C8u
#define C_WHITE   0xFFFFFFFFu
#define C_GREY    0xFF9AA4A4u
#define C_BLACK   0xFF000000u
#define C_PANEL   0xE00A1A1Cu
#define C_SHADE   0x99000000u
/* the Garage look (draw_menu) */
#define C_FIELD   0xFFFFC21Au
#define C_ORANGE  0xFFF39A1Eu
#define C_CYAN    0xFF37B8C8u
#define C_INK     0xFF111111u

static DWORD with_alpha(DWORD c, float a)
{
    DWORD ca = (DWORD)((float)(c >> 24) * (a < 0 ? 0 : a > 1 ? 1 : a));
    return (c & 0x00FFFFFFu) | ca << 24;
}

/* ------------------------------------------------------------------ animation helpers */

static double now_ms(void)
{
    static LARGE_INTEGER f;
    LARGE_INTEGER t;
    if (!f.QuadPart)
        QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart * 1000.0 / (double)f.QuadPart;
}

static float clamp01(float t)
{
    return t < 0 ? 0 : t > 1 ? 1 : t;
}

/* 0..1 progress of an animation that started at `start` and lasts `ms` */
static float progress(double start, double ms)
{
    return clamp01((float)((now_ms() - start) / ms));
}

static float ease_out(float t) /* fast, then settles */
{
    t = 1 - clamp01(t);
    return 1 - t * t * t;
}

static float ease_back(float t) /* overshoots a little, then settles */
{
    const float c1 = 1.70158f, c3 = c1 + 1;
    t = clamp01(t) - 1;
    return 1 + c3 * t * t * t + c1 * t * t;
}

/* ------------------------------------------------------------------ font atlas */

enum { FONT_TITLE, FONT_ITEM, FONT_SMALL, FONT_ROW, FONT_TALK, FONT_COUNT };
#define ATLAS 2048 /* its width, and its height ... */
static int g_atlas_h = ATLAS; /* ... but taller above 1440p, where the letters need more room */
#define FIRST_CHAR 32
#define LAST_CHAR 255 /* Latin-1 (the game's European text) in the small font; ASCII to 126 in the others */
#define LAST_ASCII 126

typedef struct Glyph {
    float u0, v0, u1, v1; /* atlas texture coordinates */
    float w, h;           /* cell size in pixels */
    float adv;            /* advance */
    float left;           /* margin left of the pen position (overhangs) */
} Glyph;

static Glyph g_glyph[FONT_COUNT][LAST_CHAR - FIRST_CHAR + 1];
static float g_font_px[FONT_COUNT]; /* line height in back-buffer pixels */
static float g_font_base[FONT_COUNT], g_font_cap[FONT_COUNT]; /* baseline below the cell top, capital height (pixels) */
static float g_font_shift[FONT_COUNT]; /* glyphs drawn this much lower, to centre capitals in the line (fontmetrics.h) */
static float g_tscale = 1;         /* text() and text_width() draw this much larger */
static float g_white_u, g_white_v;  /* a white texel, for solid shapes */

/* Controller button shapes, drawn into the atlas at the menu's scale (sharp at any resolution,
 * no image files) and tinted per button: face buttons are circles, bumpers and triggers pills,
 * plus the d-pad. */
/* the last four are PlayStation's symbols, in PadFace's order from FACE_CROSS */
enum { SHAPE_CIRCLE, SHAPE_PILL, SHAPE_CROSS, SHAPE_PS_CROSS, SHAPE_PS_CIRCLE, SHAPE_PS_SQUARE, SHAPE_PS_TRIANGLE, SHAPE_COUNT };
typedef struct Shape {
    float u0, v0, u1, v1, w, h;
} Shape;
static Shape g_shape[SHAPE_COUNT];

/* Signed distance to a box of half size (a, b) with rounded corners of radius r. */
static float sdf_box(float px, float py, float a, float b, float r)
{
    float qx = fabsf(px) - (a - r), qy = fabsf(py) - (b - r);
    float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0, in = qx > qy ? qx : qy;
    return sqrtf(ox * ox + oy * oy) + (in < 0 ? in : 0) - r;
}
static IDirect3DTexture9 *g_atlas;
static UINT g_bw, g_bh;             /* back-buffer size the atlas was built for */
static float g_scale, g_ox, g_oy;   /* canvas -> back buffer: x' = g_ox + x * g_scale, y' = g_oy + y * g_scale */
/* While the menu is open the canvas fits a 16:9 area, centred and scaled evenly, so its designs
 * (drawn on a 16:9 board) keep their shapes below 16:9 (the 4:3 default). There's an atlas for each
 * canvas (ready). */
static int g_menu_fit, g_atlas_fit;

/* ------------------------------------------------------------------ logo */

/* The ReJet logo: rejet_logo.png next to ReJet.exe, else the copy built into rejet.dll
 * (resource REJET_LOGO, loader/res/), decoded with Windows Imaging Component. Without one the
 * menu writes "ReJet" in the title font. */
static DWORD *g_logo_px; /* premultiplied BGRA, original size */
static UINT g_logo_w, g_logo_h;
static float g_lu0, g_lv0, g_lu1, g_lv1, g_logo_aspect; /* where it sits in the atlas */

static void load_logo(void)
{
    IWICImagingFactory *wic = NULL;
    IWICBitmapDecoder *dec = NULL;
    IWICBitmapFrameDecode *frame = NULL;
    IWICFormatConverter *conv = NULL;
    IWICStream *stream = NULL;
    WCHAR path[MAX_PATH], *slash;
    HRESULT hr, co = CoInitializeEx(NULL, COINIT_MULTITHREADED);

    if (FAILED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory,
                                (void **)&wic)))
        goto done;
    hr = E_FAIL;
    if (GetModuleFileNameW(NULL, path, MAX_PATH) && (slash = wcsrchr(path, L'\\')) != NULL) {
        wcscpy_s(slash + 1, MAX_PATH - (slash + 1 - path), L"rejet_logo.png");
        if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES)
            hr = IWICImagingFactory_CreateDecoderFromFilename(wic, path, NULL, GENERIC_READ,
                                                              WICDecodeMetadataCacheOnDemand, &dec);
    }
    if (FAILED(hr)) { /* built in */
        HMODULE self = NULL;
        HRSRC res;
        HGLOBAL mem;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCWSTR)(void *)load_logo, &self);
        if (!self || !(res = FindResourceW(self, L"REJET_LOGO", (LPCWSTR)RT_RCDATA)) ||
            !(mem = LoadResource(self, res)) ||
            FAILED(IWICImagingFactory_CreateStream(wic, &stream)) ||
            FAILED(IWICStream_InitializeFromMemory(stream, (BYTE *)LockResource(mem), SizeofResource(self, res))) ||
            FAILED(IWICImagingFactory_CreateDecoderFromStream(wic, (IStream *)stream, NULL,
                                                              WICDecodeMetadataCacheOnDemand, &dec)))
            goto done;
    }
    if (FAILED(IWICBitmapDecoder_GetFrame(dec, 0, &frame)) ||
        FAILED(IWICImagingFactory_CreateFormatConverter(wic, &conv)) ||
        FAILED(IWICFormatConverter_Initialize(conv, (IWICBitmapSource *)frame, &GUID_WICPixelFormat32bppPBGRA,
                                              WICBitmapDitherTypeNone, NULL, 0.0, WICBitmapPaletteTypeCustom)) ||
        FAILED(IWICBitmapSource_GetSize((IWICBitmapSource *)conv, &g_logo_w, &g_logo_h)) || !g_logo_w ||
        !g_logo_h || g_logo_w > 8192 || g_logo_h > 8192)
        goto done;
    g_logo_px = (DWORD *)malloc((size_t)g_logo_w * g_logo_h * 4);
    if (g_logo_px && FAILED(IWICBitmapSource_CopyPixels((IWICBitmapSource *)conv, NULL, g_logo_w * 4,
                                                        g_logo_w * g_logo_h * 4, (BYTE *)g_logo_px))) {
        free(g_logo_px);
        g_logo_px = NULL;
    }
    if (g_logo_px) { /* trim fully transparent edges */
        UINT x0 = g_logo_w, y0 = g_logo_h, x1 = 0, y1 = 0;
        for (UINT y = 0; y < g_logo_h; y++)
            for (UINT x = 0; x < g_logo_w; x++)
                if ((g_logo_px[y * g_logo_w + x] >> 24) > 8) {
                    if (x < x0) x0 = x;
                    if (x > x1) x1 = x;
                    if (y < y0) y0 = y;
                    if (y > y1) y1 = y;
                }
        if (x1 >= x0 && y1 >= y0) {
            UINT w = x1 - x0 + 1, h = y1 - y0 + 1;
            for (UINT y = 0; y < h; y++)
                memmove(g_logo_px + (size_t)y * w, g_logo_px + (size_t)(y + y0) * g_logo_w + x0, (size_t)w * 4);
            log_printf("menu: logo %ux%u (trimmed from %ux%u)\n", w, h, g_logo_w, g_logo_h);
            g_logo_w = w;
            g_logo_h = h;
        }
        else {
            free(g_logo_px);
            g_logo_px = NULL;
        }
    }
done:
    if (conv)
        IWICFormatConverter_Release(conv);
    if (frame)
        IWICBitmapFrameDecode_Release(frame);
    if (dec)
        IWICBitmapDecoder_Release(dec);
    if (stream)
        IWICStream_Release(stream);
    if (wic)
        IWICImagingFactory_Release(wic);
    if (SUCCEEDED(co))
        CoUninitialize();
}

/* The logo for the setup screen (ui/setup.c): premultiplied BGRA, loaded on first use. */
int menu_logo(const DWORD **px, UINT *w, UINT *h)
{
    static int tried;
    if (!tried++)
        load_logo();
    *px = g_logo_px;
    *w = g_logo_w;
    *h = g_logo_h;
    return g_logo_px != NULL;
}

/* Box-filter the logo down to w x h (premultiplied, so edges stay clean). */
static void scale_logo(DWORD *dst, UINT w, UINT h, UINT pitch)
{
    for (UINT y = 0; y < h; y++) {
        UINT sy0 = y * g_logo_h / h, sy1 = (y + 1) * g_logo_h / h;
        if (sy1 <= sy0)
            sy1 = sy0 + 1;
        for (UINT x = 0; x < w; x++) {
            UINT sx0 = x * g_logo_w / w, sx1 = (x + 1) * g_logo_w / w, n = 0, acc[4] = {0, 0, 0, 0};
            if (sx1 <= sx0)
                sx1 = sx0 + 1;
            for (UINT sy = sy0; sy < sy1 && sy < g_logo_h; sy++)
                for (UINT sx = sx0; sx < sx1 && sx < g_logo_w; sx++, n++) {
                    DWORD p = g_logo_px[sy * g_logo_w + sx];
                    for (int k = 0; k < 4; k++)
                        acc[k] += (p >> (8 * k)) & 0xFF;
                }
            if (!n)
                n = 1;
            dst[y * pitch + x] = (acc[0] / n) | (acc[1] / n) << 8 | (acc[2] / n) << 16 | (acc[3] / n) << 24;
        }
    }
}

/* ---- HUD sprites (loader/res/hud: the ReJet HUD's artwork), in their own small texture */

enum {
    SPR_CAN_FULL, SPR_CAN_EMPTY, SPR_TILE, SPR_TILE_WHITE, SPR_DIGITS,
    /* pictograms for the tile (black, drawn over SPR_TILE) */
    SPR_PICT_BOOST, SPR_PICT_ALERT, SPR_PICT_BOLT, SPR_PICT_BOMB1, SPR_PICT_BOMB2, SPR_PICT_BOMB3, SPR_PICT_SKULL,
    SPR_PICT_SPRAY, SPR_PICT_RUNNER, SPR_PICT_BALL, SPR_PICT_TAG, SPR_PICT_TUBE, SPR_PICT_CANX1, SPR_PICT_CANX20,
    /* words, in the digits' style */
    SPR_WORD_TRICKS, SPR_WORD_PTS, SPR_WORD_GET, SPR_WORD_ORD,
    /* the title menu's words, large then small (each kept at the size it's drawn), in the game's row order */
    SPR_TITLE_NEW, SPR_TITLE_LOAD, SPR_TITLE_VS, SPR_TITLE_START, SPR_TITLE_NEW_S, SPR_TITLE_LOAD_S, SPR_TITLE_VS_S,
    /* the file screen's and Now Loading's */
    SPR_TITLE_SAVE, SPR_TITLE_LOADING, SPR_TITLE_FILE, SPR_TITLE_FILE_S = SPR_TITLE_FILE + 3, SPR_TITLE_YES = SPR_TITLE_FILE_S + 3, SPR_TITLE_NO,
    /* the title menu's whole alphabet, a strip each, for names (letters.gen.h): large then small */
    SPR_LETTERS, SPR_LETTERS_S = SPR_LETTERS + 3, SPR_LETTERS_END = SPR_LETTERS_S + 2,
    /* the speech bubbles', a strip each (talk_letters.gen.h): for two lines, then for three */
    SPR_TALK, SPR_TALK_S = SPR_TALK + 6, SPR_TALK_END = SPR_TALK_S + 5,
    SPR_TITLE_ICON_NEW, SPR_TITLE_ICON_LOAD, SPR_TITLE_ICON_VS, /* its tiles, drawn far bigger than the menu's */
    /* the menu's tile icons (white, tinted when drawn) */
    SPR_MENU_RESUME, SPR_MENU_REPORT, SPR_MENU_DISPLAY, SPR_MENU_GRAPHICS, SPR_MENU_AUDIO, SPR_MENU_GAME, SPR_MENU_CONTROLS, SPR_MENU_QUIT, SPR_MENU_ACH,
    /* the game's own menu pictures, traced from the player's disc (white, tinted when drawn): game_pictures */
    SPR_GAME_SYSTEM, SPR_GAME_SKATER, SPR_GAME_PRACTICE, SPR_GAME_GRAFFITI, SPR_GAME_SOUND, SPR_GAME_RUN, SPR_GAME_SAVE, SPR_GAME_OPTIONS,
    SPR_GAME_JETGRAFFITI, SPR_GAME_JETTECH, SPR_GAME_JETDASH, SPR_GAME_JETFLAG, SPR_GAME_VIBRATION, SPR_GAME_MUSIC, SPR_GAME_EFFECTS,
    SPR_GAME_PICK, SPR_GAME_CREATE, SPR_GAME_EDIT, SPR_GAME_END,
    /* the graffiti editor's, also from the disc: its tools, its 64 stamps (8 x 8) and its letters (19 across) */
    SPR_EDIT_SPRAY = SPR_GAME_END, SPR_EDIT_ERASER, SPR_EDIT_ZOOM, SPR_EDIT_STAMP, SPR_EDIT_LETTERING, SPR_EDIT_ERASE_ALL, SPR_EDIT_SAVE,
    SPR_EDIT_WRITE, SPR_EDIT_FONTS, SPR_EDIT_MOVE, SPR_EDIT_SIZE, SPR_EDIT_TURN, SPR_EDIT_VIEW, SPR_EDIT_DESIGN, SPR_EDIT_TOOLS_END,
    SPR_EDIT_STAMPS = SPR_EDIT_TOOLS_END, SPR_EDIT_LETTERS, SPR_EDIT_END,
    /* VS Mode's: ReJet's own tiles, and from the disc rows of the skaters' portraits (11 across) and the stages' pictures (3) */
    SPR_VS_BATTLE = SPR_EDIT_END, SPR_VS_PRACTICE, SPR_VS_MISSION, SPR_VS_STAGE = SPR_VS_MISSION + 5,
    SPR_VS_FACES = SPR_VS_STAGE + 9, SPR_VS_PLACES = SPR_VS_FACES + 3, SPR_VS_END = SPR_VS_PLACES + 3,
    /* each achievement's own icon (white, tinted when drawn), by its place in the list: resource ACH_<its key> */
    SPR_ACH0 = SPR_VS_END,
    SPR_LOGO = SPR_ACH0 + ACH_MAX, /* the ReJet logo as large as the splash draws it (elsewhere it's in the font atlas) */
    SPR_COUNT
};
static struct {
    const WCHAR *res;
    float canvas_h; /* the height drawn, in canvas units: the texture keeps it at screen size */
    DWORD *px;      /* premultiplied BGRA, original size */
    UINT w, h, aw, ah, ax, ay; /* original size; size and place in the sprite texture */
} g_spr[SPR_COUNT] = {
    {L"HUD_CAN_FULL", 64}, {L"HUD_CAN_EMPTY", 64}, {L"HUD_TILE", 60}, {L"HUD_TILE_WHITE", 60}, {L"HUD_DIGITS", 44},
    {L"HUD_PICT_BOOST", 60}, {L"HUD_PICT_ALERT", 60}, {L"HUD_PICT_BOLT", 60}, {L"HUD_PICT_BOMB1", 60},
    {L"HUD_PICT_BOMB2", 60}, {L"HUD_PICT_BOMB3", 60}, {L"HUD_PICT_SKULL", 60}, {L"HUD_PICT_SPRAY", 60},
    {L"HUD_PICT_RUNNER", 60}, {L"HUD_PICT_BALL", 60}, {L"HUD_PICT_TAG", 60}, {L"HUD_PICT_TUBE", 60}, {L"HUD_PICT_CANX1", 60}, {L"HUD_PICT_CANX20", 60},
    {L"HUD_WORD_TRICKS", 36}, {L"HUD_WORD_PTS", 36}, {L"HUD_WORD_GET", 36}, {L"HUD_WORD_ORD", 36},
    {L"TITLE_NEW_GAME", 66}, {L"TITLE_LOAD_GAME", 66}, {L"TITLE_VS_MODE", 66}, {L"TITLE_PRESS_START", 66},
    {L"TITLE_NEW_GAME", 34}, {L"TITLE_LOAD_GAME", 34}, {L"TITLE_VS_MODE", 34},
    {L"TITLE_SAVE_GAME", 45}, {L"TITLE_NOW_LOADING", 50}, {L"TITLE_FILE_1", 66}, {L"TITLE_FILE_2", 66}, {L"TITLE_FILE_3", 66},
    {L"TITLE_FILE_1", 36}, {L"TITLE_FILE_2", 36}, {L"TITLE_FILE_3", 36}, {L"TITLE_YES", 26}, {L"TITLE_NO", 26},
    {L"TITLE_LETTERS_1", 87}, {L"TITLE_LETTERS_2", 87}, {L"TITLE_LETTERS_3", 87},
    {L"TITLE_LETTERS_1", 44}, {L"TITLE_LETTERS_2", 44}, {L"TITLE_LETTERS_3", 44},
    {L"TALK_LETTERS_1", 37}, {L"TALK_LETTERS_2", 37}, {L"TALK_LETTERS_3", 37}, {L"TALK_LETTERS_4", 37}, {L"TALK_LETTERS_5", 37}, {L"TALK_LETTERS_6", 37},
    {L"TALK_LETTERS_1", 28}, {L"TALK_LETTERS_2", 28}, {L"TALK_LETTERS_3", 28}, {L"TALK_LETTERS_4", 28}, {L"TALK_LETTERS_5", 28}, {L"TALK_LETTERS_6", 28},
    {L"TITLE_ICON_NEW", 112}, {L"MENU_GAME", 112}, {L"TITLE_ICON_VS", 112},
    {L"MENU_RESUME", 155}, {L"MENU_REPORT", 155}, {L"MENU_DISPLAY", 155}, {L"MENU_GRAPHICS", 155}, {L"MENU_AUDIO", 155},
    {L"MENU_GAME", 155}, {L"MENU_CONTROLS", 155}, {L"MENU_QUIT", 155}, {L"MENU_ACHIEVEMENTS", 155},
    [SPR_VS_BATTLE] = {L"VS_BATTLE", 112}, {L"VS_PRACTICE", 112}, {L"VS_CITY_RUSH", 112}, {L"VS_BALL_HOG", 112}, {L"VS_FLAG", 112},
    {L"VS_GRAFFITI_WARS", 112}, {L"VS_TAGGERS_TAG", 112}, {L"VS_STAGE_1", 112}, {L"VS_STAGE_2", 112}, {L"VS_STAGE_3", 112}, {L"VS_STAGE_4", 112},
    {L"VS_STAGE_5", 112}, {L"VS_STAGE_6", 112}, {L"VS_STAGE_7", 112}, {L"VS_STAGE_8", 112}, {L"VS_STAGE_9", 112},
};
/* The achievement icons' canvas height: the most any of them is drawn at (the panel's). */
#define ACH_ICON_H 112
#define SPLASH_LOGO_H 128 /* the logo's on the splash */
static WCHAR g_ach_res[ACH_MAX][48];
/* The sprite texture's size: 2048, or 4096 or 8192 when the sprites don't fit at a large window's scale. */
static UINT g_spr_size = 2048;
static IDirect3DTexture9 *g_spr_tex;

/* A PNG built into rejet.dll (RCDATA) as premultiplied BGRA. */
static DWORD *decode_png(const WCHAR *name, UINT *w, UINT *h)
{
    IWICImagingFactory *wic = NULL;
    IWICBitmapDecoder *dec = NULL;
    IWICBitmapFrameDecode *frame = NULL;
    IWICFormatConverter *conv = NULL;
    IWICStream *stream = NULL;
    HMODULE self = NULL;
    HRSRC res;
    HGLOBAL mem;
    DWORD *px = NULL;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCWSTR)(void *)decode_png, &self);
    if (self && (res = FindResourceW(self, name, (LPCWSTR)RT_RCDATA)) != NULL &&
        (mem = LoadResource(self, res)) != NULL &&
        SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory,
                                   (void **)&wic)) &&
        SUCCEEDED(IWICImagingFactory_CreateStream(wic, &stream)) &&
        SUCCEEDED(IWICStream_InitializeFromMemory(stream, (BYTE *)LockResource(mem), SizeofResource(self, res))) &&
        SUCCEEDED(IWICImagingFactory_CreateDecoderFromStream(wic, (IStream *)stream, NULL,
                                                             WICDecodeMetadataCacheOnDemand, &dec)) &&
        SUCCEEDED(IWICBitmapDecoder_GetFrame(dec, 0, &frame)) &&
        SUCCEEDED(IWICImagingFactory_CreateFormatConverter(wic, &conv)) &&
        SUCCEEDED(IWICFormatConverter_Initialize(conv, (IWICBitmapSource *)frame, &GUID_WICPixelFormat32bppPBGRA,
                                                 WICBitmapDitherTypeNone, NULL, 0.0, WICBitmapPaletteTypeCustom)) &&
        SUCCEEDED(IWICBitmapSource_GetSize((IWICBitmapSource *)conv, w, h)) && *w && *h && *w <= 4096 &&
        *h <= 4096 && (px = (DWORD *)malloc((size_t)*w * *h * 4)) != NULL &&
        FAILED(IWICBitmapSource_CopyPixels((IWICBitmapSource *)conv, NULL, *w * 4, *w * *h * 4, (BYTE *)px))) {
        free(px);
        px = NULL;
    }
    if (conv)
        IWICFormatConverter_Release(conv);
    if (frame)
        IWICBitmapFrameDecode_Release(frame);
    if (dec)
        IWICBitmapDecoder_Release(dec);
    if (stream)
        IWICStream_Release(stream);
    if (wic)
        IWICImagingFactory_Release(wic);
    return px;
}

/* For the setup window (ui/setup.c), which opens before the menu has a device. The caller keeps it. */
DWORD *menu_picture(const WCHAR *name, UINT *w, UINT *h)
{
    return decode_png(name, w, h);
}

/* Box-filter premultiplied src (sw x sh) down to w x h, straight alpha out. */
static void scale_box(const DWORD *src, UINT sw, UINT sh, DWORD *dst, UINT w, UINT h, UINT pitch)
{
    for (UINT y = 0; y < h; y++) {
        UINT sy0 = y * sh / h, sy1 = (y + 1) * sh / h;
        if (sy1 <= sy0)
            sy1 = sy0 + 1;
        for (UINT x = 0; x < w; x++) {
            UINT sx0 = x * sw / w, sx1 = (x + 1) * sw / w, n = 0, acc[4] = {0, 0, 0, 0}, a;
            if (sx1 <= sx0)
                sx1 = sx0 + 1;
            for (UINT sy = sy0; sy < sy1 && sy < sh; sy++)
                for (UINT sx = sx0; sx < sx1 && sx < sw; sx++, n++)
                    for (int k = 0; k < 4; k++)
                        acc[k] += (src[sy * sw + sx] >> (8 * k)) & 0xFF;
            n = n ? n : 1;
            a = acc[3] / n;
            dst[y * pitch + x] = a << 24 | (a ? (acc[2] / n) * 255 / a : 0) << 16 |
                                 (a ? (acc[1] / n) * 255 / a : 0) << 8 | (a ? (acc[0] / n) * 255 / a : 0);
        }
    }
}

/* The game's menu pictures: which model each is in the disc's files (docs/SUBSYSTEMS.md, "Menu pictures"), and ReJet's
 * own to use if it can't be read. They're traced once, from the player's disc; none come with ReJet. */
static const struct { signed char list; unsigned char index, without; } GAME_PICTURES[SPR_GAME_END - SPR_GAME_SYSTEM] = {
    {2, 68, SPR_MENU_DISPLAY}, {2, 69, SPR_PICT_RUNNER}, {2, 70, SPR_PICT_BALL}, {2, 71, SPR_PICT_SPRAY}, {2, 72, SPR_MENU_AUDIO},
    {2, 73, SPR_PICT_BOLT}, {2, 77, SPR_MENU_GAME}, {2, 76, SPR_MENU_CONTROLS}, {2, 21, SPR_PICT_SPRAY}, {2, 25, SPR_PICT_BOOST},
    {2, 23, SPR_PICT_RUNNER}, {2, 19, SPR_PICT_TAG}, {2, 58, SPR_MENU_CONTROLS}, {2, 57, SPR_MENU_AUDIO}, {2, 56, SPR_PICT_ALERT},
    {-1, 9, SPR_PICT_TAG}, {-1, 10, SPR_PICT_SPRAY}, {-1, 11, SPR_PICT_CANX1},
};
#define GAME_PICTURE_PX 384 /* traced at this size: more than any is drawn at in 4K */

static unsigned char *disc_file(const WCHAR *name, size_t *size)
{
    WCHAR path[MAX_PATH];
    LARGE_INTEGER n;
    DWORD got = 0;
    unsigned char *all = NULL;
    HANDLE f;
    swprintf(path, MAX_PATH, L"%ls\\Media\\%ls", io_disc_dir(), name);
    f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE)
        return NULL;
    if (GetFileSizeEx(f, &n) && n.QuadPart > 0 && n.QuadPart < 64 << 20 && (all = malloc((size_t)n.QuadPart)) != NULL &&
        (!ReadFile(f, all, (DWORD)n.QuadPart, &got, NULL) || got != (DWORD)n.QuadPart)) {
        free(all);
        all = NULL;
    }
    CloseHandle(f);
    *size = got;
    return all;
}

static void edit_pictures(void);
static void versus_pictures(void);

static void game_pictures(void)
{
    static int tried;
    static const WCHAR *const FILES[2] = {L"Garage\\Garage10.dat", L"Mark\\Wall.dat"};
    unsigned char *cover;
    int missing = 0;
    if (tried)
        return;
    tried = 1;
    cover = malloc(GAME_PICTURE_PX * GAME_PICTURE_PX);
    for (int wall = 0; wall < 2 && cover; wall++) {
        size_t size = 0;
        unsigned char *file = disc_file(FILES[wall], &size);
        for (int i = 0; i < SPR_GAME_END - SPR_GAME_SYSTEM; i++) {
            const int id = SPR_GAME_SYSTEM + i;
            if ((GAME_PICTURES[i].list < 0) != wall)
                continue;
            if (!file || !pickit_trace(file, size, GAME_PICTURES[i].list, GAME_PICTURES[i].index, cover, GAME_PICTURE_PX) ||
                (g_spr[id].px = malloc(GAME_PICTURE_PX * GAME_PICTURE_PX * sizeof(DWORD))) == NULL) {
                missing++;
                continue;
            }
            for (int p = 0; p < GAME_PICTURE_PX * GAME_PICTURE_PX; p++)
                g_spr[id].px[p] = cover[p] * 0x01010101u;
            g_spr[id].w = g_spr[id].h = GAME_PICTURE_PX;
            g_spr[id].canvas_h = 150;
        }
        free(file);
    }
    free(cover);
    if (missing)
        log_printf("menu: %d of the game's menu pictures couldn't be read; ReJet's own stand in\n", missing);
    edit_pictures();
    versus_pictures();
}

/* The graffiti editor's pictures are textures, all in one file: sheets of cells, as coverage. */
#define EDIT_LETTERS_ACROSS 19
#define EDIT_LETTER_ROWS 10 /* from the second: the digits and most of the alphabet are drawn in ReJet's own lettering */
static unsigned char *edit_sheet(const unsigned char *file, size_t size, unsigned id, int alpha, int *width)
{
    int dxt3 = 0;
    const unsigned char *in = file ? pickit_texture(file, size, id, width, &dxt3) : NULL;
    const size_t n = in ? (size_t)*width * (size_t)*width : 0;
    FormatInfo fi = {0};
    DWORD *px = n ? malloc(n * sizeof *px) : NULL;
    unsigned char *cover = n ? malloc(n) : NULL;
    if (!px || !cover) {
        free(px);
        free(cover);
        return NULL;
    }
    fi.dxt = 1;
    fi.bpp = dxt3 ? 8 : 4;
    fi.host = fi.host_dxt = dxt3 ? D3DFMT_DXT3 : D3DFMT_DXT1;
    dxt_decode(&fi, in, (unsigned)*width, (unsigned)*width, px);
    for (size_t i = 0; i < n; i++) /* black shapes on nothing, or white ones on black */
        cover[i] = (unsigned char)(alpha ? px[i] >> 24 : (px[i] >> 8 & 0xFF) * (px[i] >> 24) / 255);
    free(px);
    return cover;
}

/* A w x h piece of a sheet as sprite `id`, k times larger. */
static int edit_sprite(int id, const unsigned char *sheet, int width, int x, int y, int w, int h, int k, float canvas_h)
{
    const size_t n = (size_t)(w * k) * (size_t)(h * k);
    unsigned char *big;
    if (!sheet || x + w > width || y + h > width || (big = malloc(n)) == NULL)
        return 0;
    pickit_enlarge(sheet + y * width + x, width, w, h, k, big);
    g_spr[id].px = malloc(n * sizeof(DWORD));
    for (size_t i = 0; g_spr[id].px && i < n; i++)
        g_spr[id].px[i] = big[i] * 0x01010101u;
    free(big);
    g_spr[id].w = (UINT)(w * k);
    g_spr[id].h = (UINT)(h * k);
    g_spr[id].canvas_h = canvas_h;
    return g_spr[id].px != NULL;
}

static void edit_pictures(void)
{
    static const struct { unsigned char sheet, row; } CELL[SPR_EDIT_TOOLS_END - SPR_EDIT_SPRAY] = {
        {0, 0}, {0, 1}, {0, 2}, {1, 0}, {0, 3}, {0, 4}, {0, 6}, {1, 1}, {1, 2}, {1, 3}, {1, 4}, {1, 5}, {1, 6}, {1, 7}};
    size_t size = 0;
    unsigned char *file = disc_file(L"Mark\\tex_eng.dat", &size), *sheet[4];
    int width[4] = {0}, ok = 1;
    sheet[0] = edit_sheet(file, size, 0x38BE087Eu, 0, &width[0]);
    sheet[1] = edit_sheet(file, size, 0x38BE087Bu, 0, &width[1]);
    sheet[2] = edit_sheet(file, size, 0x398C844Bu, 0, &width[2]);
    sheet[3] = edit_sheet(file, size, 0x4FB8F88Fu, 1, &width[3]);
    for (int i = 0; i < SPR_EDIT_TOOLS_END - SPR_EDIT_SPRAY; i++) { /* each in a frame, which is left out */
        const int s = CELL[i].sheet, edge = s && CELL[i].row ? 2 : 5;
        ok &= edit_sprite(SPR_EDIT_SPRAY + i, sheet[s], width[s], edge, CELL[i].row * 64 + edge, 64 - 2 * edge, 64 - 2 * edge, 6, 100);
    }
    ok &= edit_sprite(SPR_EDIT_STAMPS, sheet[2], width[2], 0, 0, 256, 256, 5, 560);
    ok &= edit_sprite(SPR_EDIT_LETTERS, sheet[3], width[3], 0, 26, EDIT_LETTERS_ACROSS * 26, EDIT_LETTER_ROWS * 26, 3, 400);
    for (int i = 0; i < 4; i++)
        free(sheet[i]);
    free(file);
    if (!ok) {
        for (int i = SPR_EDIT_SPRAY; i < SPR_EDIT_END; i++) {
            free(g_spr[i].px);
            g_spr[i].px = NULL;
        }
        log_printf("menu: the graffiti editor's pictures couldn't be read; the game's own editor is shown\n");
    }
}

/* VS Mode's portraits and stage pictures, on two sheets of the garage file. */
static void versus_pictures(void)
{
    size_t all = 0, size = 0;
    unsigned char *file = disc_file(L"Garage\\Garage11.dat", &all);
    const unsigned char *list = file ? pickit_list(file, all, 1, &size) : NULL;
    int width = 0, ok = 1;
    for (int i = 0; i < 6 && ok; i++) {
        const int faces = i < 3, id = SPR_VS_FACES + i, w = faces ? 990 : 801, h = faces ? 90 : 153, y = faces ? i * 90 : 482 + (i - 3) * 153;
        int dxt3 = 0;
        const unsigned char *in = pickit_texture(list, size, faces ? 0x497F556Au : 0x565D4EABu, &width, &dxt3);
        FormatInfo fi = {0};
        DWORD *px = in && width == 1024 ? malloc(1024 * 1024 * sizeof *px) : NULL;
        fi.dxt = 1;
        fi.bpp = dxt3 ? 8 : 4;
        fi.host = fi.host_dxt = dxt3 ? D3DFMT_DXT3 : D3DFMT_DXT1;
        g_spr[id].px = malloc((size_t)(w * 2) * (size_t)(h * 2) * sizeof(DWORD));
        if ((ok = px && g_spr[id].px) != 0) {
            dxt_decode(&fi, in, 1024, 1024, px);
            pickit_enlarge_picture((const unsigned *)px + y * 1024, 1024, w, h, 2, (unsigned *)g_spr[id].px);
            for (int p = 0; p < w * 2 * h * 2; p++)
                g_spr[id].px[p] |= 0xFF000000u;
            g_spr[id].w = (UINT)w * 2;
            g_spr[id].h = (UINT)h * 2;
            g_spr[id].canvas_h = 1000; /* never smaller than it is */
        }
        free(px);
    }
    free(file);
    if (!ok) {
        for (int i = SPR_VS_FACES; i < SPR_VS_END; i++) {
            free(g_spr[i].px);
            g_spr[i].px = NULL;
        }
        log_printf("menu: VS Mode's pictures couldn't be read; the game's own pages are shown\n");
    }
}

/* One of the game's pictures, or ReJet's own if it couldn't be read. */
static int game_picture(int id)
{
    return g_spr[id].aw ? id : GAME_PICTURES[id - SPR_GAME_SYSTEM].without;
}

/* Pack the sprites at the size they are drawn (box-filtered, so they stay crisp) into g_spr_tex. */
static void build_sprites(void)
{
    UINT x = 0, y = 0, row = 0, most;
    D3DLOCKED_RECT lr;
    D3DCAPS9 caps;
    most = SUCCEEDED(IDirect3DDevice9Ex_GetDeviceCaps(DEV, &caps)) && caps.MaxTextureWidth >= 8192 && caps.MaxTextureHeight >= 8192 ? 8192 : 4096;
    if (g_spr_tex) {
        IDirect3DTexture9_Release(g_spr_tex);
        g_spr_tex = NULL;
    }
    game_pictures();
    if (g_logo_px) {
        g_spr[SPR_LOGO].px = g_logo_px, g_spr[SPR_LOGO].w = g_logo_w, g_spr[SPR_LOGO].h = g_logo_h;
        g_spr[SPR_LOGO].canvas_h = SPLASH_LOGO_H / 1.25f;
    }
    for (int i = 0; i < achkit_count() && i < ACH_MAX; i++)
        if (!g_spr[SPR_ACH0 + i].res) {
            const char *key = achkit_def(i)->key;
            int n = swprintf(g_ach_res[i], 48, L"ACH_");
            for (int c = 0; key[c] && n < 47; c++)
                g_ach_res[i][n++] = (WCHAR)(key[c] >= 'a' && key[c] <= 'z' ? key[c] - 32 : key[c]);
            g_ach_res[i][n] = 0;
            g_spr[SPR_ACH0 + i].res = g_ach_res[i];
            g_spr[SPR_ACH0 + i].canvas_h = ACH_ICON_H;
        }
    for (g_spr_size = 2048;; g_spr_size *= 2) { /* pack; a size up if they don't fit */
        x = y = row = 0;
        for (int i = 0; i < SPR_COUNT; i++) {
            if (!g_spr[i].px && g_spr[i].res)
                g_spr[i].px = decode_png(g_spr[i].res, &g_spr[i].w, &g_spr[i].h);
            g_spr[i].ah = g_spr[i].px ? (UINT)(g_spr[i].canvas_h * g_scale * 1.25f + 0.5f) : 0;
            if (g_spr[i].ah > g_spr[i].h)
                g_spr[i].ah = g_spr[i].h;
            g_spr[i].aw = g_spr[i].px ? (UINT)((float)g_spr[i].ah * g_spr[i].w / g_spr[i].h + 0.5f) : 0;
            if (x + g_spr[i].aw + 2 > g_spr_size) {
                x = 0;
                y += row + 2;
                row = 0;
            }
            g_spr[i].ax = x;
            g_spr[i].ay = y;
            x += g_spr[i].aw + 2;
            row = g_spr[i].ah > row ? g_spr[i].ah : row;
        }
        if (y + row <= g_spr_size)
            break;
        if (g_spr_size >= most)
            return;
    }
    if (FAILED(IDirect3DDevice9Ex_CreateTexture(DEV, g_spr_size, g_spr_size, 1, D3DUSAGE_DYNAMIC, D3DFMT_A8R8G8B8,
                                                D3DPOOL_DEFAULT, &g_spr_tex, NULL)))
        return;
    if (SUCCEEDED(IDirect3DTexture9_LockRect(g_spr_tex, 0, &lr, NULL, D3DLOCK_DISCARD))) {
        for (UINT j = 0; j < g_spr_size; j++)
            memset((BYTE *)lr.pBits + (size_t)j * lr.Pitch, 0, g_spr_size * 4);
        for (int i = 0; i < SPR_COUNT; i++)
            if (g_spr[i].px && g_spr[i].aw)
                scale_box(g_spr[i].px, g_spr[i].w, g_spr[i].h,
                          (DWORD *)((BYTE *)lr.pBits + (size_t)g_spr[i].ay * lr.Pitch) + g_spr[i].ax, g_spr[i].aw,
                          g_spr[i].ah, (UINT)lr.Pitch / 4);
        IDirect3DTexture9_UnlockRect(g_spr_tex, 0);
    }
}

static float canvas_scale(UINT bw, UINT bh, int menu_fit)
{
    const float scale = (float)bh / 960.0f, wide = menu_fit ? 960.0f * 16.0f / 9.0f : 1280.0f;
    return (float)bw < wide * scale ? (float)bw / wide : scale; /* narrower: fit the width */
}

static int build_atlas(UINT bw, UINT bh)
{
    static const struct { const WCHAR *face; int size, weight, italic; } fonts[FONT_COUNT] = {
        /* Barlow, embedded (ui/fonts.c): the same on Windows and the Steam Deck, which has no Bahnschrift */
        {FONT_FACE_TITLE, 64, FW_BOLD, 0},
        {FONT_FACE_LABEL, 36, FW_NORMAL, 0}, /* 36: Barlow Condensed's capitals match Bahnschrift's at 34 */
        {FONT_FACE_TEXT, 24, FW_NORMAL, 0},
        {FONT_FACE_TITLE, 37, FW_BOLD, 0}, /* the ReJet menu's rows; the small font has the letters it lacks (row_font) */
        {FONT_FACE_TEXT, 50, FW_NORMAL, 0}, /* speech bubbles: as light as the game's own letters */
    };
    HDC dc = CreateCompatibleDC(NULL);
    BITMAPINFO bi;
    DWORD *bits = NULL;
    HBITMAP bm;
    int x = 0, y = 0, row = 0, logo_top;
    UINT lw = 0, lh = 0;
    DWORD *logo = NULL;
    D3DLOCKED_RECT lr;

    if (g_atlas) {
        IDirect3DTexture9_Release(g_atlas);
        g_atlas = NULL;
    }
    g_bw = bw;
    g_bh = bh;
    g_atlas_fit = g_menu_fit;
    g_scale = canvas_scale(bw, bh, g_menu_fit);
    g_ox = ((float)bw - 1280.0f * g_scale) * 0.5f;
    g_oy = ((float)bh - 960.0f * g_scale) * 0.5f;
    g_atlas_h = g_scale > 1.51f ? ATLAS * 3 / 2 : ATLAS;
    logo_top = g_atlas_h - 8;

    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = ATLAS;
    bi.bmiHeader.biHeight = -g_atlas_h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
    if (!bm || !bits) {
        DeleteDC(dc);
        return 0;
    }
    SelectObject(dc, bm);
    SetTextColor(dc, RGB(255, 255, 255));
    SetBkMode(dc, TRANSPARENT);
    if (g_logo_px) { /* the logo goes in the bottom-left of the atlas, at the size it is drawn */
        lh = (UINT)(90.0f * g_scale + 0.5f); /* a little above the drawn size (76) */
        if (lh > g_logo_h)
            lh = g_logo_h;
        lw = (UINT)((float)lh * (float)g_logo_w / (float)g_logo_h + 0.5f);
        if (lw > ATLAS - 16) {
            lw = ATLAS - 16;
            lh = (UINT)((float)lw * (float)g_logo_h / (float)g_logo_w + 0.5f);
        }
        logo_top = g_atlas_h - 8 - (int)lh;
        g_lu0 = 0.5f / ATLAS;
        g_lv0 = ((float)logo_top + 0.5f) / (float)g_atlas_h;
        g_lu1 = ((float)lw - 0.5f) / ATLAS;
        g_lv1 = ((float)(logo_top + (int)lh) - 0.5f) / (float)g_atlas_h;
        g_logo_aspect = (float)g_logo_w / (float)g_logo_h;
    }
    { /* room for the button shapes, bottom right (above the white block), one icon tall */
        int s = (int)(44.0f * g_scale + 0.5f), sx = ATLAS - 12, top = g_atlas_h - 12 - s;
        static const int widths[SHAPE_COUNT] = {1, 2, 1, 1, 1, 1, 1}; /* circle, pill, cross, the symbols (in icon heights) */
        for (int k = SHAPE_COUNT - 1; k >= 0; k--) {
            int w = s * widths[k];
            sx -= w + 6;
            g_shape[k].u0 = (float)sx / ATLAS;
            g_shape[k].v0 = (float)top / (float)g_atlas_h;
            g_shape[k].u1 = (float)(sx + w) / ATLAS;
            g_shape[k].v1 = (float)(top + s) / (float)g_atlas_h;
            g_shape[k].w = (float)w;
            g_shape[k].h = (float)s;
        }
        if (top - 4 < logo_top)
            logo_top = top - 4; /* fonts stop above them too */
    }
    fonts_load(); /* Barlow, from rejet.dll */
    for (int f = 0; f < FONT_COUNT; f++) {
        int px = (int)((float)fonts[f].size * g_scale + 0.5f);
        HFONT h = CreateFontW(-px, 0, 0, 0, fonts[f].weight, fonts[f].italic, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS,
                              CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, fonts[f].face);
        HGDIOBJ old = SelectObject(dc, h);
        TEXTMETRICW tm;
        int pad = (fonts[f].italic ? px / 3 : px / 8) + 3; /* margin both sides: overhangs and filtering */
        GetTextMetricsW(dc, &tm);
        {
            WCHAR got[64];
            GetTextFaceW(dc, 64, got);
            if (wcscmp(got, fonts[f].face))
                log_printf("menu: font %ls not found; using %ls\n", fonts[f].face, got);
        }
        g_font_px[f] = (float)tm.tmHeight;
        g_font_base[f] = (float)tm.tmAscent;
        g_font_cap[f] = font_cap_height(dc, (float)px * 0.7f); /* GDI's own figure is wrong for some faces */
        g_font_shift[f] = font_centre_shift((float)tm.tmHeight, (float)tm.tmAscent, g_font_cap[f]);
        g_font_base[f] += g_font_shift[f];
        for (int c = FIRST_CHAR; c <= (f == FONT_SMALL || f == FONT_ROW || f == FONT_TALK ? LAST_CHAR : LAST_ASCII); c++) {
            WCHAR wc = (WCHAR)c; /* Latin-1 is Unicode's first 256 */
            SIZE sz;
            int cw;
            Glyph *g = &g_glyph[f][c - FIRST_CHAR];
            memset(g, 0, sizeof *g);
            if (c > LAST_ASCII && c < 0xA1)
                continue;
            if (f == FONT_ROW && c > LAST_ASCII && !strchr("\xe7\xf1", c)) /* the languages' own names */
                continue;
            if (f == FONT_TITLE && !strchr("ReJt", c)) /* the title font only writes "ReJet" (no logo) */
                continue;
            GetTextExtentPoint32W(dc, &wc, 1, &sz);
            cw = sz.cx + 2 * pad;
            if (x + cw > ATLAS) {
                x = 0;
                y += row + 6;
                row = 0;
            }
            if (y + tm.tmHeight > logo_top - 4) {
                log_printf("menu: font atlas full at font %d, character %d\n", f, c);
                break;
            }
            TextOutW(dc, x + pad, y, &wc, 1);
            g->u0 = (float)x / ATLAS;
            g->v0 = (float)y / (float)g_atlas_h;
            g->u1 = (float)(x + cw) / ATLAS;
            g->v1 = (float)(y + tm.tmHeight) / (float)g_atlas_h;
            g->w = (float)cw;
            g->h = (float)tm.tmHeight;
            g->adv = (float)sz.cx;
            x += cw + 6; /* gaps keep neighbours out of the bilinear filter */
            g->left = (float)pad;
            if (tm.tmHeight > row)
                row = tm.tmHeight;
        }
        SelectObject(dc, old);
        DeleteObject(h);
    }
    GdiFlush();
    /* controller button shapes (white coverage, tinted when drawn), bottom right */
    for (int k = 0; k < SHAPE_COUNT; k++) {
        Shape *sh = &g_shape[k];
        int w = (int)sh->w, h = (int)sh->h, x0 = (int)(sh->u0 * ATLAS), y0 = (int)(sh->v0 * (float)g_atlas_h + 0.5f);
        for (int j = 0; j < h; j++)
            for (int i = 0; i < w; i++) {
                float px = (float)i + 0.5f - (float)w * 0.5f, py = (float)j + 0.5f - (float)h * 0.5f, d;
                if (k == SHAPE_CROSS) { /* d-pad: two rounded bars */
                    float arm = (float)h * 0.5f - 1, bar = (float)h * 0.17f;
                    d = sdf_box(px, py, arm, bar, bar * 0.4f);
                    d = fminf(d, sdf_box(px, py, bar, arm, bar * 0.4f));
                }
                else if (k >= SHAPE_PS_CROSS)
                    d = btnkit_symbol(FACE_CROSS + k - SHAPE_PS_CROSS, px, py, (float)h);
                else { /* circle or pill: a box with fully rounded ends */
                    float hh = (float)h * 0.5f - 1;
                    d = sdf_box(px, py, (float)w * 0.5f - 1, hh, hh);
                }
                bits[(y0 + j) * ATLAS + x0 + i] = (DWORD)(clamp01(0.5f - d) * 255.0f);
            }
    }
    /* a white block in the bottom-right corner for solid fills */
    for (int j = g_atlas_h - 6; j < g_atlas_h; j++)
        for (int i = ATLAS - 6; i < ATLAS; i++)
            bits[j * ATLAS + i] = 0x00FFFFFFu;
    g_white_u = (ATLAS - 3.0f) / ATLAS;
    g_white_v = ((float)g_atlas_h - 3.0f) / (float)g_atlas_h;

    if (SUCCEEDED(IDirect3DDevice9Ex_CreateTexture(DEV, ATLAS, (UINT)g_atlas_h, 1, D3DUSAGE_DYNAMIC, D3DFMT_A8R8G8B8,
                                                   D3DPOOL_DEFAULT, &g_atlas, NULL)) &&
        SUCCEEDED(IDirect3DTexture9_LockRect(g_atlas, 0, &lr, NULL, D3DLOCK_DISCARD))) {
        for (int j = 0; j < g_atlas_h; j++) {
            DWORD *dst = (DWORD *)((BYTE *)lr.pBits + (size_t)j * lr.Pitch);
            const DWORD *src = bits + (size_t)j * ATLAS;
            for (int i = 0; i < ATLAS; i++) /* coverage (grey text) -> alpha on white */
                dst[i] = (src[i] & 0xFF) << 24 | 0x00FFFFFFu;
        }
        if (lw && (logo = (DWORD *)malloc((size_t)lw * lh * 4)) != NULL) {
            scale_logo(logo, lw, lh, lw);
            for (UINT j = 0; j < lh; j++) {
                DWORD *dst = (DWORD *)((BYTE *)lr.pBits + (size_t)(logo_top + (int)j) * lr.Pitch);
                for (UINT i = 0; i < lw; i++) { /* premultiplied -> straight alpha */
                    DWORD p = logo[j * lw + i], a = p >> 24;
                    DWORD r = a ? ((p >> 16) & 0xFF) * 255 / a : 0, g = a ? ((p >> 8) & 0xFF) * 255 / a : 0,
                          b = a ? (p & 0xFF) * 255 / a : 0;
                    dst[i] = a << 24 | (r > 255 ? 255 : r) << 16 | (g > 255 ? 255 : g) << 8 | (b > 255 ? 255 : b);
                }
            }
            free(logo);
        }
        IDirect3DTexture9_UnlockRect(g_atlas, 0);
    }
    DeleteObject(bm);
    DeleteDC(dc);
    build_sprites();
    return g_atlas != NULL;
}

/* The canvas not in use, with all that build_atlas makes: building one takes a large part of a second on a Steam Deck,
 * too long to do each time the menu opens and closes. */
static struct {
    IDirect3DTexture9 *atlas, *spr_tex;
    UINT bw, bh, spr_size;
    int fit, atlas_h;
    float scale, ox, oy, lu0, lv0, lu1, lv1, white_u, white_v;
    float px[FONT_COUNT], base[FONT_COUNT], cap[FONT_COUNT], shift[FONT_COUNT];
    Glyph glyph[FONT_COUNT][LAST_CHAR - FIRST_CHAR + 1];
    Shape shape[SHAPE_COUNT];
    struct { UINT ax, ay, aw, ah; } spr[SPR_COUNT];
} g_other;

#define SWAP(type, a, b) do { type was_ = (a); (a) = (b); (b) = was_; } while (0)
static void swap_bytes(void *a, void *b, size_t n)
{
    unsigned char *x = a, *y = b;
    for (size_t i = 0; i < n; i++)
        SWAP(unsigned char, x[i], y[i]);
}

static void swap_canvas(void)
{
    SWAP(IDirect3DTexture9 *, g_atlas, g_other.atlas);
    SWAP(IDirect3DTexture9 *, g_spr_tex, g_other.spr_tex);
    SWAP(UINT, g_bw, g_other.bw);
    SWAP(UINT, g_bh, g_other.bh);
    SWAP(UINT, g_spr_size, g_other.spr_size);
    SWAP(int, g_atlas_fit, g_other.fit);
    SWAP(int, g_atlas_h, g_other.atlas_h);
    SWAP(float, g_scale, g_other.scale);
    SWAP(float, g_ox, g_other.ox);
    SWAP(float, g_oy, g_other.oy);
    SWAP(float, g_lu0, g_other.lu0);
    SWAP(float, g_lv0, g_other.lv0);
    SWAP(float, g_lu1, g_other.lu1);
    SWAP(float, g_lv1, g_other.lv1);
    SWAP(float, g_white_u, g_other.white_u);
    SWAP(float, g_white_v, g_other.white_v);
    swap_bytes(g_font_px, g_other.px, sizeof g_font_px);
    swap_bytes(g_font_base, g_other.base, sizeof g_font_base);
    swap_bytes(g_font_cap, g_other.cap, sizeof g_font_cap);
    swap_bytes(g_font_shift, g_other.shift, sizeof g_font_shift);
    swap_bytes(g_glyph, g_other.glyph, sizeof g_glyph);
    swap_bytes(g_shape, g_other.shape, sizeof g_shape);
    for (int i = 0; i < SPR_COUNT; i++) {
        SWAP(UINT, g_spr[i].ax, g_other.spr[i].ax);
        SWAP(UINT, g_spr[i].ay, g_other.spr[i].ay);
        SWAP(UINT, g_spr[i].aw, g_other.spr[i].aw);
        SWAP(UINT, g_spr[i].ah, g_other.spr[i].ah);
    }
}

/* Has the canvas for this back buffer and g_menu_fit in use. Both are built at once, behind the start-up splash; where
 * they're the same size (16:9 and wider), one does for both. */
static void choose_canvas(UINT bw, UINT bh)
{
    const int fit = g_menu_fit, same = canvas_scale(bw, bh, 0) == canvas_scale(bw, bh, 1);
    if (g_atlas && g_bw == bw && g_bh == bh) {
        if (same)
            g_atlas_fit = fit;
        if (g_atlas_fit == fit)
            return;
        if (g_other.atlas && g_other.bw == bw && g_other.bh == bh && g_other.fit == fit) {
            swap_canvas();
            return;
        }
    }
    if (!same) {
        g_menu_fit = !fit;
        build_atlas(bw, bh);
        swap_canvas();
        g_menu_fit = fit;
    }
    build_atlas(bw, bh);
}

/* ------------------------------------------------------------------ drawing */

typedef struct Vertex {
    float x, y, z, rhw;
    DWORD c;
    float u, v;
} Vertex;
#define FVF (D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1)
#define MAX_VERTS 24576
static Vertex g_v[MAX_VERTS];
static int g_nv;
static IDirect3DStateBlock9 *g_state;
static float g_fade = 1.0f; /* opacity for what is drawn next (animations) */
static ULONG g_map_frame = 0x80000000u; /* the last with ReJet's map on screen (menu_map_front) */
static float g_italic;      /* slant for text drawn next: the top of each glyph shifts right by this much of its height */

static float X(float x) { return g_ox + x * g_scale; }
/* The screen's edges on the canvas (beyond 0..1280 on wide screens). */
/* While one player's split-screen HUD draws, the "screen" is their viewport (back-buffer pixels, draw_split_hud). */
static int g_view_on;
static float g_view_x0, g_view_y0, g_view_x1, g_view_y1;
static float canvas_left(void) { return g_view_on ? (g_view_x0 - g_ox) / g_scale : -g_ox / g_scale; }
static float canvas_right(void) { return g_view_on ? (g_view_x1 - g_ox) / g_scale : 1280.0f + g_ox / g_scale; }
static float canvas_top(void) { return g_view_on ? (g_view_y0 - g_oy) / g_scale : -g_oy / g_scale; }
static float canvas_bottom(void) { return g_view_on ? (g_view_y1 - g_oy) / g_scale : 960.0f + g_oy / g_scale; }
static float Y(float y) { return g_oy + y * g_scale; }

#define MAX_SPR_VERTS 2400
static Vertex g_sv[MAX_SPR_VERTS]; /* HUD sprites, drawn after the batch with g_spr_tex */
static int g_nsv;

/* Part of sprite `id` (u0..u1 across it, 0..1) at (x, y) on the canvas, h tall; returns the width. */
static float sprite_part(int id, float x, float y, float h, float u0, float u1, DWORD c)
{
    float w, tu0, tu1, tv0, tv1, px0, py0, px1, py1;
    Vertex *v = g_sv + g_nsv;
    if (id < 0 || id >= SPR_COUNT || !g_spr[id].aw || !g_spr_tex || g_nsv + 6 > MAX_SPR_VERTS)
        return 0;
    w = h * (float)g_spr[id].w / (float)g_spr[id].h * (u1 - u0);
    tu0 = ((float)g_spr[id].ax + u0 * g_spr[id].aw) / g_spr_size;
    tu1 = ((float)g_spr[id].ax + u1 * g_spr[id].aw) / g_spr_size;
    tv0 = ((float)g_spr[id].ay + 0.5f) / g_spr_size;
    tv1 = ((float)(g_spr[id].ay + g_spr[id].ah) - 0.5f) / g_spr_size;
    px0 = X(x) - 0.5f;
    py0 = Y(y) - 0.5f;
    px1 = X(x + w) - 0.5f;
    py1 = Y(y + h) - 0.5f;
    c = with_alpha(c, g_fade);
    v[0] = (Vertex){px0, py0, 0, 1, c, tu0, tv0};
    v[1] = (Vertex){px1, py0, 0, 1, c, tu1, tv0};
    v[2] = (Vertex){px0, py1, 0, 1, c, tu0, tv1};
    v[3] = v[1];
    v[4] = (Vertex){px1, py1, 0, 1, c, tu1, tv1};
    v[5] = v[2];
    g_nsv += 6;
    return w;
}

static float sprite(int id, float x, float y, float h, DWORD c)
{
    return sprite_part(id, x, y, h, 0, 1, c);
}

/* The width of sprite `id` drawn h tall. */
static float sprite_width(int id, float h)
{
    return id >= 0 && id < SPR_COUNT && g_spr[id].h ? h * (float)g_spr[id].w / (float)g_spr[id].h : 0;
}

/* Achievement `i`'s icon (-1: none in particular), or the trophy if it has none. */
static int ach_icon(int i)
{
    return i >= 0 && i < ACH_MAX && g_spr[SPR_ACH0 + i].aw ? SPR_ACH0 + i : SPR_MENU_ACH;
}

/* Achievement `i`'s icon in a box h tall centred on cx, as the wall, the panel and the banner draw it. The icons share one
 * canvas, sized and balanced in it, so they all go in at one height; the trophy stands in at its own size. */
static void ach_icon_draw(int i, float cx, float y, float h, DWORD c)
{
    int id = ach_icon(i);
    float ih = id == SPR_MENU_ACH ? h * 0.8f : h;
    sprite(id, cx - sprite_width(id, ih) / 2, y + (h - ih) / 2, ih, c);
}

/* The width hud_number would draw s at, h tall. */
/* Each glyph's ink across the digits strip (0..1 of its width), so numbers are spaced by their
 * shapes, not their cells (a 1 is narrow). */
enum { GLYPHS = 13 };
static float g_glyph_l[GLYPHS], g_glyph_r[GLYPHS];
static int g_glyphs;
static void glyph_bounds(void)
{
    const DWORD *px = g_spr[SPR_DIGITS].px;
    UINT w = g_spr[SPR_DIGITS].w, h = g_spr[SPR_DIGITS].h, cw = w / GLYPHS;
    if (g_glyphs || !px || !cw)
        return;
    for (UINT k = 0; k < GLYPHS; k++) {
        UINT l = cw, r = 0;
        for (UINT y = 0; y < h; y++)
            for (UINT x = 0; x < cw; x++)
                if (px[y * w + k * cw + x] >> 24 > 64) {
                    l = x < l ? x : l;
                    r = x + 1 > r ? x + 1 : r;
                }
        if (r <= l) /* an empty cell: use all of it */
            l = 0, r = cw;
        g_glyph_l[k] = (float)(k * cw + l) / (float)w;
        g_glyph_r[k] = (float)(k * cw + r) / (float)w;
    }
    g_glyphs = 1;
}

static void box(float x0, float y0, float x1, float y1, float skew, DWORD c);
static void soft_box(float x0, float y0, float x1, float y1, DWORD c);
static void turn_drawn(int v0, int s0, float degrees, float cx, float cy);
static void tri(float ax, float ay, float bx, float by, float cx, float cy, DWORD c);
static void soft_shape(const float *p, int n, float ox, float oy, float k, DWORD c);

/* A number in the HUD's digits (sprite strip: 0-9, x, comma, full stop), h tall, glyphs a little apart; returns
 * the width. With draw 0 it only measures. */
static float hud_number_at(const char *s, float x, float y, float h, DWORD c, int draw)
{
    float x0 = x, gap = h * 0.04f;
    glyph_bounds();
    for (; *s; s++) {
        int k = *s >= '0' && *s <= '9' ? *s - '0' : *s == 'x' ? 10 : *s == ',' ? 11 : *s == '.' ? 12 : -1;
        if (k >= 0 && g_glyphs) {
            float w = sprite_width(SPR_DIGITS, h) * (g_glyph_r[k] - g_glyph_l[k]);
            if (draw)
                sprite_part(SPR_DIGITS, x, y, h, g_glyph_l[k], g_glyph_r[k], c);
            x += w + gap;
        }
        else
            x += h * 0.3f;
    }
    return x - x0 - (x > x0 ? gap : 0);
}

/* As hud_number_at, but every digit in a cell as wide as the widest, glyphs centred, so a changing
 * number keeps its width (timers). */
static float hud_number_fixed(const char *s, float x, float y, float h, DWORD c, int draw)
{
    float x0 = x, gap = h * 0.04f, cell = 0;
    glyph_bounds();
    if (!g_glyphs)
        return hud_number_at(s, x, y, h, c, draw);
    for (int k = 0; k < 10; k++)
        if (g_glyph_r[k] - g_glyph_l[k] > cell)
            cell = g_glyph_r[k] - g_glyph_l[k];
    cell *= sprite_width(SPR_DIGITS, h);
    for (; *s; s++) {
        int k = *s >= '0' && *s <= '9' ? *s - '0' : -1;
        if (k >= 0) {
            float w = sprite_width(SPR_DIGITS, h) * (g_glyph_r[k] - g_glyph_l[k]);
            if (draw)
                sprite_part(SPR_DIGITS, x + (cell - w) / 2, y, h, g_glyph_l[k], g_glyph_r[k], c);
            x += cell + gap;
        }
        else
            x += h * 0.3f;
    }
    return x - x0 - (x > x0 ? gap : 0);
}

static float hud_number(const char *s, float x, float y, float h, DWORD c)
{
    return hud_number_at(s, x, y, h, c, 1);
}

static float hud_number_width(const char *s, float h)
{
    return hud_number_at(s, 0, 0, h, 0, 0);
}

/* A word beside a number h tall whose top is at y, on its baseline. The sizes go with the pictures (tools/art/hud_digits.py):
 * at them the words' outline is as thick as the number's. Returns the width. */
#define WORD_PTS 0.608f
#define WORD_TRICKS 0.837f
#define WORD_GET 0.728f
#define WORD_ORD 0.564f

static float hud_word(int word, float size, float x, float y, float h, DWORD c)
{
    return sprite(word, x, y + h * (0.95f - 0.964f * size), h * size, c);
}

/* A quad in back-buffer pixels; `skew` shifts the top edge right (parallelograms). */
static float g_clip_x0, g_clip_x1; /* when x1 > x0: quads are cut to these back-buffer columns (the scrolling help) */

static void quad_px(float x0, float y0, float x1, float y1, float skew, DWORD c, float u0, float v0, float u1, float v1)
{
    Vertex *v = g_v + g_nv;
    if (g_nv + 6 > MAX_VERTS)
        return;
    if (g_clip_x1 > g_clip_x0) {
        if (x1 <= g_clip_x0 || x0 >= g_clip_x1)
            return;
        if (x0 < g_clip_x0) { /* cut the left, its texture with it */
            u0 += (u1 - u0) * (g_clip_x0 - x0) / (x1 - x0);
            x0 = g_clip_x0;
        }
        if (x1 > g_clip_x1) {
            u1 -= (u1 - u0) * (x1 - g_clip_x1) / (x1 - x0);
            x1 = g_clip_x1;
        }
    }
    x0 -= 0.5f; x1 -= 0.5f; y0 -= 0.5f; y1 -= 0.5f;
    v[0] = (Vertex){x0 + skew, y0, 0, 1, c, u0, v0};
    v[1] = (Vertex){x1 + skew, y0, 0, 1, c, u1, v0};
    v[2] = (Vertex){x0, y1, 0, 1, c, u0, v1};
    v[3] = v[1];
    v[4] = (Vertex){x1, y1, 0, 1, c, u1, v1};
    v[5] = v[2];
    g_nv += 6;
}

/* A solid parallelogram on the canvas. */
static void box(float x0, float y0, float x1, float y1, float skew, DWORD c)
{
    quad_px(X(x0), Y(y0), X(x1), Y(y1), skew * g_scale, with_alpha(c, g_fade), g_white_u, g_white_v, g_white_u,
            g_white_v);
}

/* A solid triangle on the canvas (the menu's icons). */
static void tri(float ax, float ay, float bx, float by, float cx, float cy, DWORD c)
{
    Vertex *v = g_v + g_nv;
    DWORD col = with_alpha(c, g_fade);
    if (g_nv + 3 > MAX_VERTS)
        return;
    v[0] = (Vertex){X(ax) - 0.5f, Y(ay) - 0.5f, 0, 1, col, g_white_u, g_white_v};
    v[1] = (Vertex){X(bx) - 0.5f, Y(by) - 0.5f, 0, 1, col, g_white_u, g_white_v};
    v[2] = (Vertex){X(cx) - 0.5f, Y(cy) - 0.5f, 0, 1, col, g_white_u, g_white_v};
    g_nv += 3;
}

/* A triangle with a colour per corner (blended across it): the HUD's gradients. */
static void tri3(float ax, float ay, DWORD ca, float bx, float by, DWORD cb, float cx, float cy, DWORD cc)
{
    Vertex *v = g_v + g_nv;
    if (g_nv + 3 > MAX_VERTS)
        return;
    v[0] = (Vertex){X(ax) - 0.5f, Y(ay) - 0.5f, 0, 1, with_alpha(ca, g_fade), g_white_u, g_white_v};
    v[1] = (Vertex){X(bx) - 0.5f, Y(by) - 0.5f, 0, 1, with_alpha(cb, g_fade), g_white_u, g_white_v};
    v[2] = (Vertex){X(cx) - 0.5f, Y(cy) - 0.5f, 0, 1, with_alpha(cc, g_fade), g_white_u, g_white_v};
    g_nv += 3;
}

/* A colour between a and b (0..1), alpha from a. */
static DWORD mix(DWORD a, DWORD b, float f)
{
    DWORD r = 0;
    for (int sh = 0; sh < 24; sh += 8) {
        float ca = (float)(a >> sh & 0xFF), cb = (float)(b >> sh & 0xFF);
        r |= (DWORD)(ca + (cb - ca) * f + 0.5f) << sh;
    }
    return r | (a & 0xFF000000u);
}

static float text_width(int font, const char *s)
{
    float w = 0;
    for (; *s; s++)
        if ((unsigned char)*s >= FIRST_CHAR && (unsigned char)*s <= LAST_CHAR)
            w += g_glyph[font][(unsigned char)*s - FIRST_CHAR].adv;
    return w * g_tscale / g_scale; /* canvas units */
}

/* Text on the canvas at (x, y) = top left; align 0 left, 1 centre, 2 right. Light text gets a
 * drop shadow; dark text (ink on the yellow field) none, where it would only smear the letters. */
static void text(int font, float x, float y, int align, DWORD c, const char *s)
{
    float px, py = Y(y) + g_font_shift[font] * g_tscale, w = text_width(font, s);
    int light = ((c >> 16 & 0xFF) * 3 + (c >> 8 & 0xFF) * 6 + (c & 0xFF)) / 10 > 128;
    if (align == 1)
        x -= w * 0.5f;
    else if (align == 2)
        x -= w;
    for (int pass = light ? 0 : 1; pass < 2; pass++) {
        DWORD col = pass ? with_alpha(c, g_fade) : with_alpha(0xC0000000u, (float)(c >> 24) / 255.0f * g_fade);
        float off = pass ? 0.0f : (font == FONT_SMALL ? 1.0f : 2.5f) * g_scale;
        px = X(x);
        for (const char *p = s; *p; p++) {
            unsigned ch = (unsigned char)*p;
            const Glyph *g;
            if (ch < FIRST_CHAR || ch > LAST_CHAR)
                continue;
            g = &g_glyph[font][ch - FIRST_CHAR];
            if (ch != ' ' && g->w > 0)
                quad_px(px + off - g->left * g_tscale, py + off, px + off + (g->w - g->left) * g_tscale,
                        py + off + g->h * g_tscale, g_italic * g->h * g_tscale, col, g->u0, g->v0, g->u1, g->v1);
            px += g->adv * g_tscale;
        }
    }
}

/* The logo, `h` canvas units tall, top left at (x, y); returns its width. */
static float logo(float x, float y, float h, DWORD c)
{
    float w = h * g_logo_aspect;
    if (!g_logo_px || g_lu1 <= g_lu0)
        return 0;
    quad_px(X(x), Y(y), X(x + w), Y(y + h), 0, with_alpha(c, g_fade), g_lu0, g_lv0, g_lu1, g_lv1);
    return w;
}

/* Controller buttons as icons, `h` canvas units tall at (x, y); return the width. Face buttons
 * as the controller in use has them (pads_look): the Xbox's colours with the letter, PlayStation's symbols, or
 * Nintendo's and the Steam Deck's plain letters; bumpers, triggers and the d-pad in dark grey; Menu
 * (Start) and View (Back) with their symbols; the sticks as dark rings with L or R. */
enum { BTN_A, BTN_B, BTN_X, BTN_Y, BTN_LB, BTN_RB, BTN_LT, BTN_RT, BTN_START, BTN_BACK, BTN_DPAD, BTN_LS, BTN_RS };

static float button_width(int b, float h)
{
    return b >= BTN_LB && b <= BTN_RT ? h * 2 : h;
}

static void shape(int k, float x, float y, float w, float h, DWORD c)
{
    const Shape *s = &g_shape[k];
    quad_px(X(x), Y(y), X(x + w), Y(y + h), 0, with_alpha(c, g_fade), s->u0, s->v0, s->u1, s->v1);
}

static float button_icon(int b, float x, float y, float h)
{
    static const DWORD face[4] = {0xFF5DBB3Fu, 0xFFE0453Cu, 0xFF3D8FE0u, 0xFFF2C12Eu};
    static const char *const letter[4] = {"A", "B", "X", "Y"};
    static const DWORD symbol[4] = {0xFF8FB4F0u, 0xFFF0716Cu, 0xFFE79CCBu, 0xFF52CDAEu}; /* cross, circle, square, triangle */
    const PadLook look = pads_look();
    const DWORD dark = 0xFF3A4446u;
    float w = button_width(b, h), fh = g_font_px[FONT_SMALL] / g_scale;
    if (b <= BTN_Y) {
        int f = look.face[b];
        if (f >= FACE_CROSS) {
            shape(SHAPE_CIRCLE, x, y, h, h, 0xFF242B2Cu);
            shape(SHAPE_PS_CROSS + f - FACE_CROSS, x, y, h, h, symbol[f - FACE_CROSS]);
        }
        else {
            int plain = look.kind == PADKIND_NINTENDO || look.kind == PADKIND_DECK;
            shape(SHAPE_CIRCLE, x, y, h, h, plain ? dark : face[f]);
            text(FONT_SMALL, x + h / 2, y + (h - fh) / 2, 1, f == FACE_Y && !plain ? 0xFF1A1A1Au : C_WHITE, letter[f]);
        }
    }
    else if (b <= BTN_RT) {
        shape(SHAPE_PILL, x, y, w, h, dark);
        text(FONT_SMALL, x + w / 2, y + (h - fh) / 2, 1, C_WHITE, padmap_shoulder(look.kind, b - BTN_LB));
    }
    else if ((b == BTN_START || b == BTN_BACK) && look.kind == PADKIND_NINTENDO) { /* + and - */
        shape(SHAPE_CIRCLE, x, y, h, h, dark);
        box(x + h * 0.27f, y + h * 0.45f, x + h * 0.73f, y + h * 0.55f, 0, C_WHITE);
        if (b == BTN_START)
            box(x + h * 0.45f, y + h * 0.27f, x + h * 0.55f, y + h * 0.73f, 0, C_WHITE);
    }
    else if (b == BTN_BACK && look.kind == PADKIND_PLAYSTATION) { /* Create (Share): three rays */
        shape(SHAPE_CIRCLE, x, y, h, h, dark);
        box(x + h * 0.46f, y + h * 0.26f, x + h * 0.54f, y + h * 0.62f, 0, C_WHITE);
        box(x + h * 0.25f, y + h * 0.40f, x + h * 0.33f, y + h * 0.70f, -h * 0.10f, C_WHITE);
        box(x + h * 0.67f, y + h * 0.40f, x + h * 0.75f, y + h * 0.70f, h * 0.10f, C_WHITE);
    }
    else if (b == BTN_START) { /* Menu (Options on PlayStation): three lines */
        shape(SHAPE_CIRCLE, x, y, h, h, dark);
        for (int i = 0; i < 3; i++)
            box(x + h * 0.3f, y + h * (0.32f + 0.16f * i), x + h * 0.7f, y + h * (0.32f + 0.16f * i) + h * 0.07f, 0,
                C_WHITE);
    }
    else if (b == BTN_BACK) { /* View: two overlapping squares */
        shape(SHAPE_CIRCLE, x, y, h, h, dark);
        box(x + h * 0.36f, y + h * 0.28f, x + h * 0.68f, y + h * 0.56f, 0, C_WHITE);
        box(x + h * 0.30f, y + h * 0.44f, x + h * 0.62f, y + h * 0.72f, 0, 0xFFBFC6C6u);
    }
    else if (b == BTN_LS || b == BTN_RS) { /* a stick: a ring round a darker cap */
        shape(SHAPE_CIRCLE, x, y, h, h, dark);
        shape(SHAPE_CIRCLE, x + h * 0.16f, y + h * 0.16f, h * 0.68f, h * 0.68f, 0xFF242B2Cu);
        text(FONT_SMALL, x + h / 2, y + (h - fh) / 2, 1, C_WHITE, b == BTN_LS ? "L" : "R");
    }
    else
        shape(SHAPE_CROSS, x, y, h, h, 0xFFD8DEDEu);
    return w;
}

/* Is a controller connected? */
static int pad_connected(void)
{
    static int forced = -1;
    XINPUT_GAMEPAD g;
    if (forced < 0) /* REJET_PAD_ICONS=1: as if a controller were connected (tests) */
        forced = env_present("REJET_PAD_ICONS");
    if (forced)
        return 1;
    for (unsigned p = 0; p < PAD_PORTS; p++)
        if (pads_read(p, &g))
            return 1;
    return 0;
}

/* The icon for a button that has one (PB_A to PB_RS), else -1. */
static int bind_icon(int button)
{
    return button >= PB_A && button <= PB_RT ? BTN_A + button - PB_A
           : button == PB_START              ? BTN_START
           : button == PB_LS                 ? BTN_LS
           : button == PB_RS                 ? BTN_RS
                                             : -1;
}

/* A key's name; for punctuation, what it types on this keyboard. */
static const char *key_text(int vk)
{
    static char s[16];
    const char *name = bind_key_name(vk);
    UINT c;
    if (!vk)
        return "Not set";
    if (name)
        return name;
    c = MapVirtualKeyA((UINT)vk, MAPVK_VK_TO_CHAR) & 0x7FFF;
    if (c > 32 && c < 127)
        snprintf(s, sizeof s, "%c", (char)c);
    else
        snprintf(s, sizeof s, "Key %d", vk);
    return s;
}

#define C_UNSET 0xFFB3261Eu /* red ink, for what has no button or key */

/* A binding's row, on the right: the button, then the key. */
static void draw_binding(int act, float right, float cy, DWORD c)
{
    const DWORD unset = c == C_INK ? C_UNSET : 0xFFFF7A72u; /* on a black row */
    const BindMap *m = &g_settings.binds;
    const int button = act < ACT_PAD_COUNT ? m->pad[act] : PB_NONE, icon = bind_icon(button);
    const float h = 34, ty = cy - g_font_px[FONT_SMALL] / g_scale / 2;
    char keys[48];
    if (act >= ACT_PAD_COUNT)
        snprintf(keys, sizeof keys, "%s  /  %s", act < ACT_LOOK_UP ? "Left stick" : "Right stick", key_text(m->key[act]));
    else if (act == ACT_SCREENSHOT || act == ACT_PHOTO)
        snprintf(keys, sizeof keys, "%s", act == ACT_PHOTO ? "/  F8" : "/  F12");
    else
        snprintf(keys, sizeof keys, "/  %s%s", act == ACT_MAP && !m->key[act] ? "Enter" : key_text(m->key[act]),
                 act == ACT_MAP && m->key[act] && m->key[act] != VK_RETURN  ? ", Enter"
                 : act == ACT_JUMP && m->key[act] == VK_SPACE && !memchr(m->key, 'Z', sizeof m->key) ? " or Z"
                                                                             : "");
    text(FONT_SMALL, right, ty, 2, !m->key[act] && act != ACT_MAP && act != ACT_SCREENSHOT && act != ACT_PHOTO ? unset : c, keys);
    right -= text_width(FONT_SMALL, keys) + 14;
    if (icon >= 0)
        button_icon(icon, right - button_width(icon, h), cy - h / 2, h);
    else if (act < ACT_PAD_COUNT)
        text(FONT_SMALL, right, ty, 2, button == PB_NONE && act < ACT_GAME_COUNT ? unset : c, bind_extra_name(button));
}

static int g_flush_scene; /* flush() draws into the game's own frame, begun and with its target set (menu_title_draw) */

/* One picture that isn't ReJet's (a caller's, from the disc), drawn in the batch after its first `at` corners. */
static struct { IDirect3DTexture9 *tex; int at; Vertex v[6]; } g_face;
/* The game's own textures shown on a page, over everything else drawn with them. */
static struct { IDirect3DBaseTexture9 *tex; Vertex v[6]; } g_shown[20];
static int g_nshown;

static void flush(void)
{
    IDirect3DSurface9 *bb = NULL, *old_rt = NULL;
    D3DVIEWPORT9 vp = {0, 0, g_bw, g_bh, 0.0f, 1.0f};
    if ((!g_nv && !g_nsv) || !g_atlas) { /* nothing this frame (sprites alone still draw) */
        g_nsv = g_nshown = 0;
        return;
    }
    if (!g_state && FAILED(IDirect3DDevice9Ex_CreateStateBlock(DEV, D3DSBT_ALL, &g_state)))
        return;
    IDirect3DStateBlock9_Capture(g_state);
    IDirect3DDevice9Ex_GetRenderTarget(DEV, 0, &old_rt);
    IDirect3DDevice9Ex_GetBackBuffer(DEV, 0, 0, D3DBACKBUFFER_TYPE_MONO, &bb);
    if (!g_flush_scene)
        IDirect3DDevice9Ex_SetRenderTarget(DEV, 0, bb);
    IDirect3DDevice9Ex_SetViewport(DEV, &vp);
    IDirect3DDevice9Ex_SetVertexShader(DEV, NULL);
    IDirect3DDevice9Ex_SetPixelShader(DEV, NULL);
    IDirect3DDevice9Ex_SetFVF(DEV, FVF);
    IDirect3DDevice9Ex_SetRenderState(DEV, D3DRS_ZENABLE, D3DZB_FALSE);
    IDirect3DDevice9Ex_SetRenderState(DEV, D3DRS_ZWRITEENABLE, FALSE);
    IDirect3DDevice9Ex_SetRenderState(DEV, D3DRS_STENCILENABLE, FALSE);
    IDirect3DDevice9Ex_SetRenderState(DEV, D3DRS_SCISSORTESTENABLE, FALSE);
    IDirect3DDevice9Ex_SetRenderState(DEV, D3DRS_ALPHATESTENABLE, FALSE);
    IDirect3DDevice9Ex_SetRenderState(DEV, D3DRS_ALPHABLENDENABLE, TRUE);
    IDirect3DDevice9Ex_SetRenderState(DEV, D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    IDirect3DDevice9Ex_SetRenderState(DEV, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    IDirect3DDevice9Ex_SetRenderState(DEV, D3DRS_BLENDOP, D3DBLENDOP_ADD);
    IDirect3DDevice9Ex_SetRenderState(DEV, D3DRS_CULLMODE, D3DCULL_NONE);
    IDirect3DDevice9Ex_SetRenderState(DEV, D3DRS_LIGHTING, FALSE);
    IDirect3DDevice9Ex_SetRenderState(DEV, D3DRS_FOGENABLE, FALSE);
    IDirect3DDevice9Ex_SetRenderState(DEV, D3DRS_FILLMODE, D3DFILL_SOLID);
    IDirect3DDevice9Ex_SetRenderState(DEV, D3DRS_COLORWRITEENABLE, 0xF);
    IDirect3DDevice9Ex_SetTexture(DEV, 0, (IDirect3DBaseTexture9 *)g_atlas);
    IDirect3DDevice9Ex_SetTexture(DEV, 1, NULL);
    IDirect3DDevice9Ex_SetTextureStageState(DEV, 0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    IDirect3DDevice9Ex_SetTextureStageState(DEV, 0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    IDirect3DDevice9Ex_SetTextureStageState(DEV, 0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    IDirect3DDevice9Ex_SetTextureStageState(DEV, 0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
    IDirect3DDevice9Ex_SetTextureStageState(DEV, 0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    IDirect3DDevice9Ex_SetTextureStageState(DEV, 0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
    IDirect3DDevice9Ex_SetTextureStageState(DEV, 0, D3DTSS_TEXCOORDINDEX, 0);
    IDirect3DDevice9Ex_SetTextureStageState(DEV, 0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    IDirect3DDevice9Ex_SetTextureStageState(DEV, 1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    IDirect3DDevice9Ex_SetTextureStageState(DEV, 1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    IDirect3DDevice9Ex_SetSamplerState(DEV, 0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
    IDirect3DDevice9Ex_SetSamplerState(DEV, 0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
    IDirect3DDevice9Ex_SetSamplerState(DEV, 0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    IDirect3DDevice9Ex_SetSamplerState(DEV, 0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
    IDirect3DDevice9Ex_SetSamplerState(DEV, 0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    IDirect3DDevice9Ex_SetSamplerState(DEV, 0, D3DSAMP_SRGBTEXTURE, FALSE);
    if (!g_flush_scene)
        IDirect3DDevice9Ex_BeginScene(DEV);
    if (g_face.tex && g_face.at <= g_nv) {
        if (g_face.at)
            IDirect3DDevice9Ex_DrawPrimitiveUP(DEV, D3DPT_TRIANGLELIST, (UINT)g_face.at / 3, g_v, sizeof(Vertex));
        IDirect3DDevice9Ex_SetRenderState(DEV, D3DRS_ALPHABLENDENABLE, FALSE);
        IDirect3DDevice9Ex_SetTexture(DEV, 0, (IDirect3DBaseTexture9 *)g_face.tex);
        IDirect3DDevice9Ex_DrawPrimitiveUP(DEV, D3DPT_TRIANGLELIST, 2, g_face.v, sizeof(Vertex));
        IDirect3DDevice9Ex_SetRenderState(DEV, D3DRS_ALPHABLENDENABLE, TRUE);
        IDirect3DDevice9Ex_SetTexture(DEV, 0, (IDirect3DBaseTexture9 *)g_atlas);
        if (g_nv > g_face.at)
            IDirect3DDevice9Ex_DrawPrimitiveUP(DEV, D3DPT_TRIANGLELIST, (UINT)(g_nv - g_face.at) / 3, g_v + g_face.at, sizeof(Vertex));
    }
    else if (g_nv)
        IDirect3DDevice9Ex_DrawPrimitiveUP(DEV, D3DPT_TRIANGLELIST, (UINT)g_nv / 3, g_v, sizeof(Vertex));
    g_face.tex = NULL;
    if (g_nsv && g_spr_tex) { /* the HUD sprites, over the batch */
        IDirect3DDevice9Ex_SetTexture(DEV, 0, (IDirect3DBaseTexture9 *)g_spr_tex);
        IDirect3DDevice9Ex_DrawPrimitiveUP(DEV, D3DPT_TRIANGLELIST, (UINT)g_nsv / 3, g_sv, sizeof(Vertex));
    }
    g_nsv = 0;
    for (int i = 0; i < g_nshown; i++) {
        IDirect3DDevice9Ex_SetTexture(DEV, 0, g_shown[i].tex);
        IDirect3DDevice9Ex_DrawPrimitiveUP(DEV, D3DPT_TRIANGLELIST, 2, g_shown[i].v, sizeof(Vertex));
    }
    g_nshown = 0;
    if (!g_flush_scene)
        IDirect3DDevice9Ex_EndScene(DEV);
    g_nv = 0;
    IDirect3DStateBlock9_Apply(g_state);
    st_forget();
    if (!g_flush_scene)
        IDirect3DDevice9Ex_SetRenderTarget(DEV, 0, old_rt);
    if (old_rt)
        IDirect3DSurface9_Release(old_rt);
    if (bb)
        IDirect3DSurface9_Release(bb);
}

/* Make sure the atlas matches the back buffer. */
static int ready(void)
{
    IDirect3DSurface9 *bb = NULL;
    D3DSURFACE_DESC d;
    if (!DEV)
        return 0;
    if (FAILED(IDirect3DDevice9Ex_GetBackBuffer(DEV, 0, 0, D3DBACKBUFFER_TYPE_MONO, &bb)))
        return 0;
    IDirect3DSurface9_GetDesc(bb, &d);
    IDirect3DSurface9_Release(bb);
    choose_canvas(d.Width, d.Height);
    return g_atlas != NULL;
}

/* ------------------------------------------------------------------ messages and counter */

#define MAX_TOASTS 4
static CRITICAL_SECTION g_toast_lock;
static struct { char text[128]; ULONGLONG at, ms; } g_toasts[MAX_TOASTS];
static int g_ntoasts;

static void toast_add(ULONGLONG ms, const char *fmt, va_list ap)
{
    if (!g_host.dev)
        return;
    EnterCriticalSection(&g_toast_lock);
    if (g_ntoasts == MAX_TOASTS) {
        memmove(g_toasts, g_toasts + 1, sizeof g_toasts[0] * (MAX_TOASTS - 1));
        g_ntoasts--;
    }
    vsnprintf(g_toasts[g_ntoasts].text, sizeof g_toasts[0].text, fmt, ap);
    g_toasts[g_ntoasts].at = GetTickCount64();
    g_toasts[g_ntoasts].ms = ms;
    g_ntoasts++;
    LeaveCriticalSection(&g_toast_lock);
}

void menu_toast(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    toast_add(3000, fmt, ap);
    va_end(ap);
}

/* A toast shown for `ms` milliseconds (the start-up hint: long enough to read). */
void menu_toast_for(ULONGLONG ms, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    toast_add(ms, fmt, ap);
    va_end(ap);
}

/* Toast text with controller buttons: "[A]", "[Start]", "[Back]", "[LB]" etc. are drawn as
 * button icons `h` tall, the rest in colour c. Returns the width; draws only when `draw` is set. */
static float rich_text(float x, float y, float h, const char *s, int draw, DWORD c)
{
    static const char *const names[] = {"A", "B", "X", "Y", "LB", "RB", "LT", "RT", "Start", "Back", "D-pad"};
    float x0 = x;
    char seg[128];
    while (*s) {
        const char *open = strchr(s, '['), *close = open ? strchr(open, ']') : NULL;
        int b = -1;
        size_t n;
        if (open && close)
            for (int i = 0; i < (int)(sizeof names / sizeof names[0]); i++)
                if (strlen(names[i]) == (size_t)(close - open - 1) && !strncmp(open + 1, names[i], close - open - 1))
                    b = i;
        n = b >= 0 ? (size_t)(open - s) : open && close ? (size_t)(close + 1 - s) : strlen(s);
        if (n >= sizeof seg)
            n = sizeof seg - 1;
        memcpy(seg, s, n);
        seg[n] = 0;
        if (draw)
            text(FONT_SMALL, x, y, 0, c, seg);
        x += text_width(FONT_SMALL, seg);
        s += n;
        if (b >= 0) {
            float fh = g_font_px[FONT_SMALL] / g_scale;
            x += draw ? button_icon(b, x, y + (fh - h) / 2, h) : button_width(b, h);
            s = close + 1;
        }
    }
    return x - x0;
}

static void draw_toasts(void)
{
    ULONGLONG now = GetTickCount64();
    float y = g_settings.show_fps ? 70.0f : 24.0f;
    EnterCriticalSection(&g_toast_lock);
    while (g_ntoasts && now - g_toasts[0].at > g_toasts[0].ms) {
        memmove(g_toasts, g_toasts + 1, sizeof g_toasts[0] * (MAX_TOASTS - 1));
        g_ntoasts--;
    }
    for (int i = 0; i < g_ntoasts; i++) {
        float age = (float)(now - g_toasts[i].at), end = (float)g_toasts[i].ms;
        float a = age < 150 ? age / 150 : age > end - 500 ? (end - age) / 500 : 1;
        float w = rich_text(0, 0, 30, g_toasts[i].text, 0, C_INK);
        float dx = -(w + 120) * (1 - ease_out(age / 260)); /* slides in from the left */
        float saved = g_fade;
        g_fade = a;
        /* a Garage tag: yellow, outlined in black, with a drop shadow and an orange diagonal edge */
        box(24 + dx + 6, y + 6, 24 + dx + w + 50, y + 46, 8, 0x80000000u);
        box(24 + dx, y, 24 + dx + w + 44, y + 40, 8, C_INK);
        box(27 + dx, y + 3, 21 + dx + w + 44, y + 37, 8, C_FIELD);
        box(24 + dx, y, 38 + dx, y + 40, 8, C_ORANGE); /* the darker orange diagonal: black would vanish on dark scenes */
        rich_text(46 + dx, y + (40 - g_font_px[FONT_SMALL] / g_scale) / 2, 30, g_toasts[i].text, 1, C_INK); /* centred */
        g_fade = saved;
        y += 48 * (age < 200 ? ease_out(age / 200) : 1);
    }
    LeaveCriticalSection(&g_toast_lock);
}

static void draw_fps(void)
{
    static LARGE_INTEGER last, freq;
    static float fps, whole; /* with the pictures between frames; the game's own */
    static unsigned long extra;
    static int frames;
    static ULONGLONG since;
    char s[32];
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    if (!freq.QuadPart) {
        QueryPerformanceFrequency(&freq);
        since = GetTickCount64();
    }
    frames++;
    if (GetTickCount64() - since >= 500) { /* average over half a second */
        whole = (float)frames * (float)freq.QuadPart / (float)(now.QuadPart - last.QuadPart);
        fps = whole * (1 + (float)(d3d_hfr_extra() - extra) / (float)frames);
        extra = d3d_hfr_extra();
        frames = 0;
        since = GetTickCount64();
        last = now;
    }
    else if (!last.QuadPart)
        last = now;
    if (!g_settings.show_fps)
        return;
    snprintf(s, sizeof s, "%.0f FPS", fps);
    box(24, 18, 24 + text_width(FONT_SMALL, s) + 32, 56, 8, C_INK); /* black tag; cyan at full speed */
    text(FONT_SMALL, 40, 37 - g_font_px[FONT_SMALL] / g_scale / 2, 0, whole >= 58.5f ? C_CYAN : C_ORANGE, s); /* centred in 18..56 */
}

/* ------------------------------------------------------------------ input */

enum { IN_NONE, IN_UP, IN_DOWN, IN_LEFT, IN_RIGHT, IN_OK, IN_BACK, IN_CLOSE, IN_CHAR, IN_ERASE, IN_TAB_PREV, IN_TAB_NEXT };
static void debug_input(int code); /* the debug menu's unlock (below) */

#define MAX_EVENTS 64
static CRITICAL_SECTION g_event_lock;
static struct { int type; char ch; } g_events[MAX_EVENTS];
static int g_nevents;
static volatile LONG g_open_request; /* F1 */
static volatile LONG g_open;         /* the menu is showing */
static volatile LONG g_swallow;      /* after closing: hide controllers until released */
static int g_text_focus;             /* the bug-report note has the keyboard */

static void push_event(int type, char ch)
{
    EnterCriticalSection(&g_event_lock);
    if (g_nevents < MAX_EVENTS) {
        g_events[g_nevents].type = type;
        g_events[g_nevents].ch = ch;
        g_nevents++;
    }
    LeaveCriticalSection(&g_event_lock);
}

/* Controls > Change buttons and keys: a row is waiting for the button or key to use (bind_poll). */
static volatile LONG g_bind_act = -1; /* the action, -1 = not waiting */
static volatile LONG g_bind_key;      /* a key pressed meanwhile */
static WPARAM g_bind_held;            /* that key until it's let go: its repeats aren't the menu's (the window's thread only) */

int menu_window_message(UINT msg, WPARAM wp)
{
    if (g_bind_act >= 0 && msg == WM_KEYDOWN && wp != VK_F1) {
        InterlockedExchange(&g_bind_key, (LONG)wp);
        g_bind_held = wp;
        return 1;
    }
    if (g_bind_held && wp == g_bind_held && msg != WM_CHAR) {
        if (msg == WM_KEYUP || msg == WM_SYSKEYUP)
            g_bind_held = 0;
        else
            return 1;
    }
    if ((msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) && wp == VK_F1) {
        if (g_open)
            push_event(IN_CLOSE, 0);
        else
            InterlockedExchange(&g_open_request, 1);
        return 1;
    }
    if (!g_open)
        return 0;
    if (msg == WM_KEYDOWN) {
        switch (wp) {
        case VK_UP: push_event(IN_UP, 0); return 1;
        case VK_DOWN: push_event(IN_DOWN, 0); return 1;
        case VK_LEFT: push_event(IN_LEFT, 0); return 1;
        case VK_RIGHT: push_event(IN_RIGHT, 0); return 1;
        case VK_RETURN: push_event(IN_OK, 0); return 1;
        case VK_PRIOR: push_event(IN_TAB_PREV, 0); return 1; /* the Achievements page's groups */
        case VK_NEXT: push_event(IN_TAB_NEXT, 0); return 1;
        case VK_ESCAPE: push_event(IN_BACK, 0); return 1;
        case VK_BACK: push_event(g_text_focus ? IN_ERASE : IN_BACK, 0); return 1;
        case VK_SPACE:
            if (!g_text_focus)
                push_event(IN_OK, 0);
            return 1;
        default: return 1;
        }
    }
    if (msg == WM_CHAR) {
        if (g_text_focus && wp >= 32 && wp < 127)
            push_event(IN_CHAR, (char)wp);
        else if (!g_text_focus && wp < 128)
            debug_input((int)wp);
        return 1;
    }
    return msg == WM_KEYUP || msg == WM_SYSKEYDOWN;
}

int menu_is_open(void)
{
    return g_open != 0;
}

/* Controllers, read directly from the host: Back opens the menu from any controller (input/padkit.h);
 * inside, the d-pad or left stick moves (with repeat), A selects, B goes back, Start or Back closes. */
static WORD g_pad_prev[4];
static int g_pad_dir_prev[4];
static ULONGLONG g_repeat_at[4];

static WORD pad_buttons(DWORD port, int *dir)
{
    XINPUT_GAMEPAD s;
    WORD b;
    *dir = IN_NONE;
    if (!pads_read(port, &s))
        return 0;
    b = s.wButtons;
    if ((b & XINPUT_GAMEPAD_DPAD_UP) || s.sThumbLY > 16000)
        *dir = IN_UP;
    else if ((b & XINPUT_GAMEPAD_DPAD_DOWN) || s.sThumbLY < -16000)
        *dir = IN_DOWN;
    else if ((b & XINPUT_GAMEPAD_DPAD_LEFT) || s.sThumbLX < -16000)
        *dir = IN_LEFT;
    else if ((b & XINPUT_GAMEPAD_DPAD_RIGHT) || s.sThumbLX > 16000)
        *dir = IN_RIGHT;
    return b;
}

static int any_input_held(void)
{
    static const int keys[] = {VK_RETURN, VK_ESCAPE, VK_SPACE, VK_BACK, VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, 'Z', 'X', VK_F1};
    for (DWORD p = 0; p < 4; p++) {
        int dir;
        if (pad_buttons(p, &dir) & ~0x0Fu || dir != IN_NONE)
            return 1;
    }
    for (unsigned i = 0; i < sizeof keys / sizeof keys[0]; i++)
        if (GetAsyncKeyState(keys[i]) & 0x8000)
            return 1;
    return 0;
}

static int bind_poll(void);
static void poll_pads(void)
{
    ULONGLONG now = GetTickCount64();
    if (bind_poll())
        return;
    for (DWORD p = 0; p < 4; p++) {
        int dir;
        WORD b = pad_buttons(p, &dir), pressed = (WORD)(b & ~g_pad_prev[p]);
        if (pressed & XINPUT_GAMEPAD_A)
            push_event(IN_OK, 0);
        if (pressed & XINPUT_GAMEPAD_B)
            push_event(IN_BACK, 0);
        if (pressed & (XINPUT_GAMEPAD_START | XINPUT_GAMEPAD_BACK))
            push_event(IN_CLOSE, 0);
        if (pressed & XINPUT_GAMEPAD_LEFT_SHOULDER) /* the Achievements page's groups */
            push_event(IN_TAB_PREV, 0);
        if (pressed & XINPUT_GAMEPAD_RIGHT_SHOULDER)
            push_event(IN_TAB_NEXT, 0);
        if (pressed & (XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_RIGHT_SHOULDER | XINPUT_GAMEPAD_Y |
                       XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_B | XINPUT_GAMEPAD_X))
            debug_input(pressed & XINPUT_GAMEPAD_LEFT_SHOULDER    ? DK_LB
                        : pressed & XINPUT_GAMEPAD_RIGHT_SHOULDER ? DK_RB
                        : pressed & XINPUT_GAMEPAD_Y              ? DK_Y
                                                                  : DK_OTHER);
        if (dir != IN_NONE && (dir != g_pad_dir_prev[p] || now >= g_repeat_at[p])) {
            push_event(dir, 0);
            g_repeat_at[p] = now + (dir != g_pad_dir_prev[p] ? 400 : 110);
        }
        g_pad_dir_prev[p] = dir;
        g_pad_prev[p] = b;
    }
}

/* Back on any controller (checked every frame while the game runs). */
static int pad_open_combo(void)
{
    int open = 0;
    for (DWORD p = 0; p < 4; p++) {
        int dir;
        WORD b = pad_buttons(p, &dir);
        if (padkit_menu_pressed(g_pad_prev[p], b))
            open = 1;
        g_pad_prev[p] = b;
        g_pad_dir_prev[p] = dir;
    }
    return open;
}

int menu_filter_pad(unsigned port, unsigned short *buttons)
{
    (void)port;
    if (g_open || g_swallow || photo_wanted()) /* photo mode's buttons are its own */
        return 1;
    *buttons = padkit_game_buttons(*buttons); /* Back is ReJet's menu button; the game never reads it */
    return 0;
}

/* ------------------------------------------------------------------ pages */

enum { PAGE_MAIN, PAGE_DISPLAY, PAGE_AUDIO, PAGE_GAME, PAGE_CONTROLS, PAGE_REPORT, PAGE_QUIT, PAGE_DEBUG, PAGE_GRAPHICS, PAGE_DEBUG_TOOLS, PAGE_ACH, PAGE_GRAFFITI, PAGE_BINDS, PAGE_COUNT };
enum { IT_ACTION, IT_CHOICE, IT_TOGGLE, IT_SLIDER, IT_TEXT, IT_INFO, IT_BIND };

typedef struct Item {
    int type;
    const char *label;
    int *value;            /* choice index / toggle / slider value */
    const char *const *choices;
    int nchoices;
    int restart;           /* applies on the next start */
    int target;            /* action: page to open, -1 close the menu, -2 back */
    void (*changed)(void); /* after a change */
    const char *help;
    signed char pad[2]; /* info rows: controller buttons shown as icons (BTN_* + 1; 0 = none) */
    const char *info;   /* info rows: the value on the right, when `help` is the help line's (Achievements) */
} Item;

static int g_page, g_sel[PAGE_COUNT], g_first[PAGE_COUNT]; /* g_first: a long page's first row shown */
static int g_win_i;

/* Rows that don't apply right now: greyed, skipped by the selection. */
static int gr_row_disabled(const Item *it);
static int item_disabled(const Item *it)
{
    return (it->value == &g_win_i && g_settings.fullscreen) || /* the window size, in full screen */
           gr_row_disabled(it);
}
static int g_stack[8], g_depth;

/* Animation state (times from now_ms). */
static double g_t_open, g_t_close, g_t_page, g_t_head, g_t_sel, g_t_value; /* t_page: also a page's new tab */
static int g_page_dir = 1, g_value_dir, g_closing;
static float g_sel_pos; /* the selection bar's row, gliding towards the selected one */

/* Choice lists and the indices the menu edits (synced with g_settings). */
/* Resolution and window size are chosen by height; the width follows the aspect setting. */
/* The settings' heights (settings.c), and in the resolution list the display's own height too
 * when it isn't one of them (1366 x 768, 1600 x 900): marked "native", as the first start uses. */
#define SIZE_COUNT SETTINGS_SIZE_COUNT
#define WIN_H SETTINGS_WINDOW_H
static int RES_H[SIZE_COUNT + 1], g_res_n, g_native_h = -1;
static char g_res_text[SIZE_COUNT + 1][32], g_win_text[SIZE_COUNT][16];
static const char *RES_NAMES[SIZE_COUNT + 1], *WIN_NAMES[SIZE_COUNT];
static char g_recommended_label[48]; /* "Use recommended settings (Steam Deck)" */
static void display_items_update(void);
static void graphics_items_update(void);
static const char *const DRAW_NAMES[] = {"Original", "Nearby", "Far"};
static const char *const ASPECT_NAMES[] = {"4:3 (original)", "16:10", "16:9", "21:9"};
static const int ANISO[] = {1, 2, 4, 8, 16};
static const char *const ANISO_NAMES[] = {"Original", "2x", "4x", "8x", "16x"};
static const int AA[] = {1, 2, 4, 8};
static const char *const AA_NAMES[] = {"Off (original)", "2x MSAA", "4x MSAA", "8x MSAA"};
static const char *const TITLE_NAMES[] = {"Classic", "ReJet"};
static const char *const HUD_NAMES[] = {"Classic", "Refined", "ReJet"}; /* rejet.ini Hud=0/1/2 */
static const int HUD_SIZE[] = {50, 60, 70, 80, 90, 100, 110, 120, 130, 140, 150}; /* [Game] HudSize, percent */
static const int RUMBLE[] = {0, 25, 50, 75, 100}; /* [Game] Rumble, percent */
static const char *const RUMBLE_NAMES[] = {"Off", "25%", "50%", "75%", "100% (original)"};
static const char *const PAD_ICON_NAMES[] = {"Automatic", "Xbox", "PlayStation", "Nintendo", "Steam Deck"}; /* PadKind + 1 */
static const char *const CAMERA_SPEED_NAMES[] = {"Slow", "Normal", "Fast"};
static const char *const HUD_SIZE_NAMES[] = {"50%", "60%", "70%", "80%", "90%", "100%", "110%", "120%", "130%", "140%", "150%"};
static const char *const LANG_NAMES[] = {"Japanese", "English", "French", "German", "Spanish", "Italian"};
static const char *const REPORT_KINDS[] = {"Graphics", "Audio", "Controls", "Gameplay", "Crash or freeze",
                                           "Slow or stutter", "Other"};
static const char *const ONOFF[] = {"Off", "On"};

static int g_res_i, g_aniso_i, g_aa_i, g_kind_i, g_hud_size_i, g_rumble_i;
static char g_folder_text[96]; /* where the game files are, for the Game page */

static void size_names(void)
{
    float ar = settings_aspect_ratio(g_settings.aspect);
    if (g_native_h < 0) {
        Machine m;
        platform_machine(&m);
        g_native_h = m.screen_h;
        snprintf(g_recommended_label, sizeof g_recommended_label, "Use recommended settings (%s)",
                 m.steam_deck ? "Steam Deck" : "this PC");
    }
    g_res_n = 0;
    for (int i = 0; i < SIZE_COUNT; i++) {
        if (g_native_h > (i ? SETTINGS_RENDER_H[i - 1] : 0) && g_native_h < SETTINGS_RENDER_H[i])
            RES_H[g_res_n++] = g_native_h;
        RES_H[g_res_n++] = SETTINGS_RENDER_H[i];
    }
    if (g_native_h > SETTINGS_RENDER_H[SIZE_COUNT - 1])
        RES_H[g_res_n++] = g_native_h;
    for (int i = 0; i < g_res_n; i++) {
        snprintf(g_res_text[i], sizeof g_res_text[i], "%d x %d%s", ((int)(RES_H[i] * ar + 0.5f) + 1) & ~1, RES_H[i],
                 RES_H[i] == g_native_h ? " (native)" : "");
        RES_NAMES[i] = g_res_text[i];
    }
    for (int i = 0; i < SIZE_COUNT; i++) {
        snprintf(g_win_text[i], sizeof g_win_text[i], "%d x %d", (int)(WIN_H[i] * ar + 0.5f), WIN_H[i]);
        WIN_NAMES[i] = g_win_text[i];
    }
    display_items_update();
    graphics_items_update();
}
static char g_note[160];

static int index_of(const int *list, int n, int v)
{
    int best = 0;
    for (int i = 0; i < n; i++)
        if (list[i] <= v)
            best = i;
    return best;
}

static void setup_again(void)
{
    settings_set_game_folder(L"");
    log_printf("menu: game files will be asked for at the next start\n");
    menu_toast("ReJet will ask for your game files next time it starts");
}

static void sync_from_settings(void)
{
    {
        WCHAR folder[MAX_PATH];
        char narrow[MAX_PATH * 2];
        size_t len;
        settings_game_folder(folder, MAX_PATH);
        WideCharToMultiByte(CP_UTF8, 0, folder[0] ? folder : L"(given on the command line)", -1, narrow,
                            sizeof narrow, NULL, NULL);
        len = strlen(narrow);
        snprintf(g_folder_text, sizeof g_folder_text, "%s%s", len > 60 ? "..." : "", narrow + (len > 60 ? len - 60 : 0));
    }
    size_names();
    g_res_i = index_of(RES_H, g_res_n, g_settings.height);
    g_win_i = index_of(WIN_H, (int)(sizeof WIN_H / sizeof WIN_H[0]), g_settings.window_height);
    g_aniso_i = index_of(ANISO, (int)(sizeof ANISO / sizeof ANISO[0]), g_settings.anisotropy);
    g_aa_i = index_of(AA, (int)(sizeof AA / sizeof AA[0]), g_settings.antialiasing);
    g_hud_size_i = index_of(HUD_SIZE, (int)(sizeof HUD_SIZE / sizeof HUD_SIZE[0]), g_settings.hud_size);
    g_rumble_i = index_of(RUMBLE, (int)(sizeof RUMBLE / sizeof RUMBLE[0]), g_settings.rumble);
}

/* Resolution or VSync: reset the device now. The menu's state block belongs to the old device
 * state; the atlas is rebuilt for the new size on the next draw. */
static void changed_display(void)
{
    g_settings.height = RES_H[g_res_i]; /* the width follows the aspect (d3d.c) */
    size_names();
    settings_save();
    if (g_state) {
        IDirect3DStateBlock9_Release(g_state);
        g_state = NULL;
    }
    if (g_host.change_display)
        g_host.change_display();
    sync_from_settings(); /* a failed reset keeps the old resolution */
    if (g_host.apply_window)
        g_host.apply_window();
}
static void changed_aa(void)
{
    g_settings.antialiasing = AA[g_aa_i];
    changed_display(); /* a new multisampled scene target, through the same device reset */
}
static void use_recommended(void)
{
    Machine m;
    platform_machine(&m);
    settings_recommended(&g_settings, &m);
    sync_from_settings();
    changed_display(); /* saves, resets the device and resizes the window */
    log_printf("menu: recommended settings%s\n", m.steam_deck ? " (Steam Deck)" : "");
    menu_toast(m.steam_deck ? "Steam Deck settings applied" : "Recommended settings applied");
}
static void use_original(void)
{
    settings_original(&g_settings);
    sync_from_settings();
    changed_display();
    log_printf("menu: original settings\n");
    menu_toast("Original Xbox look applied");
}
static void changed_window(void)
{
    g_settings.window_height = WIN_H[g_win_i];
    settings_save();
    if (g_host.apply_window)
        g_host.apply_window();
}
static void changed_aniso(void)
{
    g_settings.anisotropy = ANISO[g_aniso_i];
    settings_save();
}
static void changed_save(void) { settings_save(); }
static void changed_rumble(void)
{
    g_settings.rumble = RUMBLE[g_rumble_i];
    settings_save();
}
static void changed_hud_size(void)
{
    g_settings.hud_size = HUD_SIZE[g_hud_size_i];
    settings_save();
}

static void report_save(void);
static void quit_now(void);

#define ACTION(label, page, fn, help) {IT_ACTION, label, NULL, NULL, 0, 0, page, fn, help}
#define CHOICE(label, var, list, restart, fn, help) \
    {IT_CHOICE, label, &var, list, (int)(sizeof list / sizeof list[0]), restart, -1, fn, help}
#define TOGGLE(label, var, restart, fn, help) {IT_TOGGLE, label, &var, ONOFF, 2, restart, -1, fn, help}
#define INFO(label, value) {IT_INFO, label, NULL, NULL, 0, 0, -1, NULL, value, {0, 0}}
#define BIND(label, act, help) {IT_BIND, label, NULL, NULL, 0, 0, act, NULL, help}
#define PAD(label, b1, b2, keys) {IT_INFO, label, NULL, NULL, 0, 0, -1, NULL, keys, {(b1) + 1, (b2) + 1}}

/* Named by page: a page left out shows no title rather than crashing (Graphics did, 2026-12-14). */
static const char *const PAGE_TITLE[PAGE_COUNT] = {
    [PAGE_MAIN] = "PAUSED",        [PAGE_DISPLAY] = "DISPLAY", [PAGE_GRAPHICS] = "GRAPHICS", [PAGE_AUDIO] = "AUDIO",
    [PAGE_GAME] = "GAME",          [PAGE_CONTROLS] = "CONTROLS", [PAGE_REPORT] = "REPORT A BUG", [PAGE_QUIT] = "QUIT",
    [PAGE_DEBUG] = "DEBUG",        [PAGE_DEBUG_TOOLS] = "PLAYER AND LOGS", [PAGE_ACH] = "ACHIEVEMENTS",
    [PAGE_GRAFFITI] = "CUSTOM GRAFFITI", [PAGE_BINDS] = "BUTTONS AND KEYS",
};
static const char *page_title(int page)
{
    return page >= 0 && page < PAGE_COUNT && PAGE_TITLE[page] ? PAGE_TITLE[page] : "";
}

static Item g_main[] = {
    ACTION("Resume", -1, NULL, "Back to the game."),
    ACTION("Display", PAGE_DISPLAY, NULL, "Resolution, screen shape, window and full screen."),
    ACTION("Graphics", PAGE_GRAPHICS, NULL, "Smooth edges, sharp textures and how far you can see."),
    ACTION("Audio", PAGE_AUDIO, NULL, "Volume, your own music and the now playing pop-up."),
    ACTION("Game", PAGE_GAME, NULL, "HUD, language and game files."),
    ACTION("Controls", PAGE_CONTROLS, NULL, "Controller and keyboard layout."),
    ACTION("Achievements", PAGE_ACH, NULL, "ReJet's achievements: what you've earned, and how to earn the rest."),
    /* last but Quit: rarely needed, so not in the second place after Resume (the user, 2026-12-14) */
    ACTION("Report a bug", PAGE_REPORT, NULL, "Save a capture of this moment with a note, for the developers."),
    ACTION("Quit ReJet", PAGE_QUIT, NULL, "Close the game, or restart it to get back to the title. Save in the game first."),
};
/* The same with Debug before Quit, once the debug menu is unlocked (this session only). */
static Item g_main_debug[sizeof g_main / sizeof g_main[0] + 1];

/* ------------------------------------------------------------------ debug menu */
/* Unlocked by LB RB LB RB Y (or typing "rejet") with the ReJet menu open; nothing about it is saved, so every start
 * is locked again. Its tools are for testing: an area jump, the area's details on screen. Once a tool that changes the
 * game is used (the jump), saving is blocked until ReJet closes (io_block_saves; kept in memory only, so the next
 * start saves as usual), and a DEBUG tag shows. */
#define DBG_MAX 400
static int g_debug_unlocked, g_debug_used, g_dbg_i, g_dbg_info, g_dbg_nodamage, g_dbg_hudlog, g_dbg_stagelog, g_dbg_textlog;
static int g_dbg_hudtest;             /* the HUD test showing (HUDTEST_*), 0 off */
static double g_dbg_hudtest_ms;       /* when it was picked: its animations loop from there */
static const char *g_hudtest_names[HUDTEST_COUNT];
static DebugUnlock g_unlock;
static char g_dbg_name_buf[DBG_MAX][32];
static const char *g_dbg_names[DBG_MAX];
static unsigned long g_dbg_packed[DBG_MAX];
static int g_dbg_count;
/* The areas (debugkit_areas): one choice per group of missions sharing an area's data. */
#define DBG_AREAS 48
static int g_dbg_area_i, g_dbg_area_count;
static DebugArea g_dbg_area[DBG_AREAS];
static char g_dbg_area_buf[DBG_AREAS][48];
static const char *g_dbg_area_names[DBG_AREAS];

static int cmp_int(const void *a, const void *b)
{
    return *(const int *)a - *(const int *)b;
}

/* The mission list: every mission file on the disc, by number; one the game has loaded this session takes the packed
 * number the game used (its hidden flag), the others the usual one (debugkit_mission_packed). */
static void debug_missions(void)
{
    static int files[DBG_MAX];
    unsigned long seen[64];
    int nseen = flow_missions(seen, 64), nfiles = 0, keep = g_dbg_count ? debugkit_mission_file(g_dbg_packed[g_dbg_i]) : -1;
    WCHAR pattern[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    FlowStatus st;
    swprintf(pattern, MAX_PATH, L"%ls\\Media\\Mission\\mssn*.bin", io_disc_dir());
    h = FindFirstFileW(pattern, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            const WCHAR *d = fd.cFileName + 4;
            if (nfiles < DBG_MAX && iswdigit(d[0]) && iswdigit(d[1]) && iswdigit(d[2]) && iswdigit(d[3]) && d[4] == L'.')
                files[nfiles++] = (d[0] - L'0') * 1000 + (d[1] - L'0') * 100 + (d[2] - L'0') * 10 + (d[3] - L'0');
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    qsort(files, (size_t)nfiles, sizeof *files, cmp_int);
    flow_status(&st);
    if (keep < 0 && st.known)
        keep = debugkit_mission_file(st.mission);
    g_dbg_count = 0;
    g_dbg_i = 0;
    for (int i = 0; i < nfiles; i++) {
        unsigned long packed = debugkit_mission_packed(files[i]);
        int was_seen = 0;
        for (int k = 0; k < nseen; k++)
            if (debugkit_mission_file(seen[k]) == files[i]) {
                packed = seen[k];
                was_seen = 1;
            }
        snprintf(g_dbg_name_buf[g_dbg_count], sizeof g_dbg_name_buf[0], "%04d%s", files[i], was_seen ? "  (seen)" : "");
        g_dbg_names[g_dbg_count] = g_dbg_name_buf[g_dbg_count];
        g_dbg_packed[g_dbg_count] = packed;
        if (files[i] == keep)
            g_dbg_i = g_dbg_count;
        g_dbg_count++;
    }
    if (!g_dbg_count) { /* no files found: say so rather than show an empty choice */
        g_dbg_names[0] = "(no mission files)";
        g_dbg_count = 0;
    }
    { /* the areas, from the .dat files' sizes */
        static int dat_files[DBG_MAX];
        static unsigned long dat_sizes[DBG_MAX];
        int nd = 0, keep_first = g_dbg_area_count ? g_dbg_area[g_dbg_area_i].first : -1;
        swprintf(pattern, MAX_PATH, L"%ls\\Media\\Mission\\mssn*.dat", io_disc_dir());
        h = FindFirstFileW(pattern, &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                const WCHAR *d = fd.cFileName + 4;
                if (nd < DBG_MAX && iswdigit(d[0]) && iswdigit(d[1]) && iswdigit(d[2]) && iswdigit(d[3]) && d[4] == L'.') {
                    dat_files[nd] = (d[0] - L'0') * 1000 + (d[1] - L'0') * 100 + (d[2] - L'0') * 10 + (d[3] - L'0');
                    dat_sizes[nd++] = fd.nFileSizeLow;
                }
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
        g_dbg_area_count = debugkit_areas(dat_files, dat_sizes, nd, g_dbg_area, DBG_AREAS);
        g_dbg_area_i = 0;
        for (int i = 0; i < g_dbg_area_count; i++) {
            int stage = debugkit_known_stage(g_dbg_area[i].first);
            const char *name = stage >= 0 ? hudkit_area_name(stage) : NULL;
            if (name)
                snprintf(g_dbg_area_buf[i], sizeof g_dbg_area_buf[0], "%s", name);
            else
                snprintf(g_dbg_area_buf[i], sizeof g_dbg_area_buf[0], "Unnamed (%04d, %d missions)", g_dbg_area[i].first,
                         g_dbg_area[i].count);
            g_dbg_area_names[i] = g_dbg_area_buf[i];
            if (g_dbg_area[i].first == keep_first)
                g_dbg_area_i = i;
        }
        if (!g_dbg_area_count)
            g_dbg_area_names[0] = "(no areas found)";
    }
}

/* The packed number to jump to for mission file `file`: the game's own if it loaded it this session. */
static unsigned long debug_packed_for(int file)
{
    for (int i = 0; i < g_dbg_count; i++)
        if (debugkit_mission_file(g_dbg_packed[i]) == file)
            return g_dbg_packed[i];
    return debugkit_mission_packed(file);
}

static void debug_area_jump(void)
{
    if (!g_dbg_area_count)
        return;
    g_debug_used = 1;
    io_block_saves();
    flow_request_jump(debug_packed_for(g_dbg_area[g_dbg_area_i].first));
}

static void debug_jump(void)
{
    if (!g_dbg_count)
        return;
    g_debug_used = 1;
    io_block_saves();
    flow_request_jump(g_dbg_packed[g_dbg_i]);
}

/* The player tools (hud.c carries them out on the game's thread): they change the game, so saving is blocked. */
static void debug_tool_used(void)
{
    g_debug_used = 1;
    io_block_saves();
}
static void debug_full_health(void)
{
    debug_tool_used();
    hud_player_full_health();
}
static void debug_full_cans(void)
{
    debug_tool_used();
    hud_player_full_cans();
}
static void debug_no_damage(void)
{
    if (g_dbg_nodamage)
        debug_tool_used();
    hud_player_no_damage(g_dbg_nodamage);
    log_printf("debug: no damage %s\n", g_dbg_nodamage ? "on" : "off");
}

/* The research logs, switched while playing (they were REJET_HUDLOG, REJET_STAGELOG and REJET_TEXTLOG only). */
static void debug_hud_log(void)
{
    hud_set_logging(g_dbg_hudlog);
    log_printf("debug: HUD log %s\n", g_dbg_hudlog ? "on" : "off");
}
static void debug_stage_log(void)
{
    stagetrace_set_logging(g_dbg_stagelog);
    log_printf("debug: area log %s\n", g_dbg_stagelog ? "on" : "off");
}
static void debug_text_log(void)
{
    gametext_set_logging(g_dbg_textlog, NULL);
    log_printf("debug: text log %s\n", g_dbg_textlog ? "on" : "off");
}

static void debug_hud_test(void)
{
    g_dbg_hudtest_ms = now_ms();
    log_printf("debug: HUD test %s\n", hudkit_test_name(g_dbg_hudtest));
}

static Item g_debug[] = {
    {IT_CHOICE, "Area", &g_dbg_area_i, g_dbg_area_names, 1, 0, -1, NULL,
     "The city's areas, from the mission files. Unnamed ones: jump there and tell us the name."},
    ACTION("Go to area", -1, debug_area_jump,
           "The area's first mission. Leaves this area the way an exit does; saving is then blocked until ReJet closes."),
    {IT_CHOICE, "Mission", &g_dbg_i, g_dbg_names, 1, 0, -1, NULL,
     "The mission files on the disc; each takes you to its area. (seen): loaded by the game this session."},
    ACTION("Jump there", -1, debug_jump,
           "Leaves this area the way an exit does. Saving is then blocked until ReJet closes."),
    ACTION("Cancel jump", -2, flow_cancel_jump, "Drops a jump that's still waiting."),
    TOGGLE("Area info", g_dbg_info, 0, NULL, "The stage, mission, state and tags, on screen; why a jump is waiting."),
    ACTION("Player, HUD, logs", PAGE_DEBUG_TOOLS, NULL, "Full health and cans, no damage, the HUD test, the research logs."),
    INFO("Saving", "Allowed until a tool is used, then blocked until ReJet closes"),
};

static Item g_debug_tools[] = {
    ACTION("Full health", -1, debug_full_health, "Fills the health bar. Saving is then blocked until ReJet closes."),
    ACTION("Full cans", -1, debug_full_cans, "Fills your spray cans to the cap. Saving is then blocked until ReJet closes."),
    TOGGLE("No damage", g_dbg_nodamage, 0, debug_no_damage,
           "Keeps the health bar full: falls and the police can't hurt you. Saving is then blocked until ReJet closes."),
    {IT_CHOICE, "HUD test", &g_dbg_hudtest, g_hudtest_names, HUDTEST_COUNT, 0, -1, debug_hud_test,
     "Shows one HUD state on the ReJet HUD, looping, until set to Off. The game isn't changed."},
    TOGGLE("HUD log", g_dbg_hudlog, 0, debug_hud_log, "Writes the HUD's values and the player's stats to loader.log."),
    TOGGLE("Area log", g_dbg_stagelog, 0, debug_stage_log,
           "Writes each area and mission load, and the game's flow states, to loader.log."),
    TOGGLE("Text log", g_dbg_textlog, 0, debug_text_log, "Writes every line of text the game prints to loader.log, once each."),
    INFO("Saving", "Allowed until a player tool is used, then blocked until ReJet closes"),
};

static void debug_unlock(void)
{
    int n = (int)(sizeof g_main / sizeof g_main[0]);
    if (g_debug_unlocked)
        return;
    g_debug_unlocked = 1;
    for (int i = 0, j = 0; i < n; i++) {
        if (g_main[i].target == PAGE_QUIT)
            g_main_debug[j++] = (Item)ACTION("Debug", PAGE_DEBUG, NULL,
                                             "Testing tools: jump to any area, area details, player tools, the HUD test, logs.");
        g_main_debug[j++] = g_main[i];
    }
    flow_install();
    debug_missions();
    for (int i = 0; i < HUDTEST_COUNT; i++)
        g_hudtest_names[i] = hudkit_test_name(i);
    g_dbg_hudlog = hud_logging_on(); /* on already if switched on at start */
    g_dbg_stagelog = stagetrace_logging();
    g_dbg_textlog = gametext_logging();
    g_debug[0].nchoices = g_dbg_area_count ? g_dbg_area_count : 1;
    g_debug[2].nchoices = g_dbg_count ? g_dbg_count : 1;
    log_printf("debug: menu unlocked, %d mission files, %d areas\n", g_dbg_count, g_dbg_area_count);
}

/* The DEBUG tag once a debug tool was used (saving is blocked), and the area info panel when it's on: top centre. */
static void draw_debug(void)
{
    char line[160];
    float cx = (canvas_left() + canvas_right()) / 2, y = 18, w;
    if (g_debug_used) {
        const char *tag = "DEBUG  -  saving is off until ReJet closes";
        w = text_width(FONT_SMALL, tag) + 32;
        box(cx - w / 2, y, cx + w / 2, y + 38, 8, C_INK);
        text(FONT_SMALL, cx, y + 19 - g_font_px[FONT_SMALL] / g_scale / 2, 1, C_ORANGE, tag);
        y += 46;
    }
    if (g_dbg_info) {
        HudValues v;
        FlowStatus st;
        const char *area;
        hud_values(&v);
        flow_status(&st);
        area = v.stage >= 0 ? hudkit_area_name(v.stage) : NULL;
        snprintf(line, sizeof line, "stage %02d %s  |  mission %04d  state %lu  |  tags %d/%d", v.stage,
                 area ? area : "(not named yet)", st.known ? debugkit_mission_file(st.mission) : -1, st.state,
                 v.tags_done, v.tags_total);
        w = text_width(FONT_SMALL, line) + 32;
        box(cx - w / 2, y, cx + w / 2, y + 38, 8, C_INK);
        text(FONT_SMALL, cx, y + 19 - g_font_px[FONT_SMALL] / g_scale / 2, 1, C_CYAN, line);
        if (st.jump_pending) { /* why a jump hasn't gone yet */
            y += 46;
            if (st.last_run > 60)
                snprintf(line, sizeof line, "jump waiting: the game isn't running its area update (%.0f s)",
                         st.last_run / 60.0);
            else
                snprintf(line, sizeof line, "jump waiting: %s", *st.waiting ? st.waiting : "about to go");
            w = text_width(FONT_SMALL, line) + 32;
            box(cx - w / 2, y, cx + w / 2, y + 38, 8, C_INK);
            text(FONT_SMALL, cx, y + 19 - g_font_px[FONT_SMALL] / g_scale / 2, 1, C_ORANGE, line);
        }
    }
}

/* One input towards the unlock, while the menu is open. */
static void debug_input(int code)
{
    if (!g_debug_unlocked && debugkit_unlock(&g_unlock, code))
        debug_unlock();
}
static Item g_display[] = {
    ACTION(NULL, -2, use_recommended, /* label: display_items_update */
           "Full screen at your screen's resolution, widescreen, the ReJet HUD, smoothing and more draw distance."),
    ACTION("Use original settings", -2, use_original,
           "The Xbox's look: 4:3, the Classic HUD, no smoothing, the Xbox's draw distance. Keeps the resolution."),
    CHOICE("Internal resolution", g_res_i, RES_NAMES, 0, changed_display,
           "How sharp the game looks. Higher is clearer but needs a faster graphics card."),
    CHOICE("Aspect ratio", g_settings.aspect, ASPECT_NAMES, 0, changed_display,
           "Wider shapes show more of the world at the sides."),
    CHOICE("Window size", g_win_i, WIN_NAMES, 0, changed_window, "The size of the game window."),
    TOGGLE("Full screen", g_settings.fullscreen, 0, NULL, "Fill the whole screen."),
    TOGGLE("VSync", g_settings.vsync, 0, changed_display,
           "Matches frames to your monitor to stop screen tearing. Off can feel more responsive."),
    TOGGLE("Show FPS", g_settings.show_fps, 0, changed_save, "Shows the frame rate in the top left corner."),
};
/* How the game looks and what it costs. Anything still on trial goes at the bottom, with "(experimental)" in its
 * label and help, until it's proven (the user, 2026-12-14). */
static char g_hfr_help[240];
static Item g_graphics[] = {
    CHOICE("Anti-aliasing", g_aa_i, AA_NAMES, 0, changed_aa,
           "Smooths jagged edges on outlines, buildings and rails. Higher costs more graphics card time."),
    CHOICE("Texture filtering", g_aniso_i, ANISO_NAMES, 0, changed_aniso,
           "Keeps textures sharp on surfaces seen at an angle, like floors and roads."),
    CHOICE("Draw distance", g_settings.draw_distance, DRAW_NAMES, 0, changed_save,
           "Shows buildings and items from further away, so fewer pop in. Original is the Xbox's. Costly on a Steam Deck."),
    TOGGLE("High frame rate mode (experimental)", g_settings.high_frame_rate, 0, changed_display, g_hfr_help),
};
static void graphics_items_update(void)
{
    unsigned hz;
    if (d3d_hfr_display(&hz) || !hz) /* the first 100 letters or so fit without scrolling */
        snprintf(g_hfr_help, sizeof g_hfr_help,
                 "Smoother motion, up to 120 FPS. Needs a 120 Hz display and a fast PC. Experimental: may flicker in places, "
                 "and controls react slightly later.");
    else
        snprintf(g_hfr_help, sizeof g_hfr_help,
                 "Smoother motion, but it needs a 120 Hz display and yours is at %u Hz. If it can go faster, set that in "
                 "Windows' display settings. Experimental.", hz);
}
static void display_items_update(void)
{
    g_display[0].label = g_recommended_label;
    g_display[2].nchoices = g_res_n; /* Internal resolution: the native height may add one */
}
/* ReJet Radio (audio/radio.h) */
static const char *const MUSIC_NAMES[] = {"Original", "Custom"};
static char g_now_text[200] = "Nothing yet", g_music_help[200];
static void changed_music(void)
{
    settings_save();
    radio_changed();
    if (g_settings.radio && radio_songs() == 0)
        menu_toast("No songs yet: put some in the music folder");
}
static void music_open_folder(void)
{
    menu_toast(radio_open_folder() ? "The music folder is open" : "The music folder couldn't be opened");
}
static void music_next(void)
{
    if (radio_on_air())
        radio_next();
    else
        menu_toast(g_settings.radio ? "No songs yet: put some in the music folder" : "Set Music to Custom first");
}
static Item g_audio[] = {
    {IT_SLIDER, "Master volume", &g_settings.volume, NULL, 0, 0, -1, changed_save, "Turns everything up or down together."},
    {IT_SLIDER, "Music volume", &g_settings.music_volume, NULL, 0, 0, -1, changed_save,
     "How loud the music is, the game's or your own. The game still turns it down when the DJ talks."},
    {IT_SLIDER, "Sound effects volume", &g_settings.effects_volume, NULL, 0, 0, -1, changed_save,
     "How loud everything but the music and the recorded calls is. Turn it down to hear the calls better."},
    CHOICE("Music", g_settings.radio, MUSIC_NAMES, 0, changed_music, g_music_help),
    TOGGLE("Shuffle", g_settings.radio_shuffle, 0, changed_save, "Your songs in any order. Off, in order of their file names."),
    ACTION("Next song", -2, music_next, "Skips to the next of your songs."),
    ACTION("Open the music folder", -2, music_open_folder,
           "Put your songs in here: WAV, MP3, FLAC, M4A or WMA. Folders inside it work too."),
    INFO("Playing", g_now_text),
    TOGGLE("Now playing pop-up", g_settings.now_playing, 0, changed_save,
           "Shows the song and artist when a new song starts, the game's or your own."),
    TOGGLE("Mute in background", g_settings.mute_in_background, 0, changed_save,
           "No sound while you're using another window."),
};
static void setup_again(void);
static Item g_game[] = {
    CHOICE("HUD", g_settings.hud_style, HUD_NAMES, 0, changed_save,
           "Classic: the game's own HUD. Refined: the game's HUD, redrawn sharp and clean. ReJet: our own HUD."),
    CHOICE("HUD size", g_hud_size_i, HUD_SIZE_NAMES, 0, changed_hud_size,
           "How big the ReJet HUD is. Smaller keeps more of the city in view; bigger reads better on a small screen."),
    CHOICE("Menus", g_settings.title_menu, TITLE_NAMES, 0, changed_save,
           "The game's own menus, from the title to the map. ReJet's are in English only: other languages keep the Classic ones."),
    CHOICE("Language", g_settings.language, LANG_NAMES, 1, changed_save, "Text and voice language."),
    TOGGLE("Achievement pop-ups", g_settings.ach_popups, 0, changed_save,
           "A banner when you earn an achievement. Off, they still count: see Achievements."),
    TOGGLE("Achievement sound", g_settings.ach_sound, 0, changed_save,
           "The radio DJ calls it when you earn an achievement (a sound from your game)."),
    ACTION("Photo mode", -1, photo_toggle,
           "Stop the game and look round with a free camera, with no HUD; photos go to Pictures\\ReJet. Also F8."),
    ACTION("Custom graffiti", PAGE_GRAFFITI, NULL, "Turn your own pictures into graffiti designs for the game."),
    {IT_INFO, "Game files", NULL, NULL, 0, 0, -1, NULL, g_folder_text},
    ACTION("Choose other game files", -2, setup_again,
           "Next time ReJet starts it asks for your disc image or game folder again."),
};
/* Custom graffiti (ui/graffiti.c): a picture from ReJet's graffiti folder as a new design; the player's
 * designs can be looked at and deleted, never changed. A tab per size (LB / RB, as the Achievements page), its rows on the left and the
 * design's canvas on the right, showing the picture as it would go on while it is being picked. */
static GraffDesign g_gr_all[GRAFF_MAX_DESIGNS];
static int g_gr_nall, g_gr_tab, g_gr_of_tab[GRAFF_MAX_DESIGNS], g_gr_ntab;
static char g_gr_pic_buf[GRAFF_MAX_PICTURES][64], g_gr_design_label[GRAFF_MAX_DESIGNS][16];
/* Design: "New design" first, then the tab's designs */
static const char *g_gr_pics[GRAFF_MAX_PICTURES + 1], *g_gr_design_names[GRAFF_MAX_DESIGNS + 1];
static int g_gr_delete_armed; /* Delete was pressed once for this design (its number + 1) */
static int g_gr_npics, g_gr_design_i, g_gr_pic_i, g_gr_shape_i, g_gr_gen;
/* each tab keeps its own picks while the menu is open */
static int g_gr_keep_design[GRAFF_SIZES], g_gr_keep_shape[GRAFF_SIZES];
static char g_gr_keep_pic[GRAFF_SIZES][64];
static char g_gr_open_help[160];
static const char *const GR_SHAPE_NAMES[] = {"Whole picture", "Fill the design"};
static const char *const GR_NONE[] = {"None yet"};
static void gr_tab_build(void);
/* The picked design; NULL for "New design". */
static const GraffDesign *gr_design(void)
{
    return g_gr_design_i > 0 && g_gr_design_i <= g_gr_ntab ? &g_gr_all[g_gr_of_tab[g_gr_design_i - 1]] : NULL;
}
static void gr_changed(void)
{
    g_gr_gen++; /* the preview follows */
    g_gr_delete_armed = 0;
    if (gr_design())
        g_gr_pic_i = 0; /* a design of the player's shows as it is: pictures only make new ones */
    g_gr_pics[0] = gr_design() ? "As it is" : "Pick one";
}
/* Design row on the design with save number `number`, if the tab has it. */
static void gr_pick_number(int number)
{
    for (int i = 0; i < g_gr_ntab; i++)
        if (g_gr_all[g_gr_of_tab[i]].number == number)
            g_gr_design_i = i + 1;
}
static void gr_import(void)
{
    char msg[200];
    int number = 0;
    if (!g_gr_pic_i) {
        menu_toast(g_gr_npics ? "Pick a picture first." : "Put a PNG or JPEG in ReJet's graffiti folder first.");
        return;
    }
    if (gr_design())
        return; /* only new designs: the player's own are never written over */
    graffiti_create(g_gr_tab, g_gr_pics[g_gr_pic_i], g_gr_shape_i ? GRAFF_FILL : GRAFF_FIT, &number, msg, sizeof msg);
    menu_toast("%s", msg);
    g_gr_pic_i = 0; /* the preview shows the design as now saved */
    gr_tab_build();
    gr_pick_number(number);
    gr_changed();
}
static void gr_delete(void)
{
    char msg[200];
    const GraffDesign *d = gr_design();
    if (!d)
        return;
    if (g_gr_delete_armed != d->number + 1) {
        menu_toast("Press Delete again to delete design %s for good.", g_gr_design_label[g_gr_design_i - 1]);
        g_gr_delete_armed = d->number + 1;
        return;
    }
    graffiti_delete(d, msg, sizeof msg);
    menu_toast("%s", msg);
    g_gr_pic_i = 0;
    g_gr_design_i = 0;
    gr_tab_build();
    gr_changed();
}
static void gr_open_folder(void)
{
    if (!graffiti_open_folder())
        menu_toast("Couldn't open it. The folder is %s.", graffiti_folder_label());
}
static Item g_graffiti[] = {
    {IT_CHOICE, "Design", &g_gr_design_i, GR_NONE, 1, 0, -1, gr_changed,
     "New design adds a picture to the game. Your designs of this size are here too, to look at or delete."},
    {IT_CHOICE, "Picture", &g_gr_pic_i, GR_NONE, 1, 0, -1, gr_changed,
     "A picture from ReJet's graffiti folder, shown on the design as you pick. See-through parts stay see-through."},
    CHOICE("Shape", g_gr_shape_i, GR_SHAPE_NAMES, 0, gr_changed,
           "Whole picture: all of it, with see-through edges. Fill: covers the design, cutting off the overflow."),
    ACTION("Save", -3, gr_import, "Adds the picture to the game as a new design. Pick it in the game's graffiti menu."),
    ACTION("Delete", -3, gr_delete, "Deletes this design from the game for good. Press it twice."),
    ACTION("Open the folder", -3, gr_open_folder, g_gr_open_help),
};
/* The rows for the current tab's size. */
static void gr_tab_build(void)
{
    char kept[64] = "";
    unsigned w, h;
    if (g_gr_pic_i > 0 && g_gr_pic_i <= g_gr_npics)
        snprintf(kept, sizeof kept, "%s", g_gr_pics[g_gr_pic_i]);
    g_gr_nall = graffiti_designs(g_gr_all, GRAFF_MAX_DESIGNS);
    g_gr_ntab = 0;
    for (int i = 0; i < g_gr_nall; i++)
        if (g_gr_all[i].size == g_gr_tab) {
            g_gr_of_tab[g_gr_ntab++] = i;
        }
    for (int i = 0; i < g_gr_ntab; i++) /* by size: "1 of 2" (the game's own GRAFFITI00N counts every size) */
        snprintf(g_gr_design_label[i], sizeof g_gr_design_label[0], "%d of %d", i + 1, g_gr_ntab);
    if (g_gr_design_i > g_gr_ntab)
        g_gr_design_i = 0;
    g_gr_npics = graffiti_pictures(g_gr_pic_buf, GRAFF_MAX_PICTURES);
    g_gr_pics[0] = "Pick one";
    g_gr_pic_i = 0;
    for (int i = 0; i < g_gr_npics; i++) {
        g_gr_pics[i + 1] = g_gr_pic_buf[i];
        if (!strcmp(g_gr_pic_buf[i], kept))
            g_gr_pic_i = i + 1;
    }
    g_gr_design_names[0] = "New design";
    for (int i = 0; i < g_gr_ntab; i++)
        g_gr_design_names[i + 1] = g_gr_design_label[i];
    g_graffiti[0].choices = g_gr_design_names;
    g_graffiti[0].nchoices = g_gr_ntab + 1;
    g_graffiti[1].choices = g_gr_pics;
    g_graffiti[1].nchoices = g_gr_npics + 1;
    graffkit_design_size(g_gr_tab, &w, &h);
    snprintf(g_gr_open_help, sizeof g_gr_open_help,
             "%s: put PNG or JPEG pictures there. %s designs are %u x %u.", graffiti_folder_label(),
             graffkit_size_name(g_gr_tab), w, h);
    gr_changed();
}
/* Custom graffiti rows that don't apply: the design picker with no design yet; picture, shape and Save
 * on one of the player's designs (only new designs are made); Delete on a new design. */
static int gr_row_disabled(const Item *it)
{
    int own = gr_design() != NULL;
    return (it == &g_graffiti[0] && !g_gr_ntab) || (own && it >= &g_graffiti[1] && it <= &g_graffiti[3]) ||
           (it == &g_graffiti[4] && !own);
}
/* The tab's rows, with `pic` picked if it is still in the folder ("" for the design as it is). */
static void gr_tab_select(const char *pic)
{
    char want[64];
    snprintf(want, sizeof want, "%s", pic);
    g_gr_pic_i = 0;
    gr_tab_build();
    for (int i = 1; i <= g_gr_npics; i++)
        if (!strcmp(g_gr_pics[i], want))
            g_gr_pic_i = i;
    gr_changed();
}
static void graffiti_page_build(void)
{
    memset(g_gr_keep_design, 0, sizeof g_gr_keep_design); /* fresh picks each time the page opens */
    memset(g_gr_keep_shape, 0, sizeof g_gr_keep_shape);
    memset(g_gr_keep_pic, 0, sizeof g_gr_keep_pic);
    g_gr_design_i = g_gr_shape_i = 0;
    gr_tab_select("");
}

/* The preview: the design's canvas, rebuilt when what it shows changes. */
static IDirect3DTexture9 *g_gr_tex;
static unsigned g_gr_tex_w, g_gr_tex_h;
static int g_gr_tex_gen = -1;
static void gr_preview_release(void)
{
    if (g_gr_tex)
        IDirect3DTexture9_Release(g_gr_tex);
    g_gr_tex = NULL;
    g_gr_tex_gen = -1;
}
static void gr_preview_update(void)
{
    static char cached_name[64];
    static unsigned char *cached;
    static unsigned cw, ch;
    unsigned w, h, pw = 0, ph = 0;
    unsigned char *pic = NULL, *out;
    D3DLOCKED_RECT lr;
    if (g_gr_tex_gen == g_gr_gen && g_gr_tex)
        return;
    g_gr_tex_gen = g_gr_gen;
    graffkit_design_size(g_gr_tab, &w, &h); /* the part of the canvas the design uses */
    if (g_gr_pic_i > 0) { /* the picture as it would go on: fitted to the design */
        const char *name = g_gr_pics[g_gr_pic_i];
        if (strcmp(name, cached_name)) {
            free(cached);
            cached = graffiti_picture(name, &cw, &ch);
            snprintf(cached_name, sizeof cached_name, "%s", cached ? name : "");
        }
        if (cached && (pic = (unsigned char *)malloc((size_t)w * h * 4)) != NULL)
            graffkit_fit(cached, cw, ch, pic, w, h, g_gr_shape_i ? GRAFF_FILL : GRAFF_FIT);
    }
    else if (gr_design() && (pic = graffiti_design_picture(gr_design(), &pw, &ph)) != NULL) { /* as saved */
        if (pw < w || ph < h) {
            free(pic);
            pic = NULL;
        }
        else /* its used part, from the top left */
            for (unsigned y = 0; y < h; y++)
                memmove(pic + (size_t)y * w * 4, pic + (size_t)y * pw * 4, (size_t)w * 4);
    }
    if (g_gr_tex && (g_gr_tex_w != w || g_gr_tex_h != h))
        gr_preview_release(), g_gr_tex_gen = g_gr_gen;
    if (!g_gr_tex && FAILED(IDirect3DDevice9Ex_CreateTexture(DEV, w, h, 1, D3DUSAGE_DYNAMIC, D3DFMT_A8R8G8B8,
                                                              D3DPOOL_DEFAULT, &g_gr_tex, NULL))) {
        g_gr_tex = NULL;
        free(pic);
        return;
    }
    g_gr_tex_w = w;
    g_gr_tex_h = h;
    if ((out = (unsigned char *)malloc((size_t)w * h * 4)) != NULL) {
        graffkit_preview(pic, w, h, out);
        if (SUCCEEDED(IDirect3DTexture9_LockRect(g_gr_tex, 0, &lr, NULL, D3DLOCK_DISCARD))) {
            for (unsigned y = 0; y < h; y++)
                memcpy((BYTE *)lr.pBits + (size_t)y * lr.Pitch, out + (size_t)y * w * 4, (size_t)w * 4);
            IDirect3DTexture9_UnlockRect(g_gr_tex, 0);
        }
        free(out);
    }
    free(pic);
}
static Item g_controls[] = {
    ACTION("Change buttons and keys", PAGE_BINDS, NULL, "What each button and key does, and how to move it."),
    CHOICE("Rumble", g_rumble_i, RUMBLE_NAMES, 0, changed_rumble,
           "How strongly the controller shakes when the game asks it to. Off stops it."),
    TOGGLE("Right-stick camera", g_settings.camera, 0, changed_save,
           "Turn the camera round you with the right stick while skating. It stays where you put it. Off: the original."),
    CHOICE("Camera speed", g_settings.camera_speed, CAMERA_SPEED_NAMES, 0, changed_save, "How fast the right stick turns the camera."),
    TOGGLE("Auto recentre", g_settings.camera_recentre, 0, changed_save,
           "After 3 s without the right stick the camera swings behind you. Holding a direction keeps you on course. The Camera behind you button does it any time."),
    TOGGLE("Invert camera left / right", g_settings.camera_invert_x, 0, changed_save, "Push right to turn the view left."),
    TOGGLE("Invert camera up / down", g_settings.camera_invert_y, 0, changed_save, "Push up to look down."),
    CHOICE("Button icons", g_settings.pad_icons, PAD_ICON_NAMES, 0, changed_save,
           "Automatic follows the controller you used last. Pick one if ReJet can't tell which you have."),
    TOGGLE("Buttons in the game", g_settings.game_buttons, 0, changed_save,
           "The game's own button pictures follow Button icons too. Off: the original Xbox ones."),
    TOGGLE("Other controllers", g_settings.other_pads, 1, changed_save,
           "PlayStation, Nintendo and D-Input controllers without Steam. Turn it off if another program makes yours count twice."),
};
/* Controls > Change buttons and keys. The rows without a help line never move. */
#define MOVE_HELP "Select it, then press the button or key you want. Another action using it loses it. The game's own menus follow too."
#define KEY_HELP "Select it, then press the key you want. Another action using it loses it. On a controller it's the stick."
static void binds_reset(void)
{
    bind_defaults(&g_settings.binds);
    settings_save();
    log_printf("menu: buttons and keys back to the original\n");
    menu_toast("Buttons and keys are back to the original");
}
static Item g_binds[] = {
    BIND("Jump, select", ACT_JUMP, MOVE_HELP),
    BIND("Boost dash (10 cans), back", ACT_BOOST, MOVE_HELP),
    BIND("Trick 1", ACT_TRICK1, MOVE_HELP),
    BIND("Trick 2", ACT_TRICK2, MOVE_HELP),
    BIND("Spray graffiti, talk", ACT_SPRAY, MOVE_HELP),
    BIND("Camera behind you", ACT_CAMERA, MOVE_HELP),
    BIND("Shuffle", ACT_SHUFFLE, MOVE_HELP),
    BIND("Map, pause", ACT_MAP, "Select it, then press the button or key you want. Enter always works as well."),
    BIND("Screenshot", ACT_SCREENSHOT, "Give it a button on your controller. Press the same one again to clear it. F12 on the keyboard."),
    BIND("Photo mode", ACT_PHOTO, "Give it a button on your controller. Press the same one again to clear it. F8 on the keyboard."),
    BIND("Forward", ACT_FORWARD, KEY_HELP),
    BIND("Backward", ACT_BACKWARD, KEY_HELP),
    BIND("Left", ACT_LEFT, KEY_HELP),
    BIND("Right", ACT_RIGHT, KEY_HELP),
    BIND("Look up (standing)", ACT_LOOK_UP, KEY_HELP),
    BIND("Look down", ACT_LOOK_DOWN, KEY_HELP),
    BIND("Look left", ACT_LOOK_LEFT, KEY_HELP),
    BIND("Look right", ACT_LOOK_RIGHT, KEY_HELP),
    PAD("ReJet menu", BTN_BACK, -1, "F1"),
    PAD("Game menus", BTN_DPAD, -1, "Arrow keys, Enter, Esc"),
    INFO("Bug capture, log marker", "F11, F10"),
    ACTION("Put everything back", -3, binds_reset, "Every button and key as the game had them."),
};
static const char *bind_label(int act)
{
    for (int i = 0; i < (int)(sizeof g_binds / sizeof g_binds[0]); i++)
        if (g_binds[i].type == IT_BIND && g_binds[i].target == act)
            return g_binds[i].label;
    return "";
}

/* Leaving the page with something of the game's left without a button, or without a key when there's no controller. */
static void binds_leave(void)
{
    const int keys = !pad_connected(), act = bind_missing(&g_settings.binds, keys);
    if (act >= 0)
        menu_toast_for(5000, keys ? "Still without a key: %s" : "Still without a button: %s", bind_label(act));
}
static Item g_report[] = {
    CHOICE("What went wrong", g_kind_i, REPORT_KINDS, 0, NULL, "Pick the closest."),
    {IT_TEXT, "Note", NULL, NULL, 0, 0, -1, NULL, "Optional: type what happened (keyboard; on a Steam Deck, Steam + X)."},
    ACTION("Save report", -1, report_save, "Saves a capture of the game screen with your note."),
    ACTION("Cancel", -2, NULL, NULL),
};
static void restart_now(void)
{
    log_printf("menu: restart\n");
    loader_request_restart();
    quit_now();
}

static Item g_quit[] = {
    ACTION("No, keep playing", -2, NULL, NULL),
    ACTION("Restart ReJet", -1, restart_now,
           "Closes and starts again, at the title. Unsaved progress is lost; saving works again after a debug tool."),
    ACTION("Yes, quit", -1, quit_now, "Unsaved progress is lost."),
};

/* The Achievements page, the trophy wall (the user's pick, 2026-12-14): a tab per group (LB / RB), a grid of trophy
 * tiles, and the selected one's name, description and progress in a panel. Its items are the current group's, in
 * the list's order; built each time it opens (achievements.c has the state). */
#define ACH_COLS 5
static Item g_ach[ACH_MAX];
static char g_ach_name[ACH_MAX][96], g_ach_desc[ACH_MAX][192], g_ach_val[ACH_MAX][24];
static int g_ach_done[ACH_MAX], g_ach_cur[ACH_MAX], g_ach_goal[ACH_MAX], g_ach_idx[ACH_MAX]; /* idx: its place in achkit's list */
static int g_ach_start[ACH_GROUPS], g_ach_n[ACH_GROUPS], g_ach_got[ACH_GROUPS], g_ach_tab, g_ach_total, g_ach_earned;
static void ach_page_build(void)
{
    AchState st;
    AchSnapshot s;
    int n = achkit_count(), k = 0;
    achievements_view(&st, &s);
    g_ach_total = g_ach_earned = 0;
    for (int g = 0; g < ACH_GROUPS; g++) {
        g_ach_start[g] = k;
        g_ach_n[g] = g_ach_got[g] = 0;
        for (int i = 0; i < n && k < ACH_MAX; i++) {
            if (achkit_group(i) != g)
                continue;
            achkit_text(i, g_ach_name[k], sizeof g_ach_name[k], g_ach_desc[k], sizeof g_ach_desc[k]);
            achkit_progress(i, &st, &s, &g_ach_cur[k], &g_ach_goal[k]);
            g_ach_done[k] = st.unlocked[i];
            g_ach_idx[k] = i;
            if (st.unlocked[i])
                snprintf(g_ach_val[k], sizeof g_ach_val[k], "Unlocked");
            else if (g_ach_goal[k] > 1)
                snprintf(g_ach_val[k], sizeof g_ach_val[k], "%d / %d", g_ach_cur[k], g_ach_goal[k]);
            else
                snprintf(g_ach_val[k], sizeof g_ach_val[k], "Locked");
            g_ach[k] = (Item){IT_INFO, g_ach_name[k], NULL, NULL, 0, 0, -1, NULL, g_ach_desc[k], {0, 0}, g_ach_val[k]};
            g_ach_n[g]++;
            g_ach_got[g] += g_ach_done[k];
            k++;
        }
        g_ach_total += g_ach_n[g];
        g_ach_earned += g_ach_got[g];
    }
}

static Item *page_items(int page, int *n)
{
    switch (page) {
#define P(arr) *n = (int)(sizeof arr / sizeof arr[0]); return arr
    case PAGE_MAIN:
        if (g_debug_unlocked) {
            P(g_main_debug);
        }
        P(g_main);
    case PAGE_DEBUG: P(g_debug);
    case PAGE_DEBUG_TOOLS: P(g_debug_tools);
    case PAGE_DISPLAY: P(g_display);
    case PAGE_GRAPHICS: P(g_graphics);
    case PAGE_AUDIO: P(g_audio);
    case PAGE_GAME: P(g_game);
    case PAGE_CONTROLS: P(g_controls);
    case PAGE_BINDS: P(g_binds);
    case PAGE_REPORT: P(g_report);
    case PAGE_GRAFFITI: P(g_graffiti);
    case PAGE_ACH: /* the current group's */
        *n = g_ach_n[g_ach_tab] ? g_ach_n[g_ach_tab] : 1;
        return g_ach + g_ach_start[g_ach_tab];
    default: P(g_quit);
#undef P
    }
}

static void start_close(const char *why)
{
    if (g_closing)
        return;
    InterlockedExchange(&g_bind_act, -1);
    if (g_page == PAGE_BINDS)
        binds_leave();
    log_printf("menu: close (%s)\n", why);
    g_closing = 1;
    g_t_close = now_ms();
    g_text_focus = 0;
}

static void open_page(int page, int dir)
{
    if (page == PAGE_DEBUG) { /* the game may have loaded more missions since */
        debug_missions();
        g_debug[0].nchoices = g_dbg_area_count ? g_dbg_area_count : 1;
        g_debug[2].nchoices = g_dbg_count ? g_dbg_count : 1;
    }
    if (page == PAGE_ACH)
        ach_page_build();
    if (page == PAGE_GRAFFITI)
        graffiti_page_build();
    if (page == PAGE_MAIN) { /* the Achievements row's help: how many so far */
        static char help[96];
        AchState st;
        AchSnapshot s;
        achievements_view(&st, &s);
        snprintf(help, sizeof help, "%d of %d earned. What each one needs, and your progress.", achkit_unlocked(&st),
                 achkit_count());
        for (unsigned i = 0; i < sizeof g_main / sizeof g_main[0]; i++)
            if (g_main[i].target == PAGE_ACH)
                g_main[i].help = help;
        for (unsigned i = 0; i < sizeof g_main_debug / sizeof g_main_debug[0]; i++)
            if (g_main_debug[i].target == PAGE_ACH)
                g_main_debug[i].help = help;
    }
    g_page = page;
    g_page_dir = dir;
    if (page == PAGE_GRAFFITI && item_disabled(&g_graffiti[g_sel[page]])) /* no design to pick yet: start on the picture */
        g_sel[page] = 1;
    g_t_page = g_t_head = g_t_sel = now_ms();
    g_sel_pos = (float)g_sel[page];
}

static void go_back(void)
{
    if (g_page == PAGE_BINDS)
        binds_leave();
    if (g_depth)
        open_page(g_stack[--g_depth], -1);
    else
        start_close("back from the main page");
}

static void report_save(void)
{
    char note[256];
    snprintf(note, sizeof note, "%s: %s", REPORT_KINDS[g_kind_i], g_note[0] ? g_note : "(no note)");
    if (g_host.request_capture)
        g_host.request_capture(note);
    log_printf("menu: bug report: %s\n", note);
    g_note[0] = 0;
    g_kind_i = 0;
}

static void quit_now(void)
{
    log_printf("menu: quit\n");
    settings_save();
    PostMessageW(g_host.wnd, WM_CLOSE, 0, 0);
}

static void apply_full_screen(void)
{
    settings_save();
    if (g_host.apply_window)
        g_host.apply_window();
}

static BindPad g_bind_prev[PAD_PORTS];
static ULONGLONG g_bind_until; /* gives up then */
static int g_bind_armed;       /* the Enter or Space that chose the row has been let go */

static void bind_begin(int act)
{
    XINPUT_GAMEPAD g;
    for (unsigned p = 0; p < PAD_PORTS; p++)
        pads_read_all(p, &g, &g_bind_prev[p]); /* the button that chose the row doesn't count */
    g_bind_until = GetTickCount64() + 8000;
    g_bind_armed = 0;
    InterlockedExchange(&g_bind_key, 0);
    InterlockedExchange(&g_bind_act, act);
}

/* While a row waits: takes the next button or key for it. Returns 1 while it does, when the menu gets nothing else. */
static int bind_poll(void)
{
    const int act = (int)g_bind_act, vk = (int)InterlockedExchange(&g_bind_key, 0);
    int button = PB_NONE, cancel = GetTickCount64() > g_bind_until, done = 0, other = -1;
    if (act < 0)
        return 0;
    for (unsigned p = 0; p < PAD_PORTS; p++) {
        XINPUT_GAMEPAD g;
        BindPad now;
        int dir;
        pads_read_all(p, &g, &now);
        if (!button)
            button = bind_pressed(&g_bind_prev[p], &now);
        cancel |= (now.buttons & ~g_bind_prev[p].buttons & XINPUT_GAMEPAD_BACK) != 0;
        g_bind_prev[p] = now;
        g_pad_prev[p] = pad_buttons(p, &dir); /* what is held now does nothing in the menu afterwards */
        g_pad_dir_prev[p] = dir;
        g_repeat_at[p] = GetTickCount64() + 400;
    }
    if (!g_bind_armed) /* a held Enter repeats */
        g_bind_armed = !((GetAsyncKeyState(VK_RETURN) | GetAsyncKeyState(VK_SPACE)) & 0x8000);
    else if (vk == VK_ESCAPE)
        cancel = 1;
    else if (vk && act != ACT_SCREENSHOT && act != ACT_PHOTO) {
        done = bind_set_key(&g_settings.binds, act, vk, &other);
        if (!done)
            menu_toast("That key can't be used");
        else
            log_printf("menu: action %d is key %d now (taken from %d)\n", act, vk, other);
    }
    if (button && act < ACT_PAD_COUNT) {
        done = bind_set_pad(&g_settings.binds, act, button, &other);
        if (done)
            log_printf("menu: action %d is button %d now (taken from %d)\n", act, g_settings.binds.pad[act], other);
    }
    if (done) {
        settings_save();
        g_t_value = now_ms();
        if (other >= 0)
            menu_toast(button ? "%s has no button now" : "%s has no key now", bind_label(other));
    }
    if (done || cancel)
        InterlockedExchange(&g_bind_act, -1);
    return 1;
}

static void handle_event(int ev, char ch)
{
    int n;
    Item *items = page_items(g_page, &n), *it;
    int *sel = &g_sel[g_page];
    if (g_closing)
        return;
    if (*sel >= n)
        *sel = 0;
    it = &items[*sel];
    if (item_disabled(it) && (ev == IN_LEFT || ev == IN_RIGHT || ev == IN_OK))
        return;
    if (g_page == PAGE_MAIN && (ev == IN_LEFT || ev == IN_RIGHT)) /* the pause page's tiles run across */
        ev = ev == IN_LEFT ? IN_UP : IN_DOWN;
    if (g_page == PAGE_GRAFFITI && (ev == IN_TAB_PREV || ev == IN_TAB_NEXT)) { /* a tab per size */
        g_gr_keep_design[g_gr_tab] = g_gr_design_i;
        g_gr_keep_shape[g_gr_tab] = g_gr_shape_i;
        snprintf(g_gr_keep_pic[g_gr_tab], sizeof g_gr_keep_pic[0], "%s", g_gr_pic_i ? g_gr_pics[g_gr_pic_i] : "");
        g_gr_tab = (g_gr_tab + (ev == IN_TAB_PREV ? GRAFF_SIZES - 1 : 1)) % GRAFF_SIZES;
        g_gr_design_i = g_gr_keep_design[g_gr_tab];
        g_gr_shape_i = g_gr_keep_shape[g_gr_tab];
        gr_tab_select(g_gr_keep_pic[g_gr_tab]);
        if (item_disabled(&items[*sel]))
            *sel = 1;
        g_page_dir = ev == IN_TAB_PREV ? -1 : 1;
        g_t_page = g_t_sel = now_ms();
        return;
    }
    if (g_page == PAGE_ACH) { /* the trophy wall: a grid, and a tab per group */
        if (ev == IN_TAB_PREV || ev == IN_TAB_NEXT) {
            g_ach_tab = (g_ach_tab + (ev == IN_TAB_PREV ? ACH_GROUPS - 1 : 1)) % ACH_GROUPS;
            *sel = 0;
            g_page_dir = ev == IN_TAB_PREV ? -1 : 1;
            g_t_page = g_t_sel = now_ms();
            return;
        }
        if (ev == IN_UP || ev == IN_DOWN || ev == IN_LEFT || ev == IN_RIGHT) {
            int to = achkit_grid_move(*sel, n, ACH_COLS, ev == IN_LEFT ? -1 : ev == IN_RIGHT ? 1 : 0,
                                      ev == IN_UP ? -1 : ev == IN_DOWN ? 1 : 0);
            if (to != *sel) {
                *sel = to;
                g_t_sel = now_ms();
            }
            return;
        }
        if (ev == IN_OK)
            return;
    }
    switch (ev) {
    case IN_UP:
    case IN_DOWN:
        for (int k = 0; k < n; k++) { /* the next row that applies */
            *sel = (*sel + (ev == IN_UP ? n - 1 : 1)) % n;
            if (!item_disabled(&items[*sel]))
                break;
        }
        if (abs(*sel - (int)(g_sel_pos + 0.5f)) > 1) /* wrapped round: jump, don't glide across */
            g_sel_pos = (float)*sel;
        g_t_sel = now_ms();
        break;
    case IN_LEFT:
    case IN_RIGHT: {
        int d = ev == IN_LEFT ? -1 : 1;
        if (it->type == IT_CHOICE || it->type == IT_TOGGLE) {
            *it->value = (*it->value + d + it->nchoices) % it->nchoices;
            g_value_dir = d;
            g_t_value = now_ms();
            if (it->value == &g_settings.fullscreen)
                apply_full_screen();
            else if (it->changed)
                it->changed();
        }
        else if (it->type == IT_SLIDER) {
            int v = *it->value + d * 10;
            *it->value = v < 0 ? 0 : v > 100 ? 100 : v;
            g_value_dir = d;
            g_t_value = now_ms();
            if (it->changed)
                it->changed();
        }
        break;
    }
    case IN_OK:
        if (it->type == IT_ACTION) {
            if (it->changed)
                it->changed();
            if (g_page == PAGE_GRAFFITI && item_disabled(it)) { /* saved or deleted: the row has done its work */
                *sel = item_disabled(&items[0]) ? 1 : 0;
                g_t_sel = now_ms();
            }
            if (it->target == -1)
                start_close(it->changed == report_save ? "bug report saved" : "resume");
            else if (it->target == -2)
                go_back();
            else if (it->target == -3)
                ; /* stays on the page */
            else if (g_depth < 8) {
                g_stack[g_depth++] = g_page;
                g_sel[it->target] = 0;
                open_page(it->target, 1);
            }
        }
        else if (it->type == IT_TOGGLE || it->type == IT_CHOICE)
            handle_event(IN_RIGHT, 0);
        else if (it->type == IT_TEXT)
            handle_event(IN_DOWN, 0);
        else if (it->type == IT_BIND)
            bind_begin(it->target);
        break;
    case IN_BACK:
        go_back();
        break;
    case IN_CLOSE:
        start_close("Start, Back or F1");
        break;
    case IN_CHAR:
        if (it->type == IT_TEXT && strlen(g_note) + 1 < sizeof g_note) {
            size_t l = strlen(g_note);
            g_note[l] = ch;
            g_note[l + 1] = 0;
        }
        break;
    case IN_ERASE:
        if (it->type == IT_TEXT && g_note[0])
            g_note[strlen(g_note) - 1] = 0;
        break;
    }
    items = page_items(g_page, &n);
    g_text_focus = !g_closing && items[g_sel[g_page] < n ? g_sel[g_page] : 0].type == IT_TEXT;
}

/* An input, with the sound the game's own menus make for it: only when it did something. */
static void handle(int ev, char ch)
{
    int n, page = g_page, sel = g_sel[g_page], tabs = g_ach_tab + 100 * g_gr_tab;
    const Item *items = page_items(page, &n), *it = &items[sel < n ? sel : 0];
    int *value = it->type == IT_CHOICE || it->type == IT_TOGGLE || it->type == IT_SLIDER ? it->value : NULL, was = value ? *value : 0;
    int acts = ev == IN_OK && !item_disabled(it) && (it->type == IT_ACTION || it->type == IT_BIND) && page != PAGE_ACH;
    if (g_closing)
        return;
    handle_event(ev, ch);
    if (ev == IN_BACK || ev == IN_CLOSE)
        ui_sound(UI_SOUND_BACK);
    else if (acts)
        ui_sound(UI_SOUND_CHOOSE);
    else if ((value && *value != was) || tabs != g_ach_tab + 100 * g_gr_tab)
        ui_sound(UI_SOUND_CHANGE);
    else if (g_sel[page] != sel)
        ui_sound(UI_SOUND_MOVE);
}

/* ------------------------------------------------------------------ menu drawing */

static IDirect3DTexture9 *g_frozen; /* the last game frame, behind the menu */

/* How open the menu is, 0..1 (opening, then closing). */
static float openness(void)
{
    float o = ease_out(progress(g_t_open, 160)); /* menus feel slow past ~150 ms (MENU_DESIGN.md) */
    if (g_closing)
        o *= 1 - ease_out(progress(g_t_close, 120));
    return o;
}

/* A texture as an opaque quad: its corners (top left, top right, bottom left, bottom right) in back-buffer pixels. */
static void tex_quad_at(IDirect3DTexture9 *tex, const float *p, DWORD c, float u0, float u1)
{
    Vertex v[6];
    IDirect3DSurface9 *bb = NULL, *old_rt = NULL;
    if (!tex)
        return;
    /* Into the device's back buffer, like the rest of the menu: the current target is the game's,
     * which with anti-aliasing on is a separate multisampled surface. Drawn there, the frozen
     * frame never reached the screen, and the menu's translucent layers piled up frame after
     * frame (the background stripes turned solid). */
    IDirect3DDevice9Ex_GetRenderTarget(DEV, 0, &old_rt);
    IDirect3DDevice9Ex_GetBackBuffer(DEV, 0, 0, D3DBACKBUFFER_TYPE_MONO, &bb);
    IDirect3DDevice9Ex_SetRenderTarget(DEV, 0, bb);
    v[0] = (Vertex){p[0], p[1], 0, 1, c, u0, 0};
    v[1] = (Vertex){p[2], p[3], 0, 1, c, u1, 0};
    v[2] = (Vertex){p[4], p[5], 0, 1, c, u0, 1};
    v[3] = v[1];
    v[4] = (Vertex){p[6], p[7], 0, 1, c, u1, 1};
    v[5] = v[2];
    IDirect3DDevice9Ex_SetTexture(DEV, 0, (IDirect3DBaseTexture9 *)tex);
    IDirect3DDevice9Ex_SetFVF(DEV, FVF);
    IDirect3DDevice9Ex_SetRenderState(DEV, D3DRS_ALPHABLENDENABLE, FALSE);
    IDirect3DDevice9Ex_SetRenderState(DEV, D3DRS_ZENABLE, D3DZB_FALSE);
    IDirect3DDevice9Ex_SetRenderState(DEV, D3DRS_STENCILENABLE, FALSE);
    IDirect3DDevice9Ex_SetRenderState(DEV, D3DRS_SCISSORTESTENABLE, FALSE);
    IDirect3DDevice9Ex_SetRenderState(DEV, D3DRS_CULLMODE, D3DCULL_NONE);
    IDirect3DDevice9Ex_SetRenderState(DEV, D3DRS_LIGHTING, FALSE);
    IDirect3DDevice9Ex_SetVertexShader(DEV, NULL);
    IDirect3DDevice9Ex_SetPixelShader(DEV, NULL);
    IDirect3DDevice9Ex_SetSamplerState(DEV, 0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
    IDirect3DDevice9Ex_SetSamplerState(DEV, 0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
    IDirect3DDevice9Ex_SetTextureStageState(DEV, 0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    IDirect3DDevice9Ex_SetTextureStageState(DEV, 0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    IDirect3DDevice9Ex_SetTextureStageState(DEV, 0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    IDirect3DDevice9Ex_SetTextureStageState(DEV, 1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    IDirect3DDevice9Ex_BeginScene(DEV);
    IDirect3DDevice9Ex_DrawPrimitiveUP(DEV, D3DPT_TRIANGLELIST, 2, v, sizeof(Vertex));
    IDirect3DDevice9Ex_EndScene(DEV);
    IDirect3DDevice9Ex_SetRenderTarget(DEV, 0, old_rt);
    if (old_rt)
        IDirect3DSurface9_Release(old_rt);
    if (bb)
        IDirect3DSurface9_Release(bb);
}

/* The paused game behind the menu: it shows while the menu slides in and out. */
static void draw_frozen(float o)
{
    const BYTE k = (BYTE)(255 - (255 - 0x80) * o); /* darkens to half as the menu opens */
    const float r = (float)g_bw - 0.5f, b = (float)g_bh - 0.5f, p[8] = {-0.5f, -0.5f, r, -0.5f, -0.5f, b, r, b};
    tex_quad_at(g_frozen, p, 0xFF000000u | (DWORD)k << 16 | (DWORD)k << 8 | k, 0, 1);
}

static void upper(char *dst, size_t cap, const char *s)
{
    size_t i = 0;
    for (; s[i] && i + 1 < cap; i++)
        dst[i] = (char)((s[i] >= 'a' && s[i] <= 'z') ? s[i] - 32 : s[i]);
    dst[i] = 0;
}

/* A box with a black outline (o canvas units thick). */
static void outlined(float x0, float y0, float x1, float y1, float o, DWORD fill)
{
    box(x0, y0, x1, y1, 0, C_INK);
    box(x0 + o, y0 + o, x1 - o, y1 - o, 0, fill);
}

/* The same leaning: the top edge `skew` units right of the bottom, the outline even all round. */
static void outlined_lean(float x0, float y0, float x1, float y1, float o, float skew, DWORD fill)
{
    float h = y1 - y0, s = h > 0 ? skew / h : 0; /* the slope: x moves s per unit up */
    box(x0, y0, x1, y1, skew, C_INK);
    box(x0 + o + s * o, y0 + o, x1 - o + s * o, y1 - o, s * (h - 2 * o), fill);
}

/* The signed-off Garage designs are drawn on a 1280x720 board spanning the whole 16:9 screen;
 * DX/DY/DW place their coordinates on the canvas (960 units tall, widened by canvas_left/right),
 * so the menu matches them at any aspect ratio. */
static float DX(float x) { return canvas_left() + x * (canvas_right() - canvas_left()) / 1280.0f; }
static float DW(float w) { return w * (canvas_right() - canvas_left()) / 1280.0f; }
#define DY(y) ((y) * (4.0f / 3.0f))

/* A straight stroke of even thickness t from (x0, y0) to (x1, y1), with square ends. */
static void stroke(float x0, float y0, float x1, float y1, float t, DWORD c)
{
    float dx = x1 - x0, dy = y1 - y0, l = sqrtf(dx * dx + dy * dy), nx, ny;
    if (l <= 0)
        return;
    dx /= l;
    dy /= l;
    x0 -= dx * t / 2; /* square caps: the corners meet cleanly */
    y0 -= dy * t / 2;
    x1 += dx * t / 2;
    y1 += dy * t / 2;
    nx = -dy * t / 2;
    ny = dx * t / 2;
    const float p[8] = {x0 + nx, y0 + ny, x1 + nx, y1 + ny, x1 - nx, y1 - ny, x0 - nx, y0 - ny};
    soft_shape(p, 4, 0, 0, 1, c);
}

/* A chevron (the pause page's arrows, small): its tip at (x, y), `h` tall, pointing right (dir 1) or left (-1). */
static void chevron(float x, float y, float h, int dir, float t, DWORD c)
{
    float back = x - (float)dir * h * 0.55f;
    stroke(back, y - h / 2, x, y, t, c);
    stroke(back, y + h / 2, x, y, t, c);
}

/* The same pointing down (dir 1) or up (-1): its tip at (x, y), `w` wide (a long page's more-rows marks). */
static void chevron_v(float x, float y, float w, int dir, float t, DWORD c)
{
    float back = y - (float)dir * w * 0.45f;
    stroke(x - w / 2, back, x, y, t, c);
    stroke(x + w / 2, back, x, y, t, c);
}

/* Text wrapped to `maxw` at spaces, from (x, y), `lh` apart; at most `lines` lines. */
static void text_wrapped(int font, float x, float y, float maxw, float lh, int lines, DWORD c, const char *s)
{
    char line[256];
    while (*s && lines-- > 0) {
        size_t n = 0, fit = 0;
        while (s[n] && n + 1 < sizeof line) { /* the longest run of words that fits */
            size_t m = n;
            while (s[m] && s[m] != ' ' && m + 1 < sizeof line)
                m++;
            memcpy(line, s, m);
            line[m] = 0;
            if (fit && text_width(font, line) > maxw)
                break;
            fit = n = m;
            if (s[n] == ' ')
                n++;
            else
                break;
        }
        if (!fit) /* one word wider than the line: as it is */
            fit = strcspn(s, " ");
        memcpy(line, s, fit);
        line[fit] = 0;
        text(font, x, y, 0, c, line);
        s += fit;
        while (*s == ' ')
            s++;
        y += lh;
    }
}

/* The pages themselves are further down, after the other menus they share their look with. */
static void draw_menu(void);
static void draw_picture(void);

/* ------------------------------------------------------------------ the loop */

static void freeze_frame(void)
{
    IDirect3DSurface9 *bb = NULL, *dst = NULL;
    if (g_frozen) {
        IDirect3DTexture9_Release(g_frozen);
        g_frozen = NULL;
    }
    /* half size: soft behind the menu as it opens, and sharp enough for its picture of the game (draw_picture) */
    if (FAILED(IDirect3DDevice9Ex_CreateTexture(DEV, g_bw / 2 ? g_bw / 2 : 1, g_bh / 2 ? g_bh / 2 : 1, 1,
                                                D3DUSAGE_RENDERTARGET, D3DFMT_X8R8G8B8, D3DPOOL_DEFAULT, &g_frozen,
                                                NULL)))
        return;
    IDirect3DDevice9Ex_GetBackBuffer(DEV, 0, 0, D3DBACKBUFFER_TYPE_MONO, &bb);
    IDirect3DTexture9_GetSurfaceLevel(g_frozen, 0, &dst);
    if (bb && dst)
        IDirect3DDevice9Ex_StretchRect(DEV, bb, NULL, dst, NULL, D3DTEXF_LINEAR);
    if (dst)
        IDirect3DSurface9_Release(dst);
    if (bb)
        IDirect3DSurface9_Release(bb);
}

static void draw_rejet_hud(void);

static void run_menu(void)
{
    const double asked = now_ms();
    int shown = 0;
    g_menu_fit = 1; /* its 16:9 canvas, from the next ready() */
    sync_from_settings();
    freeze_frame();
    g_depth = 0;
    g_closing = 0;
    g_sel[PAGE_MAIN] = 0;
    g_t_open = now_ms();
    open_page(PAGE_MAIN, 1);
    EnterCriticalSection(&g_event_lock);
    g_nevents = 0;
    LeaveCriticalSection(&g_event_lock);
    for (DWORD p = 0; p < 4; p++) { /* the buttons that opened it don't count */
        int dir;
        g_pad_prev[p] = pad_buttons(p, &dir);
        g_pad_dir_prev[p] = dir;
        g_repeat_at[p] = GetTickCount64() + 400;
    }
    InterlockedExchange(&g_open, 1);
    xpp_rumble_refresh(); /* the motors stop while it's open */
    for (;;) {
        IDirect3DStateBlock9 *saved = NULL;
        poll_pads();
        for (;;) {
            int ev;
            char ch;
            EnterCriticalSection(&g_event_lock);
            if (!g_nevents) {
                LeaveCriticalSection(&g_event_lock);
                break;
            }
            ev = g_events[0].type;
            ch = g_events[0].ch;
            memmove(g_events, g_events + 1, sizeof g_events[0] * (size_t)--g_nevents);
            LeaveCriticalSection(&g_event_lock);
            handle(ev, ch);
        }
        if (g_closing && progress(g_t_close, 120) >= 1)
            break;
        ready();
        /* the frozen frame is drawn outside flush's state save: keep the game's states (Z, cull,
         * blend, shaders) or it renders see-through after the menu closes */
        if (FAILED(IDirect3DDevice9Ex_CreateStateBlock(DEV, D3DSBT_ALL, &saved)))
            saved = NULL;
        draw_frozen(openness());
        if (g_dbg_hudtest) /* the HUD test's state over the paused game, so each can be seen while picking it */
            draw_rejet_hud();
        draw_menu();
        draw_toasts();
        flush();
        draw_picture();
        if (saved) {
            IDirect3DStateBlock9_Apply(saved);
            IDirect3DStateBlock9_Release(saved);
        }
        st_forget();
        { /* 60 frames a second, like the game: a plain Sleep(15) plus the wait for the display
           * missed every other refresh (30 fps) */
            static LARGE_INTEGER freq, next;
            LARGE_INTEGER now;
            if (!freq.QuadPart)
                QueryPerformanceFrequency(&freq);
            QueryPerformanceCounter(&now);
            if (!next.QuadPart || now.QuadPart - next.QuadPart > freq.QuadPart / 10)
                next = now; /* the first frame, or after a stall: start again */
            next.QuadPart += freq.QuadPart / 60;
            while (QueryPerformanceCounter(&now), now.QuadPart < next.QuadPart)
                if (next.QuadPart - now.QuadPart > freq.QuadPart / 500) /* more than 2 ms left */
                    Sleep(1);
        }
        g_host.present();
        if (!shown++)
            log_printf("menu: opened, on screen after %.0f ms\n", now_ms() - asked);
    }
    g_text_focus = 0;
    if (g_frozen) {
        IDirect3DTexture9_Release(g_frozen);
        g_frozen = NULL;
    }
    gr_preview_release();
    g_menu_fit = 0;
    InterlockedExchange(&g_open, 0);
    xpp_rumble_refresh(); /* and start again as the game asks */
    InterlockedExchange(&g_swallow, 1);
    log_printf("menu: closed\n");
}

/* Start-up splash. The game's window stays black for about 6.5 s (frames 0 to ~390) while it
 * boots, before its first logo. The ReJet logo covers that on the title menu's band, moving so it
 * doesn't look frozen, and fades into the game's first picture: the game counts as started once it has
 * drawn something on 10 frames in a row (shown at least 1.5 s; at most 30 s). The welcome
 * message waits for the splash to end. */
static double g_splash_start = -1.0, g_splash_end;
static int g_splash_done, g_drawn_frames;
static char g_start_notice[96]; /* menu_start_notice: after the welcome message */

void menu_start_notice(const char *text)
{
    snprintf(g_start_notice, sizeof g_start_notice, "%s", text);
}

static void splash_picture(double t, float from, float to, float detail, float back);
#define SPLASH_OUT_MS 450

static void draw_splash(unsigned long frame_draws)
{
    double t = now_ms();
    float from = 0, to, detail, back = 1, saved = g_fade;
    if (g_splash_done)
        return;
    if (g_splash_start < 0)
        g_splash_start = t;
    if (!g_splash_end) {
        g_drawn_frames = frame_draws ? g_drawn_frames + 1 : 0;
        if ((g_drawn_frames >= 10 && t - g_splash_start > 1800) || t - g_splash_start > 30000)
            g_splash_end = t;
    }
    /* the band wipes in from the left, then the logo fades up on it; at the end the logo fades, and the band wipes away the
     * same way while the teal clears. The band itself never moves: sliding it looked like a slide show (the user). */
    to = ease_out(progress(g_splash_start, 260));
    detail = ease_out(progress(g_splash_start + 200, 180));
    if (g_splash_end) {
        const float w = progress(g_splash_end + 110, 240);
        detail *= 1 - progress(g_splash_end, 140);
        from = w * w * (3 - 2 * w);
        back = 1 - progress(g_splash_end + 210, SPLASH_OUT_MS - 210);
        if (progress(g_splash_end, SPLASH_OUT_MS) >= 1) {
            g_splash_done = 1;
            if (g_settings.title_menu && *(const int *)(UINT_PTR)GA(0x258818) == 1)
                ; /* ReJet's title menu (English) says how to open the menu itself */
            else if (pad_connected())
                menu_toast_for(8000, "ReJet %s   -   Menu:  [Back]   or   F1", REJET_VERSION);
            else
                menu_toast_for(8000, "ReJet %s   -   Menu:  F1   (or Back on a controller)", REJET_VERSION);
            if (g_start_notice[0])
                menu_toast_for(8000, "%s", g_start_notice);
            return;
        }
    }
    splash_picture(t, from, to, detail, back);
    g_fade = saved;
}

/* Text with a thin dark outline and a soft offset shadow, like the game's HUD lettering. The outline is the text drawn
 * in ink at 12 points around a circle: with only 4 (up, down, left, right) its diagonals came out notched. */
static void outlined_text(int font, float x, float y, int align, DWORD c, const char *s)
{
    enum { N = 12 };
    text(font, x + 3, y + 3, align, 0x90000000u, s);
    for (int i = 0; i < N; i++) {
        float a = 6.2831853f * (float)i / N;
        text(font, x + 1.5f * cosf(a), y + 1.5f * sinf(a), align, C_INK, s);
    }
    text(font, x, y, align, c, s);
}

/* A colon in the HUD digits' style (two outlined squares as thick as their strokes, on their ink: rows 0.34..0.95), for a
 * number h tall at x, y; returns its width. */
static float hud_colon_width(float h)
{
    return h * (0.125f + 2 * 0.062f + 0.06f);
}

static float hud_colon(float x, float y, float h, DWORD c)
{
    float d = h * 0.125f, o = h * 0.062f, w = d + 2 * o; /* the digits' stroke and outline */
    for (int i = 0; i < 2; i++) {
        float cy = y + h * (i ? 0.82f : 0.48f);
        soft_box(x, cy - d / 2 - o, x + w, cy + d / 2 + o, 0xFF000000u);
        soft_box(x + o, cy - d / 2, x + o + d, cy + d / 2, c);
    }
    return hud_colon_width(h);
}

/* The race timer: minutes and seconds large, hundredths small and raised as the game's, centred on cx, fixed-width
 * digits so the ticking hundredths don't shift it. Returns its width. */
static float draw_race_timer_at(float t, DWORD colour, float cx, float y, float bh, int draw)
{
    char mm[8], ss[8], hh[8];
    float sh = bh * 32.0f / 52.0f, w, x, ys = y + 0.34f * (bh - sh); /* small: top-aligned */
    unsigned whole = (unsigned)t, hund = (unsigned)((t - (float)whole) * 100.0f);
    snprintf(mm, sizeof mm, "%02u", whole / 60 % 100);
    snprintf(ss, sizeof ss, "%02u", whole % 60);
    snprintf(hh, sizeof hh, "%02u", hund % 100);
    w = hud_number_fixed(mm, 0, 0, bh, 0, 0) + hud_number_fixed(ss, 0, 0, bh, 0, 0) + hud_number_fixed(hh, 0, 0, sh, 0, 0) +
        2 * bh * 0.06f + hud_colon_width(bh) + hud_colon_width(sh);
    if (!draw)
        return w;
    x = cx - w / 2;
    x += hud_number_fixed(mm, x, y, bh, colour, 1) + bh * 0.06f;
    x += hud_colon(x, y, bh, colour);
    x += hud_number_fixed(ss, x, y, bh, colour, 1) + bh * 0.06f;
    x += hud_colon(x, ys, sh, colour);
    hud_number_fixed(hh, x, ys, sh, colour, 1); /* raised to the big digits' top, as the game's */
    return w;
}

static float draw_race_timer(float t, DWORD colour, float cx, float y)
{
    return draw_race_timer_at(t, colour, cx, y, 52, 1);
}

/* ------------------------------------------------------------------ the ReJet HUD (HUD: ReJet; the "Velocity" design)
 *
 * The merged direction of the HUD vision board (docs/HUD.md): the game's own kit (black strips with bar marks,
 * keylined digits, tiles, Bahnschrift) in a layout where everything leans into the direction of travel. Colour has a
 * job: yellow is the player's (health, paint, boost), cyan is movement and progress (speed, tags), red only danger,
 * pink only while boosting. Things move only when something changes. Placed on the 1280x720 board: DX for anchors,
 * VS for sizes (even on both axes). */
#define VS(v) ((v) * (4.0f / 3.0f))
#define V_IVORY 0xFFFFFDF3u
#define V_YELLOW 0xFFFFC21Au
#define V_YELLOW_HI 0xFFFFD34Du
#define V_CYAN 0xFF32D5D9u
#define V_RED 0xFFF34B45u
#define V_RED_HI 0xFFFF7A72u
#define V_PINK 0xFFFF2D8Au
#define V_TRACK 0xFF3A3D40u
#define V_SLOPE 0.6f /* the lean: a parallelogram's top shifts right by this much of its height */

/* A parallelogram whose bottom edge runs x0..x1 at y1, leaning right by `slope` of its height. Its edges fade over a
 * pixel, half of it inside, so a narrow one keeps its width. */
static void pgram(float x0, float y0, float x1, float y1, float slope, DWORD c)
{
    const float lean = (y1 - y0) * slope, in = 0.5f / g_scale;
    const float p[8] = {x0 + in, y1, x0 + in + lean, y0, x1 - in + lean, y0, x1 - in, y1};
    if (x1 - x0 > 2 * in && y1 > y0)
        soft_shape(p, 4, 0, 0, 1, c);
}

/* The same with an ink frame `p` thick around it (the frame's bottom shifts left to stay even). */
static void pgram_framed(float x0, float y0, float x1, float y1, float slope, float p, DWORD c)
{
    pgram(x0 - p - p * slope, y0 - p, x1 + p - p * slope, y1 + p, slope, C_INK);
    pgram(x0, y0, x1, y1, slope, c);
}

/* The black strip of the Garage and the ReJet menu, with its bar marks at the left; returns where its content starts. */
static float vstrip(float x0, float y0, float x1, float h)
{
    float m = h * 0.22f, bw = h * 0.09f;
    pgram(x0, y0, x1, y0 + h, 0.25f, C_INK);
    for (int i = 0; i < 3; i++) {
        float bx = x0 + h * 0.3f + i * bw * 2.2f;
        pgram(bx, y0 + m, bx + bw, y0 + h - m, 0.25f, V_IVORY);
    }
    return x0 + h * 0.3f + 3 * bw * 2.2f + h * 0.2f;
}

/* Velocity 2.0's strip (the user, 2026-12-30): plain black, with one thin yellow line along its foot where it's a heading. */
static void vplate(float x0, float y0, float x1, float h, int line)
{
    pgram(x0, y0, x1, y0 + h, 0.25f, C_INK);
    if (line)
        pgram(x0, y0 + h - VS(2), x1, y0 + h, 0.25f, V_YELLOW);
}

/* The menus' lettering, further down: the HUD's headings and labels. */
static float letters_wide(const char *s);
static float letters_height(const char *s, float w, float h);
static float letters(const char *s, float x, float cy, float w, float h, DWORD c);
static int area_icon(int stage);

/* A slash between two numbers in the digits' style, for a number h tall at y; returns its width. */
static float vslash(float x, float y, float h, DWORD c)
{
    float w = h * 0.5f;
    stroke(x + w * 0.8f, y + h * 0.37f, x + w * 0.2f, y + h * 0.92f, h * 0.22f, 0xFF1A1A1Au);
    stroke(x + w * 0.8f, y + h * 0.37f, x + w * 0.2f, y + h * 0.92f, h * 0.1f, c);
    return w;
}

/* One boost arrow (a chevron) at x, y, w x h: ink outline, a dark body, the fill (0..1) from the left. */
static void varrow(float x, float y, float w, float h, float fill)
{
    /* the chevron as two convex halves: top (0,0) (.55,0) (1,.5) (.45,.5), bottom (.45,.5) (1,.5) (.55,1) (0,1) */
    static const float hx[2][4] = {{0, 0.55f, 1, 0.45f}, {0.45f, 1, 0.55f, 0}};
    static const float hy[2][4] = {{0, 0, 0.5f, 0.5f}, {0.5f, 0.5f, 1, 1}};
    float o = VS(2.2f);
    int full = fill >= 1;
    /* full: bright yellow with a light top half, so a ready boost reads at a glance; filling: a dull ochre */
    DWORD lit = full ? V_YELLOW : 0xFF9A7622u, top = full ? 0xFFFFE680u : lit;
    for (int pass = 0; pass < 3; pass++) {
        for (int half = 0; half < 2; half++) {
            float px[4], py[4], cx[5], cy[5];
            int n;
            for (int i = 0; i < 4; i++) {
                if (pass == 0) { /* the outline: the shape grown by o */
                    px[i] = x - o + hx[half][i] * (w + 2 * o);
                    py[i] = y - o + hy[half][i] * (h + 2 * o);
                }
                else {
                    px[i] = x + hx[half][i] * w;
                    py[i] = y + hy[half][i] * h;
                }
            }
            if (pass == 2) {
                if (fill <= 0)
                    continue;
                n = hudkit_clip_x(px, py, 4, x + w * fill, cx, cy);
            }
            else {
                memcpy(cx, px, sizeof px);
                memcpy(cy, py, sizeof py);
                n = 4;
            }
            float shape[10];
            for (int i = 0; i < n; i++)
                shape[2 * i] = cx[i], shape[2 * i + 1] = cy[i];
            if (n >= 3)
                soft_shape(shape, n, 0, 0, 1, pass == 0 ? C_INK : pass == 1 ? 0xFF555B5Eu : half == 0 ? top : lit);
        }
    }
}

typedef struct {
    HudTrail trail;
    HudCombo combo;
    double last_ms, boost_ms, ready_ms, mult_ms;
    int boosting, ready, mult;
    float away; /* 0..1: the area and objective strips slid out of the way of a talk box (the DJ's call) */
    double item_ms; /* the item slot's spin ended (its tile kicks) */
    int item_spin;  /* it was spinning last frame */
    double tag_ms, lap_ms; /* a tag was finished (its tile blinks), a lap begun (its marker pops) */
    int tags, tags_of, lap;
} VelState;
#define VEL_INIT {{0, -1, 0, 0}, {0}, 0, -1e9, -1e9, -1e9, 0, 0, 0, 0, -1e9, 0, -1e9, -1e9, 0, 0, 0}
/* Each player's HUD animations (split screen draws one HUD per player). */
static VelState g_vels[HUD_PLAYERS] = {VEL_INIT, VEL_INIT, VEL_INIT, VEL_INIT};
static VelState *g_velp = &g_vels[0];
#define g_vel (*g_velp)
static int g_split_hud; /* drawing one player's HUD in split screen: compact, no area, objective or shared timer */
static int g_hud_sized; /* drawing the single-player HUD at a HUD size other than 100%, over the whole screen */

/* The item slot's icons by the game's item number (0 boost, 1-9 the pickups, 10 Ball Hog's ball), as ReJet's
 * pictograms, so the game's slot isn't needed under the ReJet HUD. Matched in play against
 * the Classic HUD (2026-12-14): 2 bolt, 3 skull, 4 one bomb, 5 two, 6 three, 7 the test tube, 8 a can with "x1"; 9 a can with "x20" and 10 the ball (2026-12-31). 0 is
 * boost ready (the game's slot draws it in versus as a can with "x20"; the user, 2026-12-14): ReJet shows it with the
 * arrows and BOOST READY, so it gets no tile outside the spin. 1 is still unseen: ReJet's "!" stands in. 11 too, and stays the game's. The slot's
 * constructor (FUN_0010A320) gives each its sprite: 0x41 0x3E 0x3F 0x40 0x42 0x43 0x44 0x3D 0x45 0x46 0x3B 0x47. */
static const int ITEM_PICT[12] = {SPR_PICT_CANX20, SPR_PICT_ALERT, SPR_PICT_BOLT, SPR_PICT_SKULL, SPR_PICT_BOMB1, SPR_PICT_BOMB2, SPR_PICT_BOMB3,
                                  SPR_PICT_TUBE, SPR_PICT_CANX1, SPR_PICT_CANX20, SPR_PICT_BALL, -1};

int hud_item_drawn(int item)
{
    return item >= 0 && item < 12 && ITEM_PICT[item] >= 0;
}

/* ST, ND, RD and TH in their one sprite: each word's ink across it (0..1), found from the gaps between them. */
static float g_ord_l[4], g_ord_r[4];
static int g_ords;
static void ord_bounds(void)
{
    const DWORD *px = g_spr[SPR_WORD_ORD].px;
    UINT w = g_spr[SPR_WORD_ORD].w, h = g_spr[SPR_WORD_ORD].h;
    int n = 0, in = 0;
    if (g_ords || !px || !w)
        return;
    for (UINT x = 0; x <= w && n < 4; x++) {
        int ink = 0;
        for (UINT y = 0; x < w && y < h && !ink; y++)
            ink = px[y * w + x] >> 24 > 64;
        if (ink && !in)
            g_ord_l[n] = (float)x / (float)w;
        if (!ink && in)
            g_ord_r[n++] = (float)x / (float)w;
        in = ink;
    }
    if (n < 4) /* not four words: equal quarters */
        for (int k = 0; k < 4; k++)
            g_ord_l[k] = k / 4.0f, g_ord_r[k] = (k + 1) / 4.0f;
    g_ords = 1;
}

/* Races (the ReJet HUD, top left where the score is otherwise): the position, large, in yellow with its suffix, and under
 * it the lap on a black strip with one pip per lap (the user, 2026-12-14). Returns the bottom of what it drew. */
static float draw_race_place(HudValues v, float L, float T)
{
    float y = T;
    if (v.race_place > 0) {
        char s[8];
        int k = hudkit_ordinal(v.race_place);
        float h = VS(48), x = L, sh = h * WORD_ORD;
        ord_bounds();
        snprintf(s, sizeof s, "%d", v.race_place);
        x += hud_number(s, x, y, h, V_YELLOW) + VS(4);
        sprite_part(SPR_WORD_ORD, x, y + h * 0.95f - sh * 0.964f, sh, g_ord_l[k], g_ord_r[k], V_IVORY);
        y += h + VS(8);
    }
    if (v.race_lap >= 0 && v.race_laps > 0) {
        char a[8], b[8];
        float h = VS(26), dh = VS(22), sh = VS(16), cap = VS(11), x = L + VS(13), w;
        float pop = 1 - ease_out(progress(g_vel.lap_ms, 260));
        if (v.race_lap != g_vel.lap) {
            if (v.race_lap == g_vel.lap + 1 && g_vel.lap > 0)
                g_vel.lap_ms = now_ms(), pop = 1;
            g_vel.lap = v.race_lap;
        }
        snprintf(a, sizeof a, "%d", v.race_lap);
        snprintf(b, sizeof b, "%d", v.race_laps);
        w = letters_wide("LAP") * cap + VS(8) + hud_number_width(a, dh) + VS(4) + sh * 0.5f + hud_number_width(b, sh);
        vplate(L, y, L + w + VS(30), h, 0);
        x += letters("LAP", x, y + h / 2, VS(200), cap, V_IVORY) + VS(8);
        x += hud_number(a, x, y + h / 2 - dh * 0.645f + VS(1), dh, V_IVORY) + VS(4);
        x += vslash(x, y + h / 2 - sh * 0.645f + VS(4), sh, V_IVORY);
        hud_number(b, x, y + h / 2 - sh * 0.645f + VS(4), sh, V_IVORY);
        y += h + VS(6);
        for (int i = 0; i < v.race_laps && i < 9; i++) { /* one pip per lap, lit up to this one (cyan: progress); a new one pops */
            float grow = i == v.race_lap - 1 ? VS(3) * pop : 0, px = L + VS(4) + i * VS(30);
            pgram(px - grow, y - grow, px + VS(26) + grow, y + VS(6) + grow, V_SLOPE,
                  i < v.race_lap ? mix(V_CYAN, 0xFFFFFFFFu, grow / VS(3)) : V_TRACK);
        }
        y += VS(6) + VS(10);
    }
    if (g_split_hud && v.race_time >= 0) { /* split screen: the race time in each half, on a strip under the lap (the top
                                            * centre is where the halves meet; user, 2026-12-14) */
        float h = VS(26), dh = VS(22), x, w = draw_race_timer_at(v.race_time, V_IVORY, 0, 0, dh, 0);
        x = L + VS(13);
        vplate(L, y, L + w + VS(24), h, 0);
        draw_race_timer_at(v.race_time, V_IVORY, x + w / 2, y + h / 2 - dh * 0.645f + VS(1), dh, 1); /* as LAP's */
        y += h + VS(10);
    }
    return y;
}

static void draw_velocity_hud(HudValues v)
{
    double now = now_ms();
    float dt = g_vel.last_ms > 0 ? (float)((now - g_vel.last_ms) / 1000.0) : 0;
    float L = DX(32), R = DX(1280 - 32), T = DY(26), B = DY(720 - 30);
    if (g_split_hud) /* this player's viewport: its own top and bottom, clear of the game's counts across the middle */
        T = canvas_top() + DY(g_view_y0 > 0 ? 34 : 20), B = canvas_bottom() - DY(24);
    else if (g_hud_sized) /* HUD size: the screen's own top and bottom, with the margins scaled */
        T = canvas_top() + DY(26), B = canvas_bottom() - DY(30);
    int boosting = v.show_speed && d3d_boosting(); /* the game is drawing its boost effect: really boosting, not just fast */
    g_vel.last_ms = now;
    if (dt > 0.1f)
        dt = 0.1f;
    if (boosting && !g_vel.boosting) {
        g_vel.boost_ms = now;
        log_printf("hud: velocity: boost (cans %d of %d)\n", v.cans, v.cans_max);
    }
    g_vel.boosting = boosting;
    g_fade = 1;
    g_italic = 0;

    int racing = v.race_place > 0 || v.race_lap >= 0;
    float combo_y = T + VS(50); /* the combo strip's top: under the score, or under the race's position and lap */
    if (racing)
        combo_y = draw_race_place(v, L, T) + VS(4);
    else if (v.show_health && v.score >= 0) { /* the score: ivory keylined digits, yellow PTS */
        char s[16];
        float x = L, h = VS(40);
        hudkit_group_digits(v.score, g_settings.language, s, sizeof s);
        x += hud_number(s, x, T, h, V_IVORY) + VS(5);
        hud_word(SPR_WORD_PTS, WORD_PTS, x, T, h, V_YELLOW);
    }

    { /* the combo strip: points x multiplier (the multiplier as big as the points), then the combo's total; it slides
       * in from the left on the game's own timing. Under it, "N TRICKS / name" in the menu's slanted lettering. */
        float y = combo_y, h = VS(30), dh = VS(25);
        if (v.trick_mult != g_vel.mult) {
            if (v.trick_mult > g_vel.mult && v.trick_mult > 1)
                g_vel.mult_ms = now;
            g_vel.mult = v.trick_mult;
        }
        hudkit_combo_update(&g_vel.combo, v.combo_fade, v.combo_slide, v.trick_points, v.trick_mult, v.combo_tricks,
                            v.trick_total, now);
        if (g_vel.combo.fade > 0) {
            const HudCombo *c = &g_vel.combo;
            char p[16], m[16], t[16];
            float slide = DW(420) * (1 - c->slide), x0 = L - slide, cx = x0 + VS(14), wp, wm, wt, w, ty = y + h / 2 - dh * 0.645f - VS(1);
            float accent = 1 + 0.25f * (1 - ease_out(progress(g_vel.mult_ms, 160))); /* a new multiplier: a short kick */
            float tf = c->swap;
            hudkit_group_digits(c->points, g_settings.language, p, sizeof p);
            snprintf(m, sizeof m, "x%d", c->mult);
            hudkit_group_digits(c->total, g_settings.language, t, sizeof t);
            wp = hud_number_width(p, dh);
            wm = hud_number_width(m, dh);
            wt = hud_number_width(t, dh) + VS(6) + sprite_width(SPR_WORD_PTS, dh * WORD_PTS);
            w = wp + VS(9) + wm;
            if (tf > 0 && wt > w)
                w = wt;
            g_fade = c->fade;
            vplate(x0, y, x0 + w + VS(30), h, 1);
            if (tf < 1) {
                g_fade = c->fade * (1 - tf);
                hud_number(p, cx, ty, dh, V_YELLOW);
                hud_number(m, cx + wp + VS(9) - wm * (accent - 1) * 0.5f, ty - dh * (accent - 1) * 0.5f, dh * accent,
                           V_CYAN);
            }
            if (tf > 0) {
                float x = cx;
                g_fade = c->fade * tf;
                x += hud_number(t, x, ty, dh, V_YELLOW) + VS(6);
                hud_word(SPR_WORD_PTS, WORD_PTS, x, ty, dh, V_YELLOW);
            }
            g_fade = 1;
        }
        { /* the line under it */
            char line[96] = "";
            float fade = 0, slide = 1;
            if (v.tricks_fade > 0 && v.tricks > 0) {
                snprintf(line, sizeof line, "%d TRICKS", v.tricks);
                fade = v.tricks_fade;
                slide = v.tricks_slide;
            }
            if (v.trick[0] && v.trick_fade > 0) {
                size_t n = strlen(line);
                snprintf(line + n, sizeof line - n, "%s%s", n ? "  /  " : "", v.trick);
                if (v.trick_fade > fade)
                    fade = v.trick_fade;
                slide = v.trick_slide > slide ? slide : v.trick_slide;
            }
            if (line[0] && fade > 0) {
                g_fade = fade;
                g_italic = 0.18f;
                outlined_text(FONT_ITEM, L + VS(6) - DW(160) * (1 - slide), y + h + VS(6), 0, V_IVORY, line);
                g_italic = 0;
                g_fade = 1;
            }
        }
    }

    if (v.show_health) { /* health: a slanted bar in an ink frame, as long as this character's maximum, in tenths; a hit
                          * flashes it and leaves a white trail that drains; under a quarter it turns red */
        float hm = v.health_max < 0.3f ? 0.3f : v.health_max > 1 ? 1 : v.health_max;
        float hf = v.health / hm, h = VS(17), y0 = T + VS(4), y1 = y0 + h;
        float x1 = R - h * V_SLOPE, x0 = x1 - VS(330) * hm, w = x1 - x0, xf, xt;
        int low = hf < 0.25f;
        hf = hf < 0 ? 0 : hf > 1 ? 1 : hf;
        hudkit_trail_update(&g_vel.trail, hf, dt);
        xf = x0 + w * hf;
        xt = x0 + w * (g_vel.trail.trail > 1 ? 1 : g_vel.trail.trail);
        pgram_framed(x0, y0, x1, y1, V_SLOPE, VS(3), V_TRACK);
        if (xt > xf)
            pgram(xf, y0, xt, y1, V_SLOPE, with_alpha(0xFFFFFFFFu, 0.85f));
        if (hf > 0) {
            DWORD base = low ? V_RED : V_YELLOW, hi = low ? V_RED_HI : V_YELLOW_HI;
            float fl = g_vel.trail.flash;
            pgram(x0, y0, xf, y1, V_SLOPE, mix(base, 0xFFFFFFFFu, fl));
            pgram(x0 + h * 0.6f * V_SLOPE, y0, xf + h * 0.6f * V_SLOPE, y0 + h * 0.4f, V_SLOPE, mix(hi, 0xFFFFFFFFu, fl));
        }
        for (int i = 1; i < 10; i++) { /* tenths */
            float tx = x0 + w * (float)i / 10;
            pgram(tx - VS(1), y0, tx + VS(1), y1, V_SLOPE, 0x66000000u);
        }
    }

    if (v.show_cans) { /* paint: the can tile, the count over this character's cap, one arrow per boost the cap allows
                        * (a boost costs 10 cans), each filling as its cans come in; BOOST READY from 10 cans */
        char c[16], m[16];
        int n = hudkit_boost_arrows(v.cans_max), ready = v.cans >= 10;
        /* 85% of the first design, hung just under the health bar (its bottom: T + VS(4) + VS(17), then its frame) */
        float y = T + VS(28), tile = VS(34), dh = VS(31), sh = VS(17), aw = VS(13), ah = VS(22), gap = VS(3.5f);
        float wa = n * aw + (n - 1) * gap, wc, wm, x;
        snprintf(c, sizeof c, "%d", v.cans);
        snprintf(m, sizeof m, "%d", v.cans_max);
        wc = hud_number_width(c, dh);
        wm = sh * 0.5f + hud_number_width(m, sh);
        x = R - wa - VS(10) - wm - VS(3.5f) - wc - VS(7) - tile;
        sprite(SPR_TILE, x, y, tile, C_WHITE);
        sprite(SPR_PICT_SPRAY, x, y, tile, C_WHITE);
        x += tile + VS(7);
        x += hud_number(c, x, y + tile / 2 - dh * 0.645f, dh, v.cans > 0 ? V_IVORY : V_RED) + VS(3.5f);
        x += vslash(x, y + tile / 2 - sh * 0.1f - sh * 0.645f + sh * 0.3f, sh, V_IVORY);
        x += hud_number(m, x, y + tile / 2 - sh * 0.1f - sh * 0.645f + sh * 0.3f, sh, V_IVORY) + VS(10);
        for (int i = 0; i < n; i++)
            varrow(x + i * (aw + gap), y + (tile - ah) / 2, aw, ah, hudkit_arrow_fill(v.cans, i));
        if (ready && !g_vel.ready)
            g_vel.ready_ms = now;
        g_vel.ready = ready;
        float right = R - VS(2); /* the row under the arrows fills from the right: the item, then BOOST READY */
        if (v.item >= 0 && (v.item_spinning || (v.item > 0 && hud_item_drawn(v.item)))) { /* the game's item slot (a pickup; boost is the arrows):
                                                             * its icon on a tile, spinning through them as the game's
                                                             * does after a pickup, with a kick as it settles */
            float it = VS(38), ix = right - it, iy = y + tile + VS(5);
            if (!v.item_spinning && g_vel.item_spin)
                g_vel.item_ms = now;
            float kick = 1 + 0.2f * (1 - ease_out(progress(g_vel.item_ms, 180))), k = it * kick;
            g_fade = v.item_spinning ? 1 : clamp01(v.item_fade > 0 ? v.item_fade : 1);
            sprite(SPR_TILE, ix - (k - it) / 2, iy - (k - it) / 2, k, C_WHITE);
            sprite(ITEM_PICT[v.item], ix - (k - it) / 2, iy - (k - it) / 2, k, C_WHITE);
            g_fade = 1;
            right = ix - VS(8);
        }
        g_vel.item_spin = v.item >= 0 && v.item_spinning;
        if (ready) { /* a small plate under the arrows, only once a boost is ready (the user, 2026-12-13) */
            const char *word = "BOOST READY";
            float in = ease_back(progress(g_vel.ready_ms, 150)), ph = VS(15), cap = VS(8.5f);
            float px1 = right, py = y + tile + VS(5), px0 = px1 - letters_wide(word) * cap - VS(14) + (1 - in) * VS(24);
            float flash = 1 - progress(g_vel.ready_ms + 120, 320); /* once, as it settles */
            g_fade = clamp01(in);
            pgram_framed(px0, py, px1 - ph * 0.25f, py + ph, 0.25f, VS(1.6f), mix(V_YELLOW, 0xFFFFFFFFu, flash));
            letters(word, px0 + VS(7), py + ph / 2, VS(300), cap, C_INK);
            g_fade = 1;
        }
    }

    float above_tags = B - VS(38) - VS(14), away;
    /* a talk box (the DJ's call, with his face) sits bottom left: the area and objective strips slide out left while it
     * shows (0.2 s) and back after (the user, 2026-12-13) */
    g_vel.away += (v.talking ? 1 : -1) * dt / 0.2f;
    g_vel.away = clamp01(g_vel.away);
    away = ease_out(g_vel.away); /* 0..1; each strip goes by its own width (hudkit_slide_away) */
    if (v.show_cans && v.objective[0] && !g_split_hud) { /* bottom left, under the area name: the mission's objective, in the game's
                                          * own words (its centre banner, left out), on a thin strip with a yellow tab */
        float in = ease_out(clamp01(v.objective_age / 0.2f)), h = VS(20);
        float tw = text_width(FONT_SMALL, v.objective), tab = h * 0.45f;
        float y = B - VS(38) - VS(10) - h;
        float x0 = L - (1 - in) * DW(200) - hudkit_slide_away(L, canvas_left(), tab + VS(10) + tw + VS(14), VS(24), away);
        pgram(x0, y, x0 + tab + VS(10) + tw + VS(14), y + h, 0.25f, C_INK);
        pgram(x0, y, x0 + tab, y + h, 0.25f, V_YELLOW);
        g_italic = 0.18f;
        text(FONT_SMALL, x0 + tab + VS(10), y + (h - g_font_px[FONT_SMALL] / g_scale) / 2, 0, V_IVORY, v.objective);
        g_italic = 0;
        above_tags = y - VS(4);
    }

    if (v.show_cans && hudkit_area_strip_shown(v.stage, v.race_time) && !g_split_hud) { /* bottom left, above the tags (and the objective):
                                        * the area, on the black strip; large for two seconds on entering it, then
                                        * small. Only areas confirmed in play are named (hudkit.c); the others show
                                        * nothing */
        float big = v.stage_age < 2.0f ? 1 : v.stage_age < 2.3f ? 1 - ease_out((v.stage_age - 2.0f) / 0.3f) : 0;
        /* the strip that stays has the short name (the full one was in the intro) */
        const char *name = big > 0.5f ? hudkit_area_name(v.stage) : hudkit_area_short_name(v.stage);
        float in = ease_out(clamp01(v.stage_age / 0.15f)), h = VS(20) + VS(20) * big, most = VS(560);
        float cap = letters_height(name, most, VS(8.5f) + VS(10.5f) * big), tw = letters_wide(name) * cap;
        const int icon = area_icon(v.stage), has = icon != SPR_PICT_TAG; /* the Garage and the parks have no picture */
        float at = has ? VS(31) + VS(29) * big : VS(13) + VS(5) * big;
        float wide = at + tw + VS(13) + VS(3) * big, iz = VS(17) + VS(17) * big;
        float y = above_tags - h, x0 = L - (1 - in) * DW(200) - hudkit_slide_away(L, canvas_left(), wide, VS(24), away);
        pgram(x0, y, x0 + wide, y + h, 0.25f, C_INK);
        if (big > 0) /* the intro: its picture on a cyan tile, and the yellow line; both go as it shrinks */
            pgram(x0, y + h - VS(2.2f), x0 + wide, y + h, 0.25f, with_alpha(V_YELLOW, big));
        if (big > 0 && has) {
            pgram(x0 - VS(1.5f), y - VS(1), x0 + h + VS(3), y + h + VS(1), 0.25f, with_alpha(C_INK, big));
            pgram(x0 + VS(1), y + VS(1), x0 + h + VS(1), y + h - VS(1), 0.25f, with_alpha(V_CYAN, big));
        }
        if (has)
            sprite(icon, x0 + VS(17) + VS(9) * big - sprite_width(icon, iz) / 2, y + h / 2 - iz / 2, iz, mix(V_CYAN, C_INK, big));
        letters(name, x0 + at, y + h / 2 - VS(1) * big, most, cap, V_IVORY);
    }

    if (v.show_cans && v.tags_total > 0) { /* bottom left: the stage's tags, done (cyan) of total, on a cyan tile with
                                            * ReJet's tag marker (a ring over a stepped arrow); it kicks when a tag is
                                            * done. All done: the total turns cyan too */
        char d[12], t[12];
        float pop = 1 + 0.25f * v.tag_fade, tile = VS(38) * pop, dh = VS(34) * pop, sh = VS(20), y = B - tile, x = L;
        float ty = y + tile / 2 - sh * 0.645f + sh * 0.2f; /* the total's top */
        DWORD rest = v.tags_done >= v.tags_total ? V_CYAN : V_IVORY;
        if (v.tags_done > g_vel.tags && v.tags_total == g_vel.tags_of)
            g_vel.tag_ms = now;
        g_vel.tags = v.tags_done, g_vel.tags_of = v.tags_total;
        snprintf(d, sizeof d, "%d", v.tags_done);
        snprintf(t, sizeof t, "%d", v.tags_total);
        sprite(SPR_TILE_WHITE, x, y, tile, mix(V_CYAN, 0xFFFFFFFFu, 1 - progress(g_vel.tag_ms, 350))); /* the paint tile's shape; a blink when one is done */
        sprite(SPR_PICT_TAG, x, y, tile, C_WHITE);
        x += tile + VS(10);
        x += hud_number(d, x, y + tile / 2 - dh * 0.645f, dh, V_CYAN) + VS(3);
        x += vslash(x, ty, sh, rest);
        hud_number(t, x, ty, sh, rest); /* no word after it: the marker says what's counted (the user, 2026-12-13) */
    }

    if (v.show_speed) { /* bottom right: segments that grow taller like the game's wedge, cyan, pink with one bright sweep
                         * through them when a boost starts */
        enum { SEGS = 11 };
        float part, sw = VS(13), gap = VS(4), hmin = VS(10), hmax = VS(36);
        float sweep = boosting ? (float)fmod((now - g_vel.boost_ms) / 420.0, 1.0) : 1; /* loops while boosting */
        int lit = hudkit_speed_lit(v.speed, SEGS, &part);
        float x = R - SEGS * (sw + gap) + gap - hmax * 0.35f;
        for (int i = 0; i < SEGS; i++) {
            float h = hmin + (hmax - hmin) * (float)i / (SEGS - 1), x0 = x + i * (sw + gap);
            DWORD on = boosting ? V_PINK : V_CYAN, c = i < lit ? on : i == lit ? mix(V_TRACK, on, part) : V_TRACK;
            if (sweep < 1 && i < lit) { /* the sweep: a white band passing left to right */
                float d = fabsf((float)i / (SEGS - 1) - sweep * 1.3f + 0.15f) * 4;
                if (d < 1)
                    c = mix(c, 0xFFFFFFFFu, 1 - d);
            }
            pgram_framed(x0, B - h, x0 + sw, B, 0.35f, VS(2.5f), c);
        }
    }

    if (v.soul_fade > 0 && v.soul > 0) { /* a graffiti soul: "GET No. 07" on a yellow plate in the middle */
        char s[24];
        float ph = VS(40), pw;
        float cx = (DX(0) + DX(1280)) / 2, y = DY(250);
        if (g_hud_sized) /* the same place on the screen, whatever the HUD size */
            y = canvas_top() + (canvas_bottom() - canvas_top()) * (DY(250) / 960.0f);
        snprintf(s, sizeof s, "GET No. %02d", v.soul);
        pw = text_width(FONT_ITEM, s) + VS(40);
        g_fade = v.soul_fade;
        pgram_framed(cx - pw / 2, y, cx + pw / 2 - ph * 0.25f, y + ph, 0.25f, VS(3), V_YELLOW);
        g_italic = 0.18f;
        text(FONT_ITEM, cx, y + (ph - g_font_px[FONT_ITEM] / g_scale) / 2, 1, C_INK, s);
        g_italic = 0;
        g_fade = 1;
    }

    if (v.race_time >= 0 && !g_split_hud) { /* races only: a small RACE strip and the time, top centre */
        float cx = (DX(0) + DX(1280)) / 2, w = draw_race_timer(v.race_time, V_IVORY, cx + VS(44), T - VS(6));
        float sx1 = cx + VS(44) - w / 2 - VS(10), h = VS(22), y = T + VS(9), cap = VS(9.5f), sx0;
        const char *label;
        FlowStatus flow;
        flow_status(&flow);
        label = hudkit_timer_label(debugkit_mission_file(flow.mission));
        sx0 = sx1 - letters_wide(label) * cap - VS(24);
        vplate(sx0, y, sx1, h, 1);
        letters(label, sx0 + VS(15), y + h / 2 - VS(1), VS(200), cap, V_IVORY);
    }
}

/* The Refined HUD (HUD: Refined, the ReJet HUD before 2026-12-13; the Garage HUD board, docs/HUD.md), and the ReJet
 * HUD (draw_velocity_hud). Refined: the original's health bar, can
 * count and speed meter, redrawn cleanly at the screen's edges. Flat cel-shaded colour with a
 * light top and shaded bottom, thin dark outlines and soft shadows, close to the game's own
 * shapes. Only while the game draws its gameplay HUD. */
/* Split screen (the ReJet HUD, 2026-12-14, the user's sign-off): each player's HUD in their own viewport at 80% of the
 * single-player size (70% in a quarter of the screen, with three or four players), with their own values and animations; the race time once, top centre of the whole screen. */
static void draw_split_hud(HudValues first)
{
    unsigned long sw, sh, x, y, w, h, cx, cy, cw, ch;
    float scale = g_scale, ox = g_ox, oy = g_oy, race_time = first.race_time;
    int n = hud_players();
    d3d_viewport(&cx, &cy, &cw, &ch, &sw, &sh);
    { /* the race time can come from the shared tree drawn over the whole screen */
        HudValues sv;
        hud_values_for(HUD_PLAYERS, &sv);
        if (sv.race_time > race_time)
            race_time = sv.race_time;
    }
    for (int p = 0; p < n; p++) { /* the time first, so every player shows it */
        HudValues v;
        hud_values_for(p, &v);
        if (v.race_time > race_time)
            race_time = v.race_time;
    }
    for (int p = 0; p < n; p++) {
        HudValues v;
        float bx = (float)g_bw / (float)sw, by = (float)g_bh / (float)sh;
        if (!hud_values_for(p, &v) && !g_dbg_hudtest)
            continue;
        if (g_dbg_hudtest) /* the debug menu's HUD test, on every player's HUD */
            hudkit_test_state(&v, g_dbg_hudtest, (float)((now_ms() - g_dbg_hudtest_ms) / 1000.0));
        hud_player_viewport(p, &x, &y, &w, &h);
        if (!w || !h)
            continue;
        if (v.race_time < race_time) /* the race time is shared: the latest any tree shows (or the test's own) */
            v.race_time = race_time;
        g_view_on = 1;
        g_view_x0 = (float)x * bx, g_view_x1 = (float)(x + w) * bx;
        g_view_y0 = (float)y * by, g_view_y1 = (float)(y + h) * by;
        g_scale = scale * (h * 2 <= sh + 2 ? 0.7f : 0.8f) * (float)g_settings.hud_size / 100.0f;
        g_ox = g_view_x0;
        g_oy = g_view_y0;
        g_velp = &g_vels[p];
        g_split_hud = 1;
        draw_velocity_hud(v);
        g_split_hud = 0;
        g_view_on = 0;
        g_scale = scale, g_ox = ox, g_oy = oy;
    }
    g_velp = &g_vels[0];
}

/* The achievement banner: in play, on the right, in the objective strip's style (black, ivory italic text) with a cyan
 * trophy tab and a header saying what it is (the user, 2026-12-14: the corner toast went unnoticed in play). It slides
 * in from the right, holds, and slides back out; shown over any HUD style. */
#define ACH_BANNER_MS 5500
static CRITICAL_SECTION g_achb_lock;
static INIT_ONCE g_achb_once = INIT_ONCE_STATIC_INIT;
static char g_achb_name[128];
static ULONGLONG g_achb_at;
static int g_achb_icon = -1;

static BOOL CALLBACK achb_init(PINIT_ONCE o, PVOID p, PVOID *c)
{
    (void)o;
    (void)p;
    (void)c;
    InitializeCriticalSection(&g_achb_lock);
    return TRUE;
}

void menu_ach_banner(const char *name, int icon)
{
    InitOnceExecuteOnce(&g_achb_once, achb_init, NULL, NULL);
    EnterCriticalSection(&g_achb_lock);
    snprintf(g_achb_name, sizeof g_achb_name, "%s", name);
    g_achb_icon = icon;
    g_achb_at = GetTickCount64();
    LeaveCriticalSection(&g_achb_lock);
}

/* "Hold Start to skip" while a cutscene plays (cutscene.c), bottom right, with a cyan
 * bar along its foot that fills as Start is held. The Start icon with a controller, Enter (the keyboard's Start)
 * without one. */
static void draw_skip_prompt(void)
{
    const int button = g_settings.binds.pad[ACT_MAP], start = bind_icon(button); /* Start, wherever the player has put it */
    const char *name = pad_connected() ? bind_extra_name(button) : "Enter"; /* where it has no icon */
    float p = cutscene_skip_prompt(), h = 34, pad = 22, bh = 72, w, x0, x1, y0, x;
    int pad_icon = pad_connected() && start >= 0;
    if (p < 0 || (pad_connected() && button == PB_NONE)) /* nothing to hold */
        return;
    g_fade = 1;
    g_italic = 0;
    w = text_width(FONT_SMALL, "Hold") + 12 + (pad_icon ? button_width(start, h) : text_width(FONT_SMALL, name)) +
        12 + text_width(FONT_SMALL, "to skip") + pad * 2;
    x1 = canvas_right() - DW(40), x0 = x1 - w, y0 = canvas_bottom() - DY(40) - bh;
    box(x0, y0, x1, y0 + bh, 0, 0xD0111111u);
    box(x0, y0 + bh - 6, x0 + (x1 - x0) * (p > 1 ? 1 : p), y0 + bh, 0, V_CYAN);
    x = x0 + pad;
    text(FONT_SMALL, x, y0 + 21, 0, C_WHITE, "Hold");
    x += text_width(FONT_SMALL, "Hold") + 12;
    if (pad_icon)
        x += button_icon(start, x, y0 + 18, h) + 12;
    else {
        text(FONT_SMALL, x, y0 + 21, 0, V_CYAN, name);
        x += text_width(FONT_SMALL, name) + 12;
    }
    text(FONT_SMALL, x, y0 + 21, 0, C_WHITE, "to skip");
}

static double g_photo_t0; /* when photo mode opened (menu_frame) */
static void draw_photo_help(void);
static void draw_photo_panel(void);

static void draw_ach_banner(void)
{
    char name[128];
    int icon;
    float age, in, out, slide, h = VS(26), head = VS(15), tab, tw, hw, x1, x0, y, saved_t = g_tscale, saved_f = g_fade;
    const char *header = "ACHIEVEMENT UNLOCKED";
    InitOnceExecuteOnce(&g_achb_once, achb_init, NULL, NULL);
    EnterCriticalSection(&g_achb_lock);
    age = g_achb_at ? (float)(GetTickCount64() - g_achb_at) : -1;
    memcpy(name, g_achb_name, sizeof name);
    icon = g_achb_icon;
    LeaveCriticalSection(&g_achb_lock);
    if (age < 0 || age > ACH_BANNER_MS)
        return;
    in = ease_out(clamp01(age / 260.0f));
    out = ease_out(clamp01((age - (ACH_BANNER_MS - 300)) / 300.0f));
    slide = (1 - in) + out; /* 0 shown, 1 off the right edge */
    tab = h * 1.25f;
    g_tscale = g_font_cap[FONT_SMALL] > 0 ? VS(12) * g_scale / g_font_cap[FONT_SMALL] : 1;
    tw = text_width(FONT_SMALL, name);
    hw = letters_wide(header) * VS(7.2f);
    g_tscale = saved_t;
    x1 = DX(1280 - 32) + slide * (tab + tw + VS(60));
    x0 = x1 - tab - VS(12) - (tw > hw ? tw : hw) - VS(18);
    y = DY(440);
    g_fade = 1;
    /* the header on a small cyan strip, then the name on the black strip under it, the trophy on its cyan tab */
    pgram(x1 - hw - VS(20) - tab * 0.3f, y, x1 - tab * 0.3f, y + head, 0.25f, V_CYAN);
    letters(header, x1 - tab * 0.3f - VS(8) - hw, y + head / 2, VS(400), VS(7.2f), C_INK);
    y += head + VS(3);
    vplate(x0, y, x1, h, 1);
    pgram_framed(x1 - tab, y + VS(2), x1 - VS(1), y + h - VS(2), 0.25f, VS(2), V_CYAN);
    ach_icon_draw(icon, x1 - tab / 2 + h * 0.1f, y + h * 0.07f, h * 0.86f, C_INK);
    g_tscale = g_font_cap[FONT_SMALL] > 0 ? VS(12) * g_scale / g_font_cap[FONT_SMALL] : 1;
    g_italic = 0.18f;
    text(FONT_SMALL, x1 - tab - VS(12), y + h / 2 + VS(12) / 2 - g_font_base[FONT_SMALL] * g_tscale / g_scale, 2, V_IVORY,
         name);
    g_italic = 0;
    g_tscale = saved_t;
    g_fade = saved_f;
}

/* "Now playing", when a new song starts: the game's own, or one of the player's on ReJet Radio, 132 FM. Slides in under
 * the health and cans. It waits for the gameplay HUD and goes with it, so it never covers a cutscene or a loading screen. */
#define NOW_MS 6500
static double g_count_shown; /* when the countdown was last drawn */
static void draw_now_playing(void)
{
    static RadioNow now;
    static unsigned long shown;
    static double at;
    const float cap_t = 13, cap_a = 8.5f, cap_h = VS(7.2f), most = 430; /* cap_h: the headings, in the menus' lettering */
    float age, slide, h = VS(42), head = VS(15), tab = VS(38), tw, aw, hw, fw = 0, x1, x0, y, saved_t = g_tscale, saved_f = g_fade;
    const char *header = "NOW PLAYING";
    HudValues v;
    radio_now(&now);
    if (now.seq && now.artist[0])
        snprintf(g_now_text, sizeof g_now_text, "%s, %s", now.title, now.artist);
    else if (now.seq)
        snprintf(g_now_text, sizeof g_now_text, "%s", now.title);
    {
        static double hud_since; /* the HUD flickers on for a moment before some cutscenes and loading screens */
        if (!hud_values(&v) || !(v.show_health || v.show_cans || v.show_speed) || /* cutscenes hide its parts */
            (g_count_shown > 0 && now_ms() - g_count_shown < 250)) {              /* the countdown's strip runs under it */
            hud_since = 0;
            if (at > 0 && now_ms() - at < NOW_MS / 2) /* cut off before it could be read: again when the HUD is back */
                shown = 0;
            at = 0;
        }
        else if (hud_since <= 0)
            hud_since = now_ms();
        if (now.seq != shown && hud_since > 0 && now_ms() - hud_since > 700) {
            shown = now.seq;
            at = now_ms();
        }
    }
    age = at > 0 ? (float)(now_ms() - at) : -1;
    if (!g_settings.now_playing || age < 0 || age > NOW_MS || now.seq != shown || g_font_cap[FONT_SMALL] <= 0)
        return;
    slide = 1 - ease_out(clamp01(age / 320.0f)) + ease_out(clamp01((age - (NOW_MS - 320)) / 320.0f));
#define CAP(c) (g_tscale = VS(c) * g_scale / g_font_cap[FONT_SMALL])
    hw = letters_wide(header) * cap_h;
    if (now.own)
        fw = letters_wide("132 FM") * cap_h + VS(20);
    CAP(cap_t);
    tw = text_width(FONT_SMALL, now.title);
    CAP(cap_a);
    aw = text_width(FONT_SMALL, now.artist);
    {
        float squeeze_t = tw > VS(most) * 0.75f ? VS(most) * 0.75f / tw : 1, squeeze_a = aw > VS(most) * 0.75f ? VS(most) * 0.75f / aw : 1;
        float wide, tx;
        tw *= squeeze_t, aw *= squeeze_a;
        wide = tab + VS(30) + (tw > aw ? tw : aw);
        if (wide < tab + hw + fw + VS(30))
            wide = tab + hw + fw + VS(30);
        x1 = DX(1280 - 32) + slide * (wide + VS(60));
        x0 = x1 - wide;
        y = DY(128);
        g_fade = 1;
        /* its strip on top, with the station's beside it when it's the player's own song */
        pgram(x1 - hw - fw - VS(26), y, x1 - fw - VS(4), y + head, 0.25f, V_CYAN);
        letters(header, x1 - fw - VS(13) - hw, y + head / 2, VS(400), cap_h, C_INK);
        if (now.own) {
            pgram(x1 - fw, y, x1, y + head, 0.25f, V_YELLOW);
            letters("132 FM", x1 - fw + VS(12), y + head / 2, VS(200), cap_h, C_INK);
        }
        y += head + VS(3);
        vplate(x0, y, x1, h, 1);
        pgram_framed(x0 + VS(2), y + VS(2), x0 + tab, y + h - VS(2), 0.25f, VS(2), now.own ? V_YELLOW : V_CYAN);
        for (int i = 0; i < 4; i++) { /* the level bars, dancing */
            float t = age / 1000.0f, up = 0.35f + 0.65f * fabsf(sinf(t * (5.1f + 1.3f * i) + i * 1.9f) * cosf(t * (2.3f + 0.7f * i)));
            float bx = x0 + VS(10) + VS(5.6f) * i, by = y + h - VS(7.5f);
            box(bx, by - VS(27) * up, bx + VS(4.4f), by, VS(27) * up * 0.25f, C_INK);
        }
        tx = x0 + tab + VS(12);
        CAP(cap_t * squeeze_t);
        g_italic = 0.18f;
        text(FONT_SMALL, tx, y + (now.artist[0] ? VS(20.5f) : h / 2 + VS(cap_t) / 2 - VS(1)) - g_font_base[FONT_SMALL] * g_tscale / g_scale, 0,
             V_IVORY, now.title);
        g_italic = 0;
        CAP(cap_a * squeeze_a);
        text(FONT_SMALL, tx, y + VS(33) - g_font_base[FONT_SMALL] * g_tscale / g_scale, 0, now.own ? V_YELLOW : V_CYAN, now.artist);
    }
#undef CAP
    g_tscale = saved_t;
    g_fade = saved_f;
}

/* Text in FONT_SMALL at x, its baseline at y, `scale` times its size, letters first to end; the marked ones yellow.
 * Returns how wide it is. */
static float call_words(const HudCall *c, int first, int end, float x, float y, float scale, int draw)
{
    const float x0 = x, saved = g_tscale;
    g_tscale = scale;
    for (int i = first; i < end;) {
        char run[sizeof c->text];
        const int mark = c->marked[i];
        int n = 0;
        while (i < end && c->marked[i] == mark)
            run[n++] = c->text[i++] == '\n' ? ' ' : c->text[i - 1];
        run[n] = 0;
        if (draw)
            text(FONT_SMALL, x, y - g_font_base[FONT_SMALL] * scale / g_scale, 0, mark ? V_YELLOW : V_IVORY, run);
        x += text_width(FONT_SMALL, run);
    }
    g_tscale = saved;
    return x - x0;
}

/* A call in the ReJet HUD, on air (docs/HUD.md): the caller's picture on a cyan tile, and beside it a slim black strip
 * with their words, their name on a tab when it's known, and moving sound bars. The tile comes up from below and the
 * strip runs out of it; both go back the same way. */
static void draw_call(const HudValues *test)
{
    static double last, pressed;
    static float up;
    const double now = now_ms();
    const float dt = last > 0 && now - last < 100 ? (float)(now - last) / 1000 : 0.016f, saved_scale = g_scale;
    HudCall c;
    int on = hud_call(&c), v0, s0, n, cut = -1;
    float x, y, z = VS(84), wide = VS(520), tile, out, scale, most = VS(452), w = 0;
    const char *name;
    last = now;
    if (test && test->talking) { /* the debug menu's HUD test */
        memset(&c, 0, sizeof c);
        strcpy_s(c.text, sizeof c.text, "This is a test call.\nSpray every tag you can find.");
        memset(c.marked + 21, 1, strlen(c.text) - 21);
        c.shown = (int)strlen(c.text), c.caller = 19;
        on = 1;
    }
    up = clamp01(up + (on ? 1 : -1) * dt / 0.36f);
    if (up <= 0 || g_font_cap[FONT_SMALL] <= 0)
        return;
    tile = ease_out(clamp01(up / 0.55f)), out = ease_out(clamp01((up - 0.45f) / 0.55f));
    x = (DX(0) + DX(1280)) / 2 - VS(310), y = DY(588) + (1 - tile) * (canvas_bottom() - DY(560));
    if (c.match) { /* a little smaller: at the left, over the line that shows how the match is going; or in the middle, as the game's */
        const float k = 0.88f, high = VS(84) * k;
        const float left = c.match == 1 ? canvas_left() + VS(32) : (canvas_left() + canvas_right() - VS(604) * k) / 2;
        const float top = (c.match == 1 ? DY(572) - high : DY(360) - high / 2) + (1 - tile) * (canvas_bottom() - DY(490));
        x = (X(left) - g_ox) / (g_scale * k), y = (Y(top) - g_oy) / (g_scale * k);
        g_scale *= k;
    }
    scale = VS(15.2f) * g_scale / g_font_cap[FONT_SMALL];
    g_fade = 1;
    v0 = g_nv, s0 = g_nsv;
    if (out > 0.01f) {
        const float x0 = x + z - VS(2), x1 = x + z + wide * out;
        soft_box(x0, y + VS(8), x1, y + VS(78), C_INK);
        soft_box(x0, y + VS(74), x1, y + VS(76), V_YELLOW);
    }
    soft_box(x - VS(3), y - VS(3), x + z + VS(3), y + z + VS(3), V_CYAN);
    if (out >= 1) {
        n = (int)strlen(c.text);
        hudkit_call_lines(c.text, c.marked, call_words(&c, 0, n, 0, 0, scale, 0) <= most);
        for (int i = 0; i < n; i++)
            if (c.text[i] == '\n')
                cut = i;
        w = call_words(&c, 0, cut < 0 ? n : cut, 0, 0, scale, 0);
        if (cut >= 0)
            w = fmaxf(w, call_words(&c, cut + 1, n, 0, 0, scale, 0));
        if (w > most) /* a long line: smaller */
            scale *= most / w;
        name = hudkit_caller(c.caller);
        if (name) {
            const float cap = VS(11), nw = letters_wide(name) * cap;
            soft_box(x + z + VS(10), y - VS(3), x + z + VS(26) + nw, y + VS(16), V_CYAN);
            letters(name, x + z + VS(18), y + VS(6.5f), VS(400), cap, C_INK);
        }
        if (cut < 0)
            call_words(&c, 0, c.shown < n ? c.shown : n, x + z + VS(16), y + VS(name ? 52 : 48.5f), scale, 1);
        else {
            call_words(&c, 0, c.shown < cut ? c.shown : cut, x + z + VS(16), y + VS(42), scale, 1);
            if (c.shown > cut + 1)
                call_words(&c, cut + 1, c.shown < n ? c.shown : n, x + z + VS(16), y + VS(66), scale, 1);
        }
        if (!c.button)
            pressed = now;
        else { /* what to press, as the controller in use has it, where the bars were: it bobs, as in a speech bubble */
            const float s = VS(26) * ease_back((float)((now - pressed) / 180)), bob = VS(1.6f) * sinf((float)fmod((now - pressed) / 1000, 1000) * 6);
            if (s > VS(8))
                button_icon(BTN_A, x + z + VS(495.5f) - s / 2, y + VS(43) + bob - s / 2, s);
        }
        for (int i = 0; i < 5 && !c.button; i++) { /* the sound bars, all the while: the voice goes on after the words are out */
            static const float tall[5] = {9, 18, 12, 22, 14};
            const float t = (float)fmod(now, 1e6) / 1000;
            const float move = 0.3f + 0.7f * fabsf(sinf(t * (6.1f + 1.3f * (float)i) + (float)i * 1.9f));
            const float h = VS(tall[i]) * move, bx = x + z + VS(484 + (float)i * 5.5f), by = y + VS(43);
            soft_box(bx, by - h / 2, bx + VS(3), by + h / 2, V_CYAN);
        }
    }
    if (!c.picture)
        sprite(SPR_MENU_AUDIO, x + z / 2 - sprite_width(SPR_MENU_AUDIO, z * 0.7f) / 2, y + z * 0.15f, z * 0.7f, C_INK);
    turn_drawn(v0, s0, 2, x + z / 2, y + z / 2);
    if (c.picture) { /* the caller, turned with the rest, then the tile's edge over its own, which nothing smooths */
        const float a = 2 * 3.14159265f / 180, co = cosf(a), si = sinf(a), px = X(x + z / 2), py = Y(y + z / 2), r = z / 2 * g_scale;
        static const int corner[6] = {0, 1, 2, 1, 3, 2};
        for (int i = 0; i < 6; i++) {
            const int k = corner[i];
            const float dx = k & 1 ? r : -r, dy = k & 2 ? r : -r;
            g_face.v[i] = (Vertex){px + dx * co + dy * si, py - dx * si + dy * co, 0, 1, C_WHITE, k & 1 ? 1.0f : 0.0f, k & 2 ? 1.0f : 0.0f};
        }
        g_face.tex = (IDirect3DTexture9 *)c.picture, g_face.at = g_nv;
        v0 = g_nv, s0 = g_nsv;
        soft_box(x - VS(3), y - VS(3), x + z + VS(3), y + VS(0.8f), V_CYAN), soft_box(x - VS(3), y + z - VS(0.8f), x + z + VS(3), y + z + VS(3), V_CYAN);
        soft_box(x - VS(3), y, x + VS(0.8f), y + z, V_CYAN), soft_box(x + z - VS(0.8f), y, x + z + VS(3), y + z, V_CYAN);
        turn_drawn(v0, s0, 2, x + z / 2, y + z / 2);
    }
    g_scale = saved_scale;
}

/* Someone joins the GGs (docs/HUD.md): their name slams in on a yellow block, "has joined you!" runs out under it. It
 * keeps to the left: they stand in the middle, so a longer name is smaller, never wider. */
static void draw_join(const HudJoin *test)
{
    static double t_in, t_out, pressed, seen;
    static HudJoin j;
    static int was;
    const double now = now_ms();
    HudJoin next;
    const int on = test ? 1 : hud_join(&next), v0 = g_nv, s0 = g_nsv;
    const float left = canvas_left() + VS(38), middle = (canvas_left() + canvas_right()) / 2;
    float most = middle - VS(135) - left, cap, wide, high, low = VS(50), strip, k, out, away, size, y, cx, cy;
    if (on) {
        if (!was || now - seen > 500)
            t_in = now, pressed = 0;
        j = test ? *test : next;
        if (!j.button)
            pressed = 0;
        else if (!pressed)
            pressed = now;
        seen = now;
    }
    else if (was)
        t_out = now;
    was = on;
    if (!j.name[0] || g_font_cap[FONT_TALK] <= 0 || (!on && now - t_out > 220))
        return;
    cap = letters_height(j.name, most - VS(60), VS(82));
    wide = letters_wide(j.name) * cap + VS(60), high = cap + VS(38);
    y = DY(330) - high / 2;
    k = progress(t_in, 170), out = ease_out(progress(t_in + 150, 200)), away = on ? 0 : clamp01((float)((now - t_out) / 220));
    g_fade = 1;
    if (out > 0) { /* the strip, from behind the block */
        const float scale = VS(21) * g_scale / g_font_cap[FONT_TALK], saved = g_tscale, x0 = left + VS(36), base = y + high + VS(34);
        const float s = VS(28) * (pressed > 0 ? ease_back((float)((now - pressed) / 180)) : 0);
        float words, p[8];
        g_tscale = scale;
        words = text_width(FONT_TALK, j.rest);
        if (words > most - VS(110))
            g_tscale *= (most - VS(110)) / words, words = most - VS(110);
        strip = words + VS(80);
        p[0] = x0, p[1] = y + high - VS(4), p[2] = x0 + strip * out, p[3] = p[1];
        p[4] = p[2] - VS(9), p[5] = y + high + low, p[6] = x0 - VS(9), p[7] = p[5];
        soft_shape(p, 4, 0, 0, 1, C_INK);
        if (out >= 1)
            text(FONT_TALK, x0 + VS(14), base - g_font_base[FONT_TALK] * g_tscale / g_scale, 0, V_IVORY, j.rest);
        g_tscale = saved;
        if (s > VS(8)) {
            /* clear of the block and its shadow, bobbing or not */
            const float bob = VS(1.6f) * sinf((float)fmod((now - pressed) / 1000, 1000) * 6);
            button_icon(BTN_A, x0 + strip - VS(32) - s / 2, y + high + VS(28) + bob - s / 2, s);
        }
    }
    {
        const float p[8] = {left, y, left + wide, y, left + wide - VS(18), y + high, left - VS(18), y + high};
        soft_shape(p, 4, VS(6), VS(6), 1, C_INK);
        soft_shape(p, 4, 0, 0, 1, V_YELLOW);
        letters(j.name, left + VS(21), y + high / 2, wide, cap, C_INK);
    }
    cx = left + wide / 2, cy = y + high / 2;
    turn_drawn(v0, s0, 4, cx, cy);
    size = 1 + 0.9f * (1 - k) * (1 - k); /* it lands from nearer the screen */
    for (int pass = 0; pass < 2; pass++) {
        Vertex *v = pass ? g_sv + s0 : g_v + v0;
        for (int n = pass ? g_nsv - s0 : g_nv - v0; n > 0; n--, v++) {
            v->x = X(cx) + (v->x - X(cx)) * size - away * away * (X(middle) - X(canvas_left()));
            v->y = Y(cy) + (v->y - Y(cy)) * size;
        }
    }
}

static void draw_scores(void);
static void draw_rejet_hud(void)
{
    HudValues v;
    int playing = 1;
    float saved = g_fade;
    if (hud_style_now() != 1 && hud_style_now() != 2)
        return;
    {
        static int env_read;
        if (!env_read) { /* REJET_HUDTEST=<n>: a HUD test state from the start (scripted checks; HUDTEST_*) */
            long n = env_long("REJET_HUDTEST", 0);
            env_read = 1;
            if (n > 0 && n < HUDTEST_COUNT) {
                g_dbg_hudtest = (int)n;
                g_dbg_hudtest_ms = now_ms();
                log_printf("debug: REJET_HUDTEST: HUD test %s\n", hudkit_test_name((int)n));
            }
        }
    }
    if (d3d_frame() - g_map_frame <= 1) /* ReJet's map is up: the HUD's values last a frame or two longer */
        return;
    if (g_dbg_hudtest) { /* the debug menu's HUD test: one state, shown whatever the game's HUD is doing */
        hud_values(&v);
        hudkit_test_state(&v, g_dbg_hudtest, (float)((now_ms() - g_dbg_hudtest_ms) / 1000.0));
    }
    else if ((playing = hud_values(&v)) != 0) {
        /* A new scene can start as play for a frame or two before its cutscene. The game's HUD is black with the rest of
         * its picture then; ours is drawn over it, so one coming back waits until it's here to stay. */
        static unsigned long since, last = (unsigned long)-1000;
        const unsigned long f = d3d_frame();
        if (f - last > 10)
            since = f;
        last = f;
        playing = f - since >= 8;
    }
    if (hud_style_now() == 2) { /* a call shows whether the rest of the HUD is up or not, as the game's does */
        static const HudJoin test = {"BOOGIE", "has joined you!", 1};
        draw_call(g_dbg_hudtest ? &v : NULL);
        draw_join(g_dbg_hudtest == HUDTEST_JOINED ? &test : NULL);
        draw_scores();
        g_fade = saved;
    }
    if (!playing) { /* the gameplay HUD is off (as in a soul pickup's camera spin): only the popups the
                            * game still draws, such as the soul's, may show */
        v.show_health = v.show_cans = v.show_speed = 0;
        v.combo_fade = v.tricks_fade = v.tag_fade = 0;
        if (v.soul_fade <= 0)
            return;
    }
    if (hud_style_now() == 2) {
        if (hud_players() >= 2)
            draw_split_hud(v);
        else if (g_settings.hud_size != 100) { /* HUD size: the whole screen as the view, the HUD drawn smaller or bigger */
            float scale = g_scale, ox = g_ox, oy = g_oy;
            g_view_on = 1;
            g_view_x0 = 0, g_view_x1 = (float)g_bw, g_view_y0 = 0, g_view_y1 = (float)g_bh;
            g_scale = scale * (float)g_settings.hud_size / 100.0f;
            g_ox = g_oy = 0;
            g_hud_sized = 1;
            draw_velocity_hud(v);
            g_hud_sized = 0;
            g_view_on = 0;
            g_scale = scale, g_ox = ox, g_oy = oy;
        }
        else
            draw_velocity_hud(v);
        g_fade = saved;
        return;
    }
    g_fade = 1;
    if (v.show_health) { /* health: a gold bar */
        float x1 = DX(1280 - 40), x0 = x1 - DW(300), y0 = DY(32), y1 = y0 + DY(16);
        float f = v.health < 0 ? 0 : v.health > 1 ? 1 : v.health, xf = x0 + (x1 - x0) * f;
        float m = v.health_max < f ? f : v.health_max > 1 ? 1 : v.health_max;
        box(x0 + 3, y0 + 4, x1 + 4, y1 + 5, 0, 0x50000000u);
        box(x0 - 2.5f, y0 - 2.5f, x1 + 2.5f, y1 + 2.5f, 0, 0xFF1A1A1Au);
        box(x0, y0, x1, y1, 0, 0xFF5E6264u);
        box(x0, y0, x0 + (x1 - x0) * m, y1, 0, 0xFF101010u); /* lost health, up to this character's maximum */
        if (f > 0) {
            box(x0, y0, xf, y1, 0, 0xFFF2B705u);
            box(x0, y0, xf, y0 + (y1 - y0) * 0.4f, 0, 0xFFFFD34Du);
            box(x0, y1 - (y1 - y0) * 0.25f, xf, y1, 0, 0xFFD39A00u);
        }
    }
    if (v.show_cans) { /* cans: the can (red when empty, yellow with cans, as the game's), the count in
                        * the HUD's digits and, from 10 cans, the boost sign: a tile with a pictogram,
                        * so other states can swap the pictogram later (loader/res/hud) */
        char s[16];
        float cx1 = DX(1280 - 40), cy = DY(62), dh = 44, cw, x;
        snprintf(s, sizeof s, "x%d", v.cans);
        x = cx1 - hud_number_width(s, dh) - 6; /* right-aligned */
        hud_number(s, x, cy + 12, dh, C_WHITE);
        cw = sprite(v.cans > 0 ? SPR_CAN_FULL : SPR_CAN_EMPTY, -10000, 0, 64, C_WHITE);
        g_nsv -= 6;
        sprite(v.cans > 0 ? SPR_CAN_FULL : SPR_CAN_EMPTY, x - cw - 6, cy, 64, C_WHITE);
        if (v.cans >= 10) { /* boost ready, with a gentle pulse */
            float pulse = 0.5f + 0.5f * sinf((float)(now_ms() / 1000.0) * 6.2831853f / 0.8f);
            float bx = x - cw - 18 - 60, by = cy + 2;
            DWORD tint = mix(0xFFFFFFFFu, 0xFFFFF0C0u, pulse);
            sprite(SPR_TILE, bx, by, 60, tint);
            sprite(SPR_PICT_BOOST, bx, by, 60, C_WHITE);
        }
    }
    if (v.show_cans && v.tags_total > 0) { /* tags in the stage, done of total, with the spray pictogram on
                                            * the tile; it pops when a tag is done (the game's "5/16" popup) */
        char d[12], t[12];
        float pop = 1 + 0.3f * v.tag_fade, th = 40 * pop, dh = 32 * pop, slash = dh * 0.5f;
        float x = DX(1280 - 40), y = DY(140), ty;
        snprintf(d, sizeof d, "%d", v.tags_done);
        snprintf(t, sizeof t, "%d", v.tags_total);
        ty = y + th / 2 - dh * 0.645f; /* the digits' ink is rows 0.34..0.95 of their cells: centre it on the tile */
        x -= hud_number_width(t, dh);
        hud_number(t, x, ty, dh, C_WHITE);
        x -= slash;
        stroke(x + slash * 0.8f, ty + dh * 0.37f, x + slash * 0.2f, ty + dh * 0.92f, dh * 0.22f, 0xFF1A1A1Au);
        stroke(x + slash * 0.8f, ty + dh * 0.37f, x + slash * 0.2f, ty + dh * 0.92f, dh * 0.1f, C_WHITE);
        x -= hud_number_width(d, dh);
        hud_number(d, x, ty, dh, v.tags_done >= v.tags_total ? 0xFFF2B705u : C_WHITE); /* all done: gold */
        x -= th + 8;
        sprite(SPR_TILE, x, y, th, C_WHITE);
        sprite(SPR_PICT_SPRAY, x, y, th, C_WHITE);
    }
    if (v.show_health && v.score >= 0) { /* the score (the game only shows it in its popups) */
        char s[16];
        float x = DX(40), y = DY(32);
        snprintf(s, sizeof s, "%d", v.score);
        x += hud_number(s, x, y, 36, C_WHITE) + 6;
        hud_word(SPR_WORD_PTS, WORD_PTS, x, y, 36, C_WHITE);
    }
    if (v.combo_fade > 0) { /* the combo popup: points (gold) x multiplier, then the combo's total; it slides in
                             * from the left and fades, on the game's own timing */
        char s[16];
        float x = DX(40) - DW(320) * (1 - v.combo_slide), y = DY(84);
        g_fade = v.combo_fade;
        snprintf(s, sizeof s, "%d", v.trick_points);
        x += hud_number(s, x, y, 40, 0xFFE6C800u) + 4;
        snprintf(s, sizeof s, "x%d", v.trick_mult);
        hud_number(s, x, y + 8, 32, C_WHITE);
        if (v.combo_total_fade > 0 && v.trick_total > 0) {
            g_fade = v.combo_fade * v.combo_total_fade;
            x = DX(40) - DW(320) * (1 - v.combo_slide);
            snprintf(s, sizeof s, "%d", v.trick_total);
            x += hud_number(s, x, y + 46, 32, C_WHITE) + 6;
            hud_word(SPR_WORD_PTS, WORD_PTS, x, y + 46, 32, C_WHITE);
        }
        g_fade = 1;
    }
    if (v.tricks_fade > 0 && v.tricks > 0) { /* "N TRICKS" after a combo */
        char s[16];
        float x = DX(40) - DW(320) * (1 - v.tricks_slide), y = DY(170);
        g_fade = v.tricks_fade;
        snprintf(s, sizeof s, "%d", v.tricks);
        x += hud_number(s, x, y, 32, C_WHITE) + 8;
        hud_word(SPR_WORD_TRICKS, WORD_TRICKS, x, y, 32, C_WHITE);
        g_fade = 1;
    }
    if (v.soul_fade > 0 && v.soul > 0) { /* a graffiti soul picked up: "GET No. N", large in the centre, where
                                          * the game shows it during the pickup's camera spin */
        char s[16];
        float dh = 64, wh = dh * WORD_GET, w, x, y = DY(250);
        g_fade = v.soul_fade;
        snprintf(s, sizeof s, "%d", v.soul);
        w = sprite_width(SPR_WORD_GET, wh) + 12 + hud_number_width(s, dh);
        x = (DX(0) + DX(1280)) / 2 - w / 2;
        x += hud_word(SPR_WORD_GET, WORD_GET, x, y, dh, C_WHITE) + 12;
        hud_number(s, x, y, dh, 0xFFE6C800u);
        g_fade = 1;
    }
    if (v.race_time >= 0) /* the race timer, in the game's blue, top centre (the game's is a low-resolution sprite) */
        draw_race_timer(v.race_time, 0xFF6496FFu, (DX(0) + DX(1280)) / 2, DY(20));
    if (v.show_speed) { /* speed: the game's wedge at the bottom right; the fill is a gradient along it, purple at
       * the slow end to red at the fast end, as the game's, with a thin dark outline */
        const DWORD slow = 0xFF5A3CD2u, fast = 0xFFFF3B3Bu;
        float x1 = DX(1280 - 40), x0 = x1 - DW(260), y1 = DY(720 - 40), y0 = y1 - DY(30);
        float f = v.speed < 0 ? 0 : v.speed > 1 ? 1 : v.speed, xf = x0 + (x1 - x0) * f;
        float yf = y1 - (y1 - y0) * f;
        DWORD cf = mix(slow, fast, f);
        tri(x0 + 4, y1 + 5, x1 + 5, y0 + 4, x1 + 5, y1 + 5, 0x50000000u);
        tri(x0, y1, x1, y0, x1, y1, 0xFF5E6264u);
        if (f > 0)
            tri3(x0, y1, slow, xf, yf, cf, xf, y1, cf);
        stroke(x0, y1, x1, y0, 2.5f, 0xFF1A1A1Au); /* the outline, as the health bar's */
        stroke(x1, y0, x1, y1, 2.5f, 0xFF1A1A1Au);
        stroke(x0, y1, x1, y1, 2.5f, 0xFF1A1A1Au);
    }
    g_fade = saved;
}

/* ------------------------------------------------------------------ the title menu */

/* The ReJet title menu (ui/titlekit.h, docs/MENU_DESIGN.md): a tilted yellow band across the screen behind the game's
 * logo, the chosen row on it, the other two on black strips under it, and a black footer. Laid out on a 2560x1440
 * board centred on the screen; everything is drawn straight, then turned about a point (turn_drawn). */
#define TB(v) ((v) / 1.5f)                         /* a board length on the canvas */
#define TX(x) (640 + ((x) - 1280) / 1.5f)          /* a board place on the canvas */
#define TITLE_TILT 3.0f                            /* degrees, the right side up */
#define T_BAND_Y 672
#define T_BAND_H 236

/* Turns what was drawn since `v0` / `s0` anticlockwise about (cx, cy) on the canvas. */
static void turn_drawn(int v0, int s0, float degrees, float cx, float cy)
{
    const float a = degrees * 3.14159265f / 180, co = cosf(a), si = sinf(a), px = X(cx), py = Y(cy);
    for (int pass = 0; pass < 2; pass++) {
        Vertex *v = pass ? g_sv + s0 : g_v + v0;
        for (int n = pass ? g_nsv - s0 : g_nv - v0; n > 0; n--, v++) {
            float dx = v->x - px, dy = v->y - py;
            v->x = px + dx * co + dy * si;
            v->y = py - dx * si + dy * co;
        }
    }
}

/* A box whose edges fade over one pixel outside it: smooth when turned, whatever Anti-aliasing is set to. */
static void soft_box(float x0, float y0, float x1, float y1, DWORD c)
{
    const float p = 1 / g_scale;
    const DWORD o = c & 0x00FFFFFFu;
    box(x0, y0, x1, y1, 0, c);
    tri3(x0, y0, c, x1, y0, c, x1 + p, y0 - p, o), tri3(x0, y0, c, x1 + p, y0 - p, o, x0 - p, y0 - p, o);
    tri3(x0, y1, c, x1, y1, c, x1 + p, y1 + p, o), tri3(x0, y1, c, x1 + p, y1 + p, o, x0 - p, y1 + p, o);
    tri3(x0, y0, c, x0, y1, c, x0 - p, y1 + p, o), tri3(x0, y0, c, x0 - p, y1 + p, o, x0 - p, y0 - p, o);
    tri3(x1, y0, c, x1, y1, c, x1 + p, y1 + p, o), tri3(x1, y0, c, x1 + p, y1 + p, o, x1 + p, y0 - p, o);
}

/* A word (white in its picture) at most `w` wide and `h` high, its left edge at x, centred on cy. */
static void title_word(int id, float x, float cy, float w, float h, DWORD c)
{
    const float full = sprite_width(id, h);
    if (full > w)
        h *= w / full;
    sprite(id, x, cy - h / 2, h, c);
}

/* A square tile with picture `id` (-1: none) `iz` high, z across: cyan, or white with a pulsing cyan glow for the chosen one. */
static void picture_tile(float x, float y, float z, int id, float iz, int on, float dim, float flash)
{
    const float o = z / 24, saved = g_fade;
    if (flash > 0) { /* chosen: white bursts out of the tile */
        float g = o * (2 + 7 * (1 - flash));
        soft_box(x - g - o, y - g - o, x + z + g + o, y + z + g + o, with_alpha(C_WHITE, flash));
    }
    else if (on) {
        float pulse = 0.5f + 0.5f * sinf((float)(now_ms() / 1000.0) * 6.2831853f / 1.1f), g = o * (2.0f + 0.9f * pulse);
        soft_box(x - g - o, y - g - o, x + z + g + o, y + z + g + o, (DWORD)(150 + 90 * pulse) << 24 | 0x0000E5FFu);
    }
    soft_box(x + o * 0.6f, y + o * 0.6f, x + z + o * 2.4f, y + z + o * 2.4f, C_INK);
    soft_box(x - o, y - o, x + z + o, y + z + o, C_INK);
    g_fade = saved * dim;
    soft_box(x, y, x + z, y + z, on ? C_WHITE : C_CYAN);
    sprite(id, x + (z - sprite_width(id, iz)) / 2, y - (iz - z) / 2, iz, mix(C_INK, C_WHITE, flash));
    g_fade = saved;
}

static void menu_tile(float x, float y, float z, int id, int on, float dim, float flash)
{
    const float iz = z * (id >= SPR_GAME_SYSTEM && id < SPR_GAME_END ? 1.0f : 0.86f), w = sprite_width(id, iz); /* a wide picture stays inside too */
    picture_tile(x, y, z, id, id == SPR_MENU_GAME ? z * 1.2f : w > iz && w > 0 ? iz * iz / w : iz, /* the disc's has a wide margin */ on, dim, flash);
}

/* A title row's: a cassette, the menu's disc, a fist bump (the user's picks); the disc's picture has a wider margin. */
static void title_tile(float x, float y, float z, int row, int on, float dim, float flash)
{
    picture_tile(x, y, z, SPR_TITLE_ICON_NEW + row, row == TITLE_ROW_LOAD ? z * 1.2f : z, on, dim, flash);
}

/* `n` arrows z high running to the right from x0, fading in at one end and out at the other. */
static void run_arrows(float x0, float cy, float z, int n, double t, DWORD col)
{
    const float step = z * 0.62f, run = (float)fmod(t / 1000.0 * 1.1, 1.0);
    for (int i = 0; i < n; i++) {
        float at = (float)i + run, a = at / (float)n, x = x0 - step * 0.5f + at * step;
        DWORD c = with_alpha(col, a < 0.75f ? a / 0.75f : (1 - a) / 0.25f);
        for (int s = -1; s <= 1; s += 2) {
            float y = (float)s * z / 2;
            tri(x, cy + y, x + z * 0.32f, cy + y, x + z * 0.8f, cy, c);
            tri(x, cy + y, x + z * 0.8f, cy, x + z * 0.45f, cy, c);
        }
    }
}

/* The arrows running along the band toward the menu from x0, and the crossed circle turning beside them. */
static void title_arrows(float x0, float cy, double t, float left)
{
    const float r = TB(63), cx = x0 - TB(160);
    run_arrows(x0, cy, TB(150), 5, t, C_ORANGE);
    if (cx - r > left + 8) { /* 4:3 has no room for it */
        const float spin = (float)(t / 1000.0 * 0.6), w = TB(14);
        for (int i = 0; i < 48; i++) {
            float a = 6.2831853f * (float)i / 48, b = 6.2831853f * (float)(i + 1) / 48, in = r - w;
            tri(cx + r * cosf(a), cy + r * sinf(a), cx + r * cosf(b), cy + r * sinf(b), cx + in * cosf(b), cy + in * sinf(b), C_ORANGE);
            tri(cx + r * cosf(a), cy + r * sinf(a), cx + in * cosf(b), cy + in * sinf(b), cx + in * cosf(a), cy + in * sinf(a), C_ORANGE);
        }
        stroke(cx - (r - w) * cosf(spin), cy - (r - w) * sinf(spin), cx + (r - w) * cosf(spin), cy + (r - w) * sinf(spin), w, C_ORANGE);
    }
}

/* The orange bars standing on the band: a slow equaliser. */
static void title_bars(float x, float y, float h, int up_side, const float *w, int n, double t)
{
    for (int i = 0; i < n; i++) {
        float s = (float)(t / 1000.0), up = 0.62f + 0.5f * fabsf(sinf(s * (2.6f + 0.7f * i) + i * 1.9f) * cosf(s * (1.1f + 0.4f * i)));
        soft_box(x, up_side ? y - h * up : y, x + TB(w[i]), up_side ? y : y + h * up, C_ORANGE);
        x += TB(w[i] + 14);
    }
}

/* "[button] label" in the footer, ending at `right`; returns where the next one ends. */
static float title_hint(int icon_id, const char *key, const char *label, float right, float cy)
{
    const float h = 32, ty = cy - g_font_px[FONT_SMALL] / g_scale / 2;
    text(FONT_SMALL, right, ty, 2, C_WHITE, label);
    right -= text_width(FONT_SMALL, label) + 10;
    if (icon_id >= 0) {
        right -= button_width(icon_id, h);
        button_icon(icon_id, right, cy - h / 2, h);
    }
    else {
        text(FONT_SMALL, right, ty, 2, C_FIELD, key);
        right -= text_width(FONT_SMALL, key);
    }
    return right - 30;
}

/* A hint for one of the game's actions, wherever the player has put it. */
static float title_act_hint(int act, const char *label, float right, float cy)
{
    const int button = g_settings.binds.pad[act];
    if (pad_connected())
        return title_hint(bind_icon(button), bind_extra_name(button), label, right, cy);
    return title_hint(-1, act == ACT_MAP && !g_settings.binds.key[act] ? "Enter" : key_text(g_settings.binds.key[act]), label, right, cy);
}

/* The black footer, `in` (0..1) of the way up: a line of help (faded by `cap`) and the buttons for `keys`. */
enum { KEYS_NONE, KEYS_START, KEYS_PICK, KEYS_GO_ON, KEYS_SKATER, KEYS_SKATER_BACK, KEYS_MAP, KEYS_BOOK, KEYS_BRIEF, KEYS_OPTIONS, KEYS_SOUND, KEYS_SHEET, KEYS_JOIN, KEYS_JOINED,
       KEYS_SPRAY, KEYS_ERASE, KEYS_STAMP, KEYS_ZOOM, KEYS_WRITE, KEYS_LETTER, KEYS_VIEW, KEYS_DELETE, KEYS_LIST = -1 };
static int g_map_hints; /* 1: L R shows the city, 2: goes back to the area, 4: the map turns, 8: there are more pages */
static void title_footer(const char *help, int keys, float in, float cap)
{
    const float h = TB(96), line = TB(8), y = canvas_bottom() + line - (h + line) * in, cy = y + h / 2;
    const float x = canvas_left() + TB(64);
    float right = canvas_right() - TB(64);
    box(canvas_left() - 4, y, canvas_right() + 4, y + h + 4, 0, C_INK);
    box(canvas_left() - 4, y - line, canvas_right() + 4, y, 0, C_FIELD);
    for (int i = 0; i < 3; i++)
        box(x + TB(17) * i, cy - TB(20), x + TB(17) * i + TB(8), cy + TB(20), 0, C_WHITE);
    right = title_hint(pad_connected() ? BTN_BACK : -1, "F1", "ReJet menu", right, cy);
    if (keys == KEYS_START)
        title_act_hint(ACT_MAP, "Start", right, cy);
    else if (keys == KEYS_GO_ON)
        title_act_hint(ACT_JUMP, "Continue", right, cy);
    else if (keys == KEYS_BRIEF)
        title_act_hint(ACT_JUMP, "Select", right, cy);
    else if (keys == KEYS_PICK)
        title_act_hint(ACT_JUMP, "Select", title_act_hint(ACT_BOOST, "Back", right, cy), cy);
    else if (keys == KEYS_SKATER || keys == KEYS_SKATER_BACK) {
        if (keys == KEYS_SKATER_BACK)
            right = title_act_hint(ACT_BOOST, "Back", right, cy);
        right = title_act_hint(ACT_JUMP, "Select", right, cy);
        title_hint(pad_connected() ? BTN_DPAD : -1, "< >", "Choose", right, cy);
    }
    else if (keys == KEYS_LIST)
        title_hint(pad_connected() ? BTN_DPAD : -1, "^ v", "Choose", title_act_hint(ACT_JUMP, "Select", right, cy), cy);
    else if (keys == KEYS_SHEET) {
        right = title_act_hint(ACT_BOOST, "Back", right, cy);
        right = title_act_hint(ACT_JUMP, "Select", right, cy);
        title_hint(pad_connected() ? BTN_DPAD : -1, "< ^ v >", "Choose", right, cy);
    }
    else if (keys == KEYS_JOIN || keys == KEYS_JOINED) {
        right = title_act_hint(ACT_BOOST, "Back", right, cy);
        if (keys == KEYS_JOINED)
            right = title_act_hint(ACT_JUMP, "Select", right, cy);
        title_act_hint(ACT_MAP, "Join", right, cy);
    }
    else if (keys == KEYS_OPTIONS || keys == KEYS_SOUND) {
        right = title_act_hint(ACT_BOOST, "Back", right, cy);
        if (keys == KEYS_SOUND)
            right = title_act_hint(ACT_JUMP, "Play", right, cy);
        title_hint(pad_connected() ? BTN_DPAD : -1, keys == KEYS_SOUND ? "^ v" : "< >", keys == KEYS_SOUND ? "Choose" : "Change", right, cy);
    }
    else if (keys >= KEYS_SPRAY) { /* the graffiti editor's */
        const int pad = pad_connected();
        if (keys != KEYS_WRITE)
            right = title_act_hint(ACT_BOOST, "Back", right, cy);
        if (keys == KEYS_SPRAY || keys == KEYS_ERASE || keys == KEYS_STAMP)
            right = title_act_hint(ACT_SPRAY, keys == KEYS_SPRAY ? "Spray" : keys == KEYS_STAMP ? "Stamp" : "Erase", right, cy);
        if (keys == KEYS_SPRAY || keys == KEYS_ERASE)
            right = title_act_hint(ACT_CAMERA, "Size", right, cy);
        if (keys == KEYS_ZOOM || keys == KEYS_WRITE || keys == KEYS_DELETE)
            right = title_act_hint(ACT_JUMP, keys == KEYS_ZOOM ? "Done" : keys == KEYS_WRITE ? "Select" : "Delete", right, cy);
        if (keys == KEYS_LETTER || keys == KEYS_VIEW)
            right = title_hint(pad ? BTN_LS : -1, "^ v", "Change", right, cy);
        if (keys == KEYS_SPRAY || keys == KEYS_WRITE)
            title_hint(pad ? BTN_DPAD : -1, "< ^ v >", keys == KEYS_SPRAY ? "Colour" : "Choose", right, cy);
        else if (keys != KEYS_ERASE && keys != KEYS_VIEW)
            title_hint(pad ? BTN_DPAD : -1, "< >", keys == KEYS_STAMP ? "Shape" : keys == KEYS_ZOOM ? "Zoom" : "Letter", right, cy);
    }
    else if (keys == KEYS_BOOK) {
        right = title_act_hint(ACT_BOOST, "Back", right, cy);
        if (g_map_hints & 8)
            title_hint(pad_connected() ? BTN_DPAD : -1, "< >", "Area", right, cy);
    }
    else if (keys == KEYS_MAP) {
        const int pad = pad_connected();
        right = title_act_hint(ACT_BOOST, "Back", right, cy);
        right = title_act_hint(ACT_JUMP, "Select", right, cy);
        if ((g_map_hints & 4) && pad)
            right = title_hint(BTN_RS, "", "Turn", right, cy);
        if (g_map_hints & 3)
            title_act_hint(ACT_SPRAY, g_map_hints & 2 ? "This area" : "Whole city", right, cy);
    }
    g_fade = cap;
    text(FONT_SMALL, x + TB(76), cy - g_font_px[FONT_SMALL] / g_scale / 2, 0, C_WHITE, help);
    g_fade = 1;
}

/* Turns what was drawn since `v0` / `s0` as if on a drum h high, centred on cy: `roll` 0 facing us, -1 gone over the
 * top, 1 still underneath. */
static void roll_drawn(int v0, int s0, float roll, float h, float cy)
{
    const float squash = cosf(roll * 1.5708f), py = Y(cy), off = sinf(roll * 1.5708f) * h * 0.46f * g_scale;
    for (int i = v0; i < g_nv; i++)
        g_v[i].y = py + off + (g_v[i].y - py) * squash;
    for (int i = s0; i < g_nsv; i++)
        g_sv[i].y = py + off + (g_sv[i].y - py) * squash;
}

/* What the band holds: a row's tile and word, or (row TITLE_ROWS) "PRESS START". `roll`: see
 * roll_drawn. `dx` slides it, in board units. */
static void title_content(int row, float fit, float dx, float roll, float fade, float pop, float flash)
{
    const float h = TB(T_BAND_H), cy = TB(T_BAND_Y) + h / 2, x = TX(1462) + TB(dx), full = (h - TB(68)) * fit;
    const int v0 = g_nv, s0 = g_nsv;
    if (fade <= 0 || roll <= -1 || roll >= 1)
        return;
    g_fade = fade;
    if (row == TITLE_ROWS)
        title_word(SPR_TITLE_START, x + TB(8), cy, TB(1010) * fit, TB(118), C_INK);
    else {
        const float z = full * pop;
        title_tile(x + (full - z) / 2, cy - z / 2, z, row, 1, 1, flash);
        title_word(SPR_TITLE_NEW + row, x + TB(228) * fit, cy, TB(800) * fit, TB(124), C_INK);
    }
    g_fade = 1;
    if (roll != 0)
        roll_drawn(v0, s0, roll, h, cy);
}

/* The yellow band itself, from L to R with its top at y: its black edge and a light sweeping along. */
static void plain_band(float y, float L, float R, double t)
{
    const float h = TB(T_BAND_H);
    soft_box(L, y - TB(14), R, y + h + TB(34), C_INK);
    soft_box(L, y, R, y + h, C_FIELD);
    box(L, y + h * 0.55f, R, y + h, 0, 0xFFF9B216u);
    { /* a light band sweeping along it */
        float sweep = L - 100 + (float)fmod(t / 3200.0, 1.0) * (R - L + 200);
        box(sweep, y, sweep + TB(150), y + h, TB(110), 0x38FFF3D0u);
        box(sweep + TB(190), y, sweep + TB(215), y + h, TB(110), 0x38FFF3D0u);
    }
}

/* With orange bars standing on it. */
static void title_band(float y, float L, float R, double t)
{
    static const float bars_a[] = {26, 60, 20, 88, 20}, bars_b[] = {20, 70}, bars_c[] = {20, 88, 20, 60}, bars_d[] = {60, 20, 20};
    title_bars(TX(1985), y - TB(6), TB(62), 1, bars_a, 5, t);
    title_bars(TX(2262), y - TB(6), TB(62), 1, bars_b, 2, t + 900);
    title_bars(TX(170), y - TB(6), TB(62), 1, bars_c, 4, t + 400);
    title_bars(TX(2050), y + TB(T_BAND_H + 34), TB(30), 0, bars_d, 3, t + 1700);
    plain_band(y, L, R, t);
}

static TitleAnim g_title;
static int g_title_saves;

/* Everything but the game's logo, which goes over it. */
static void title_draw(void)
{
    static const char *const help[TITLE_ROWS] = {"Start a new story in Tokyo-to.", "Pick up where you left off.",
                                                 "Take on your friends in local multiplayer."};
    const float y = TB(T_BAND_Y), h = TB(T_BAND_H), L = canvas_left() - 200, R = canvas_right() + 200;
    const TitleAnim *a = &g_title;
    const double t = now_ms();
    const int shows = a->state ? a->state : a->left, sel = a->sel, start = shows == TITLE_STATE_START;
    const float in = titlekit_in(a, t), slide = (R - L) * (titlekit_leaving(a, t) ? 1 - in : in - 1); /* in from the left, out to the right */
    const float right = 1280 + (canvas_right() - 640) * 1.5f, fit = titlekit_fit(right), since = (float)(t - a->t_state);
    const float e = a->dir ? ease_out((float)((t - a->t_sel) / TITLE_SEL_MS)) : 1; /* the move between rows */
    float rows; /* how far in the two lower rows are, 0..1 */
    int v0, s0;
    if (!d3d_begin_overlay())
        return;
    g_fade = 1;
    g_italic = 0;

    v0 = g_nv, s0 = g_nsv;
    g_ox += slide * g_scale; /* everything on the band moves with it (and canvas_left() / right(): use L and R) */
    title_band(y, L, R, t);
    title_arrows(TX(560), y + h / 2, t, L + 200);
    {
        const float swap = clamp01(since / (float)TITLE_SWAP_MS), gone = clamp01(swap / 0.5f), come = clamp01((swap - 0.3f) / 0.7f);
        /* Press Start blinks slowly, as the original's, once it has arrived */
        const float beat = 0.62f + 0.38f * cosf((since > 400 ? since - 400 : 0) / 1000.0f * 6.2831853f / 1.6f);
        if (start) {
            int back = a->was == TITLE_STATE_MENU;
            if (back)
                title_content(sel, fit, 260 * gone * gone, 0, 1 - gone, 1, 0);
            title_content(TITLE_ROWS, fit, back ? 420 * (1 - ease_out(come)) : 0, 0, back ? come * beat : beat, 1, 0);
        }
        else if (shows == TITLE_STATE_MENU && a->was == TITLE_STATE_START && swap < 1) {
            title_content(TITLE_ROWS, fit, 420 * gone * gone, 0, 1 - gone, 1, 0);
            title_content(sel, fit, 0, 0, clamp01(come * 3), 0.6f + 0.4f * ease_back(come), 0); /* snaps in */
        }
        else {
            float flash = shows == TITLE_STATE_CHOSEN ? 1 - clamp01(since / 320) : 0;
            if (e < 1)
                title_content(a->prev, fit, 0, -(float)a->dir * e, 1, 1, 0);
            title_content(sel, fit, 0, (float)a->dir * (1 - e), 1, 1, flash);
        }
    }
    g_ox -= slide * g_scale;
    turn_drawn(v0, s0, TITLE_TILT, 640, TB(790));

    /* the other two rows on their black strips: in from the right with the menu, back out with it */
    v0 = g_nv, s0 = g_nsv;
    for (int i = 0; i < TITLE_ROWS - 1; i++) {
        const float zf = titlekit_rows_fit(right), pitch = TB(138) * zf, sh = TB(124) * zf, z = TB(88) * zf;
        const int row = titlekit_below(sel, i), entering = a->dir && i == (a->dir > 0 ? TITLE_ROWS - 2 : 0);
        const float dim = titlekit_can_pick(row, g_title_saves) ? 1 : 0.35f;
        const float moved = (entering ? 0.4f : 1) * (float)a->dir * pitch * (1 - e), yy = TB(952) + pitch * (float)i + moved;
        float x;
        if (shows == TITLE_STATE_MENU)
            rows = ease_out((since - 60 - 50 * (float)i) / 190);
        else
            rows = start && a->was != TITLE_STATE_MENU ? 0 : 1 - clamp01((since - 40 * (float)(1 - i)) / 150);
        if (!a->state)
            rows = start ? 0 : in * (shows == TITLE_STATE_MENU);
        if (rows <= 0)
            continue;
        x = canvas_right() - TB(600) * zf + TB(760) * (1 - rows);
        g_fade = entering ? e : 1;
        soft_box(x, yy, R + 200, yy + sh, C_INK);
        title_tile(x + TB(20) * zf, yy + (sh - z) / 2, z, row, 0, dim, 0);
        g_fade *= dim;
        title_word(SPR_TITLE_NEW_S + row, x + TB(142) * zf, yy + sh / 2, TB(430) * zf, TB(58) * zf, 0xFFFFF3D9u);
    }
    g_fade = 1;
    turn_drawn(v0, s0, TITLE_TILT, canvas_right() - TB(600), TB(1000));

    title_footer(start ? "Welcome back to Tokyo-to." : help[sel], start ? KEYS_START : KEYS_PICK, in, start ? 1 : e);
    g_fade = 1;
    g_flush_scene = 1;
    flush();
    g_flush_scene = 0;
}

int menu_title_draw(int state, int sel, int saves)
{
    if (!g_settings.title_menu || !DEV || !ready() || !g_spr[SPR_TITLE_START].aw)
        return 0; /* the game's own */
    g_title_saves = saves;
    if (titlekit_step(&g_title, state, sel, saves, now_ms()) && !photo_active()) {
        title_draw();
        /* the logo's black bars are parked just outside a 4:3 picture, where a wide screen shows them over the band */
        d3d_clip_sides(titlekit_in(&g_title, now_ms()));
    }
    return 1;
}

/* ------------------------------------------------------------------ the file screen and Now Loading */

/* A convex shape (or one every edge of which its middle can see) of `n` points given as x, y pairs, placed at (ox, oy)
 * and scaled by k, with edges as smooth as soft_box's. */
static void soft_shape(const float *p, int n, float ox, float oy, float k, DWORD c)
{
    const float out = 1 / g_scale;
    const DWORD clear = c & 0x00FFFFFFu;
    float mx = 0, my = 0, area = 0, nx[64], ny[64];
    if (n > 64)
        return;
    for (int i = 0; i < n; i++) {
        const float *a = p + 2 * i, *b = p + 2 * ((i + 1) % n);
        mx += a[0] / (float)n;
        my += a[1] / (float)n;
        area += a[0] * b[1] - b[0] * a[1];
    }
    for (int i = 0; i < n; i++) { /* each corner's way out: between those of its two edges */
        const float *a = p + 2 * ((i + n - 1) % n), *b = p + 2 * i, *d = p + 2 * ((i + 1) % n);
        float ex = b[0] - a[0], ey = b[1] - a[1], fx = d[0] - b[0], fy = d[1] - b[1];
        float e = sqrtf(ex * ex + ey * ey) + 1e-6f, f = sqrtf(fx * fx + fy * fy) + 1e-6f, s = area > 0 ? out : -out;
        nx[i] = s * (ey / e + fy / f) / 2;
        ny[i] = -s * (ex / e + fx / f) / 2;
    }
    mx = ox + mx * k, my = oy + my * k;
    for (int i = 0; i < n; i++) {
        const int j = (i + 1) % n;
        float ax = ox + p[2 * i] * k, ay = oy + p[2 * i + 1] * k, bx = ox + p[2 * j] * k, by = oy + p[2 * j + 1] * k;
        tri(mx, my, ax, ay, bx, by, c);
        tri3(ax, ay, c, bx, by, c, bx + nx[j], by + ny[j], clear);
        tri3(ax, ay, c, bx + nx[j], by + ny[j], clear, ax + nx[i], ay + ny[i], clear);
    }
}

static void soft_disc(float x, float y, float r, float ox, float oy, float k, DWORD c)
{
    float p[2 * 48];
    for (int i = 0; i < 48; i++) {
        p[2 * i] = x + r * cosf(6.2831853f * (float)i / 48);
        p[2 * i + 1] = y + r * sinf(6.2831853f * (float)i / 48);
    }
    soft_shape(p, 48, ox, oy, k, c);
}

/* A straight line w wide. */
static void soft_line(float x0, float y0, float x1, float y1, float w, float ox, float oy, float k, DWORD c)
{
    const float d = sqrtf((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0)), nx = (y1 - y0) / d * w / 2, ny = (x0 - x1) / d * w / 2;
    const float p[8] = {x0 + nx, y0 + ny, x1 + nx, y1 + ny, x1 - nx, y1 - ny, x0 - nx, y0 - ny};
    soft_shape(p, 4, ox, oy, k, c);
}

/* The title menu's cassette, big (tape.h); (x, y) is where its picture's corner goes. */
static void big_tape(float x, float y, float k, float turn)
{
    const DWORD shade = 0xFFD67A0Au; /* the tape's shadow on the yellow, seen through its holes too */
    soft_shape(TAPE_BODY, 8, x + 21 * k, y + 21 * k, k, shade);
    soft_shape(TAPE_BODY, 8, x, y, k, C_INK);
    soft_shape(TAPE_WINDOW, 8, x, y, k, shade);
    soft_shape(TAPE_THROUGH, 8, x, y, k, C_FIELD);
    soft_shape(TAPE_LABEL, 8, x, y, k, C_INK);
    soft_shape(TAPE_PLAY, 3, x, y, k, shade);
    for (int i = 0; i < 7; i++) {
        const float *h = TAPE_HOLE[i], *e = TAPE_EDGE[i];
        soft_disc(h[0], h[1], h[2], x, y, k, shade);
        soft_line(e[0], e[1], e[2], e[3], e[4], x, y, k, shade);
    }
    for (int r = 0; r < 2; r++) {
        const float cx = TAPE_REEL[r][0], cy = TAPE_REEL[r][1];
        float gear[2 * 4 * 6];
        for (int i = 0; i < 24; i++) {
            const float a = turn + 1.0471976f * (float)(i / 4) + TAPE_TOOTH_AT[i % 4];
            gear[2 * i] = cx + TAPE_TOOTH_REACH[i % 4] * cosf(a);
            gear[2 * i + 1] = cy + TAPE_TOOTH_REACH[i % 4] * sinf(a);
        }
        soft_disc(cx, cy, 73, x, y, k, shade);
        soft_disc(cx, cy, 58, x, y, k, C_INK);
        soft_shape(gear, 24, x, y, k, C_FIELD);
    }
}

/* A two-tone background, split at board height `split`, with bars hanging from the top that drift and bounce. */
static void screen_back(DWORD top, DWORD low, float split, DWORD bars, double t)
{
    static const float w[] = {150, 40, 16, 230, 90, 22, 26, 190, 60, 120};
    const float gap = 100, all = 944 + 10 * gap, L = canvas_left() - 4, R = canvas_right() + 4;
    float x = L - TB(all) + (float)fmod(t / 1000.0 * 40, all) / 1.5f;
    box(L, canvas_top() - 4, R, TB(split), 0, top);
    box(L, TB(split), R, canvas_bottom() + 4, 0, low);
    for (int i = 0; x < R; i++) {
        const int k = i % 10;
        float h = TB(150) * (0.72f + 0.28f * sinf((float)fmod(t / 1000.0, 6283.1853) * (1.6f + 0.25f * (float)k) + (float)k * 2.1f));
        soft_box(x, canvas_top() - 4, x + TB(w[k]), canvas_top() + h, bars);
        x += TB(w[k] + gap);
    }
}

/* Whether ReJet's screens can be drawn into this frame; begins them. */
static int screen_begin(void)
{
    if (!g_settings.title_menu || !DEV || !ready() || !g_spr[SPR_TITLE_LOADING].aw || photo_active() || !d3d_begin_overlay())
        return 0;
    g_fade = 1;
    g_italic = 0;
    g_tscale = 1;
    return 1;
}

/* Draws what there is so far, so that what follows covers its pictures too. */
static void screen_layer(void)
{
    g_flush_scene = 1;
    flush();
    g_flush_scene = 0;
}

static void screen_end(void)
{
    g_fade = 1;
    g_flush_scene = 1;
    flush();
    g_flush_scene = 0;
}

/* A stripe of the splash's band between board heights y0 and y1, its ends leaning. */
static void splash_stripe(float x0, float x1, float y0, float y1, DWORD c)
{
    const float lean = 0.35f, m = TB(710);
    const float p[8] = {x0 + (m - TB(y0)) * lean, TB(y0), x1 + (m - TB(y0)) * lean, TB(y0), x1 + (m - TB(y1)) * lean, TB(y1), x0 + (m - TB(y1)) * lean, TB(y1)};
    soft_shape(p, 4, 0, 0, 1, c);
}

/* The start-up splash: the load screen's teal, with the title menu's band across it carrying the logo. The band shows
 * `from` .. `to` of the way across (0..1), `detail` (0..1) is how much of what's on it does, `back` how much of the teal. */
static void splash_picture(double t, float from, float to, float detail, float back)
{
    static const float above[] = {34, 34, 34, 34, 34, 34, 34}, below[] = {34, 34, 34, 34, 34};
    const float L = canvas_left() - 200, R = canvas_right() + 200, w = SPLASH_LOGO_H * g_logo_aspect;
    const float x0 = L + (R - L) * from, x1 = L + (R - L) * to;
    int v0, s0;
    g_fade = back;
    screen_back(0xFF007A82u, 0xFF00606Au, 800, 0xFF00606Au, t);
    g_fade = fminf(back, detail);
    text(FONT_SMALL, canvas_right() - TB(64), canvas_bottom() - TB(76), 2, 0xFF9FD0D3u, REJET_BUILD);
    if (to <= from)
        return;
    v0 = g_nv, s0 = g_nsv;
    g_fade = 1;
    if (detail > 0) {
        title_bars(TX(2060), TB(436), TB(120) * detail, 1, above, 7, t);
        title_bars(TX(420), TB(984), TB(90) * detail, 0, below, 5, t + 1100);
    }
    splash_stripe(x0, x1, 430, 990, C_INK);
    splash_stripe(x0, x1, 452, 968, C_FIELD);
    splash_stripe(x0, x1, 760, 968, 0xFFF9B216u);
    splash_stripe(x0, x1, 474, 482, C_INK);
    splash_stripe(x0, x1, 938, 946, C_INK);
    g_fade = detail;
    {
        const float sweep = L - 100 + (float)fmod(t / 3200.0, 1.0) * (R - L + 200); /* a light band, as the title's */
        box(sweep, TB(484), sweep + TB(150), TB(936), TB(110), 0x38FFF3D0u);
        box(sweep + TB(190), TB(484), sweep + TB(215), TB(936), TB(110), 0x38FFF3D0u);
    }
    { /* as many arrows as there is room for: 4:3 has less */
        const float room = 640 + TB(50) - w / 2 - canvas_left() - TB(100);
        run_arrows(canvas_left() + TB(60), TB(712), TB(140), (int)fminf(6, room / (TB(140) * 0.62f)), t, C_ORANGE);
    }
    if (g_logo_px)
        sprite(SPR_LOGO, 640 + TB(50) - w / 2, TB(712) - SPLASH_LOGO_H / 2.0f, SPLASH_LOGO_H, C_WHITE);
    else
        text(FONT_TITLE, 640, TB(712) - 32, 1, C_INK, "REJET");
    turn_drawn(v0, s0, TITLE_TILT, 640, TB(710));
}

int menu_loading_draw(void)
{
    const double t = now_ms();
    const float s = (float)fmod(t / 1000.0, 6283.1853), left = canvas_left() - TX(0), right = canvas_right() - TX(2560);
    const float y0 = TB(1150), y1 = TB(1318), cy = TB(1234);
    int v0, s0;
    if (!screen_begin())
        return 0;
    screen_back(C_FIELD, 0xFFF9B216u, 740, C_ORANGE, t);
    v0 = g_nv, s0 = g_nsv;
    big_tape(TX(660) - 72 * TB(1.409f), TB(160) - 180 * TB(1.409f), TB(1.409f), s * 2.2f);
    turn_drawn(v0, s0, 0.9f * sinf(s * 1.7f), 640, TB(625)); /* it rocks a little */
    v0 = g_nv, s0 = g_nsv;
    soft_box(canvas_left() - 200, y0, canvas_right() + 200, y1, C_INK);
    for (int i = 0; i < 3; i++)
        soft_box(TX(110 + 30 * i) + left, cy - TB(35), TX(124 + 30 * i) + left, cy + TB(35), C_WHITE);
    title_word(SPR_TITLE_LOADING, TX(235) + left, cy, TB(900), TB(92), C_FIELD);
    run_arrows(TX(1800) + right, cy, TB(110), 8, t, C_ORANGE);
    turn_drawn(v0, s0, TITLE_TILT, 640, cy);
    screen_end();
    return 1;
}

/* A line of text centred on cy, `k` times its font's size. */
static void info_line(int font, float k, float x, float cy, DWORD c, const char *s)
{
    g_tscale = k;
    text(font, x, cy - g_font_px[font] * k / g_scale / 2, 0, c, s);
    g_tscale = 1;
}

/* What a file holds, as the game says it: the chapter and the time played, in hours and minutes. */
static void file_info(const FileScreen *f, int i, int font, float k, float x, float cy, float pitch, DWORD c)
{
    char s[32];
    const unsigned hours = f->file[i].seconds / 3600;
    if (!f->file[i].used) {
        info_line(font, k, x, cy, c, "Empty");
        return;
    }
    snprintf(s, sizeof s, "Chapter %d", f->file[i].chapter);
    info_line(font, k, x, cy - pitch / 2, c, s);
    snprintf(s, sizeof s, "Play time %02u:%02u", hours > 99 ? 99 : hours, f->file[i].seconds / 60 % 60);
    info_line(font, k, x, cy + pitch / 2, c, s);
}

static struct {
    TitleAnim rows;           /* the chosen file, as the title menu's rows */
    double last, t_in, t_ask; /* last drawn; came up; the black panel came up or went (ms) */
    int panel;                /* it is up: the question, or what the game is doing */
    FileScreen shown;         /* what it last held, while it slides away */
} g_files;

#define F_BAND_Y 470

/* A file on the band; `info` fades its details, which give way to the question. */
static void files_content(const FileScreen *f, int i, float roll, float pop, float info)
{
    const float h = TB(T_BAND_H), cy = TB(F_BAND_Y) + h / 2, full = h - TB(68), z = full * pop;
    const int v0 = g_nv, s0 = g_nsv;
    if (roll <= -1 || roll >= 1)
        return;
    title_tile(TX(792) + (full - z) / 2, cy - z / 2, z, TITLE_ROW_LOAD, 1, 1, 0);
    title_word(SPR_TITLE_FILE + i, TX(1020), cy, TB(560), TB(124), C_INK);
    g_fade = info;
    if (info > 0)
        file_info(f, i, FONT_ITEM, 1, TX(1740), cy, TB(70), C_INK);
    g_fade = 1;
    if (roll != 0)
        roll_drawn(v0, s0, roll, h, cy);
}

/* The question, or what the game is doing, on a black panel on the band: `in` 0..1 slides it in from the right. */
static void files_question(const FileScreen *f, float in)
{
    const float y = TB(F_BAND_Y), dx = TB(260) * (1 - in);
    const float pulse = 0.5f + 0.5f * sinf((float)(now_ms() / 1000.0) * 6.2831853f / 1.1f), g = TB(5 + 4 * pulse);
    if (in <= 0)
        return;
    g_fade = in;
    soft_box(TX(1690) + dx, y + TB(24), canvas_right() + 200, y + TB(212), C_INK);
    if (f->message) {
        static const char *const say[] = {"", "Loading...", "Load complete!", "Saving...", "Save complete!"};
        info_line(FONT_ITEM, 1.3f, TX(1740) + dx, y + TB(T_BAND_H) / 2, C_FIELD, say[f->message]);
        g_fade = 1;
        return;
    }
    info_line(FONT_SMALL, 1.25f, TX(1730) + dx, y + TB(66), C_WHITE,
              !f->saving ? "Load this save file?" : f->file[f->sel].used ? "Overwrite this save file?" : "Create a new save file?");
    for (int i = 0; i < 2; i++) {
        const int on = i == !f->yes, id = i ? SPR_TITLE_NO : SPR_TITLE_YES;
        const float x = TX(1730 + 245 * (float)i) + dx, w = TB(220), y0 = y + TB(112), y1 = y + TB(190);
        const float wh = TB(46), ww = sprite_width(id, wh);
        if (on)
            soft_box(x - g, y0 - g, x + w + g, y1 + g, (DWORD)(170 + 80 * pulse) << 24 | 0x0000E5FFu);
        soft_box(x, y0, x + w, y1, on ? C_WHITE : 0xFF34383Au);
        title_word(id, x + (w - ww) / 2, (y0 + y1) / 2, w, wh, on ? C_INK : 0xFFFFF3D9u);
    }
    g_fade = 1;
}

int menu_files_draw(const FileScreen *f)
{
    const double t = now_ms();
    const float y = TB(F_BAND_Y), L = canvas_left() - 200, R = canvas_right() + 200, left = canvas_left() - TX(0);
    const int panel = f->asking || f->message;
    TitleAnim *a = &g_files.rows;
    float e, ask, since;
    int v0, s0;
    if (!screen_begin())
        return 0;
    if (t - g_files.last > 500) { /* it has just come up */
        memset(&g_files, 0, sizeof g_files);
        g_files.t_in = t;
        g_files.t_ask = -1000;
    }
    g_files.last = t;
    titlekit_step(a, TITLE_STATE_MENU, f->sel, 1, t);
    if (panel != g_files.panel) {
        g_files.panel = panel;
        g_files.t_ask = t;
    }
    if (panel)
        g_files.shown = *f;
    e = a->dir ? ease_out((float)((t - a->t_sel) / TITLE_SEL_MS)) : 1;
    ask = ease_out((float)((t - g_files.t_ask) / 160));
    if (!panel)
        ask = 1 - ask;
    since = (float)(t - g_files.t_in);

    screen_back(0xFF007A82u, 0xFF00606Au, 800, 0xFF00606Au, t);

    v0 = g_nv, s0 = g_nsv; /* the heading, top left */
    soft_box(L, TB(150), TX(1080) + left, TB(282), C_INK);
    title_tile(TX(92) + left, TB(166), TB(100), TITLE_ROW_LOAD, 0, 1, 0);
    title_word(f->saving ? SPR_TITLE_SAVE : SPR_TITLE_LOAD, TX(230) + left, TB(216), TB(790), TB(84), C_FIELD);
    turn_drawn(v0, s0, TITLE_TILT, TX(600) + left, TB(216));

    v0 = g_nv, s0 = g_nsv;
    title_band(y, L, R, t);
    title_arrows(TX(330), y + TB(T_BAND_H) / 2, t, L + 200);
    if (e < 1)
        files_content(f, a->prev, -(float)a->dir * e, 1, 1 - ask);
    files_content(f, a->sel, (float)a->dir * (1 - e), 0.6f + 0.4f * ease_back(since / 260), 1 - ask);
    files_question(&g_files.shown, ask);
    for (int i = 0; i < 2; i++) { /* the other two, on black strips */
        const float pitch = TB(172), sh = TB(142), z = TB(98), in = ease_out((since - 80 - 60 * (float)i) / 220);
        const int row = titlekit_below(a->sel, i), entering = a->dir && i == (a->dir > 0 ? 1 : 0);
        const float yy = TB(838) + pitch * (float)i + (entering ? 0.4f : 1) * (float)a->dir * pitch * (1 - e), dx = TB(1900) * (1 - in);
        const float dim = f->file[row].can_pick ? 1 : 0.35f;
        g_fade = entering ? e : 1;
        soft_box(TX(760) + dx, yy, R + 200, yy + sh, C_INK);
        title_tile(TX(784) + dx, yy + (sh - z) / 2, z, TITLE_ROW_LOAD, 0, dim, 0);
        g_fade *= dim;
        title_word(SPR_TITLE_FILE_S + row, TX(930) + dx, yy + sh / 2, TB(430), TB(66), 0xFFFFF3D9u);
        file_info(f, row, FONT_SMALL, 1.1f, TX(1480) + dx, yy + sh / 2, TB(50), 0xFFFFF3D9u);
    }
    g_fade = 1;
    turn_drawn(v0, s0, TITLE_TILT, 640, TB(790));

    title_footer(!panel ? f->saving ? "Select a slot to save your progress." : "Select a save file to continue." :
                 !f->saving ? "Continue from your last save in this slot." :
                 f->asking && f->file[f->sel].used ? "Existing progress in this slot will be lost." :
                 "Save your current progress to this slot.",
                 f->message == FILES_SAVED ? KEYS_GO_ON : f->busy ? KEYS_NONE : KEYS_PICK, 1, 1);
    screen_end();
    return 1;
}

/* ------------------------------------------------------------------ the player select */

#define LETTER_TICK 0.15f /* an apostrophe, and a question mark: the lettering has neither */
#define LETTER_ASK 0.8f

/* How wide the title menu's letters make a name, for each unit of height. */
static float letters_wide(const char *s)
{
    enum { N = sizeof LETTERS / sizeof LETTERS[0] };
    float wide = -LETTER_GAP;
    for (; *s; s++) {
        int i = 0;
        while (i < N && LETTERS[i].c != *s)
            i++;
        wide += i < N ? LETTERS[i].w + LETTER_GAP : *s == '\'' ? LETTER_TICK + LETTER_GAP : *s == '?' ? LETTER_ASK + LETTER_GAP : LETTER_SPACE;
    }
    return wide;
}

/* How tall they are when they mustn't be wider than w. */
static float letters_height(const char *s, float w, float h)
{
    const float wide = letters_wide(s);
    return wide * h > w ? w / wide : h;
}

/* A name in them; returns its width. */
static float letters(const char *s, float x, float cy, float w, float h, DWORD c)
{
    enum { N = sizeof LETTERS / sizeof LETTERS[0] };
    const float wide = letters_wide(s);
    int big;
    h = letters_height(s, w, h);
    big = h > 44;
    for (; *s; s++) {
        int i = 0;
        while (i < N && LETTERS[i].c != *s)
            i++;
        if (i == N && *s == '\'') {
            soft_box(x, cy - h / 2, x + LETTER_TICK * h, cy - h * 0.2f, c);
            x += (LETTER_TICK + LETTER_GAP) * h;
            continue;
        }
        if (i == N && *s == '?') {
            static const float part[5][4] = {{0, 0, 0.8f, 0.19f}, {0.61f, 0, 0.8f, 0.57f}, {0.3f, 0.38f, 0.8f, 0.57f}, {0.3f, 0.38f, 0.49f, 0.72f}, {0.3f, 0.81f, 0.49f, 1}};
            for (int j = 0; j < 5; j++)
                soft_box(x + part[j][0] * h, cy + (part[j][1] - 0.5f) * h, x + part[j][2] * h, cy + (part[j][3] - 0.5f) * h, c);
            x += (LETTER_ASK + LETTER_GAP) * h;
            continue;
        }
        if (i == N) {
            x += LETTER_SPACE * h;
            continue;
        }
        sprite_part((big ? SPR_LETTERS : SPR_LETTERS_S) + LETTERS[i].strip, x, cy - h / 2, h, (float)LETTERS[i].cell / LETTER_CELLS,
                    ((float)LETTERS[i].cell + LETTERS[i].w / LETTER_CELL) / LETTER_CELLS, c);
        x += (LETTERS[i].w + LETTER_GAP) * h;
    }
    return wide * h;
}

/* The same on two lines where one would be small. */
static void letters_two(const char *s, float x, float cy, float w, float h, DWORD c)
{
    const char *gap = strchr(s, ' ');
    char first[32];
    if (!gap || (size_t)(gap - s) >= sizeof first || letters_height(s, w, h) > h * 0.6f) {
        letters(s, x, cy, w, h, c);
        return;
    }
    memcpy(first, s, (size_t)(gap - s));
    first[gap - s] = 0;
    letters(first, x, cy - h * 0.42f, w, h * 0.68f, c);
    letters(gap + 1, x, cy + h * 0.42f, w, h * 0.68f, c);
}

/* The screen's edges in board units. */
static float board_left(void) { return 1280 + (canvas_left() - 640) * 1.5f; }
static float board_right(void) { return 1280 + (canvas_right() - 640) * 1.5f; }

/* A shape given in board points. */
static void board_shape(const float *p, int n, DWORD c)
{
    float q[32];
    for (int i = 0; i < n && i < 16; i++) {
        q[2 * i] = TX(p[2 * i]);
        q[2 * i + 1] = TB(p[2 * i + 1]);
    }
    soft_shape(q, n, 0, 0, 1, c);
}

/* A line of thickness w round a shape given in board points. */
static void board_frame(const float *p, int n, float w, DWORD c)
{
    for (int i = 0; i < n; i++) {
        const float *a = p + 2 * i, *b = p + 2 * ((i + 1) % n);
        soft_line(TX(a[0]), TB(a[1]), TX(b[0]), TB(b[1]), TB(w), 0, 0, 1, c);
        soft_disc(TX(a[0]), TB(a[1]), TB(w) / 2, 0, 0, 1, c);
    }
}

/* The game's 3D views, as it has just drawn them on the screen. */
static IDirect3DTexture9 *g_views;
static UINT g_views_w, g_views_h;

static int views_take(void)
{
    IDirect3DSurface9 *rt = NULL, *dst = NULL;
    int ok = 0;
    if (g_views && (g_views_w != g_bw || g_views_h != g_bh)) {
        IDirect3DTexture9_Release(g_views);
        g_views = NULL;
    }
    if (!g_views && FAILED(IDirect3DDevice9Ex_CreateTexture(DEV, g_bw, g_bh, 1, D3DUSAGE_RENDERTARGET, D3DFMT_X8R8G8B8, D3DPOOL_DEFAULT, &g_views, NULL)))
        return 0;
    g_views_w = g_bw, g_views_h = g_bh;
    IDirect3DDevice9Ex_GetRenderTarget(DEV, 0, &rt);
    IDirect3DTexture9_GetSurfaceLevel(g_views, 0, &dst);
    if (rt && dst)
        ok = SUCCEEDED(IDirect3DDevice9Ex_StretchRect(DEV, rt, NULL, dst, NULL, D3DTEXF_NONE));
    if (dst)
        IDirect3DSurface9_Release(dst);
    if (rt)
        IDirect3DSurface9_Release(rt);
    return ok;
}

/* A four-sided piece of that picture (board points), where it was. What was drawn before goes first. */
static void views_quad(const float *p)
{
    static const int at[6] = {0, 1, 2, 0, 2, 3};
    IDirect3DTexture9 *atlas = g_atlas;
    screen_end();
    for (int i = 0; i < 6; i++) {
        float x = X(TX(p[2 * at[i]])), y = Y(TB(p[2 * at[i] + 1]));
        g_v[g_nv++] = (Vertex){x - 0.5f, y - 0.5f, 0, 1, C_WHITE, x / (float)g_bw, y / (float)g_bh};
    }
    g_atlas = g_views;
    screen_end();
    g_atlas = atlas;
}

typedef struct SkaterBoard {
    float big[8], side[8], stats[8]; /* the panels, corner by corner from the top left */
    float cx;                        /* the band's middle */
} SkaterBoard;

static void skater_board(SkaterBoard *b)
{
    const float wide = board_right() - board_left(), w = wide < 2900 ? wide : 2900, l = 1280 - w / 2 + 70, r = 1280 + w / 2 - 70;
    const float s = l + (r - l) * 0.59f;
    const SkaterBoard at = {{l, 330, s, 255, s - 120, 1030, l, 1090},
                            {s + 80, 150, r, 102, r, 480, s + 25, 530},
                            {s + 10, 604, r, 552, r, 1010, s - 60, 1064}, wide < 2200 ? 1230.0f : 1280.0f};
    *b = at;
}

int menu_skater_views(SkaterViews *v)
{
    SkaterBoard b;
    if (!g_settings.title_menu || !DEV || !ready() || !g_spr[SPR_LETTERS].aw || photo_active())
        return 0;
    skater_board(&b);
    for (int i = 0; i < 2; i++) {
        const float *p = i ? b.side : b.big;
        float x0 = p[0] < p[6] ? p[0] : p[6], x1 = p[2] > p[4] ? p[2] : p[4], y0 = p[1] < p[3] ? p[1] : p[3], y1 = p[5] > p[7] ? p[5] : p[7];
        float *out = i ? v->side : v->big;
        out[0] = X(TX(x0)) * 640 / (float)g_bw;
        out[1] = Y(TB(y0)) * 480 / (float)g_bh;
        out[2] = X(TX(x1)) * 640 / (float)g_bw;
        out[3] = Y(TB(y1)) * 480 / (float)g_bh;
        v->shape[i] = (x1 - x0) / (y1 - y0);
    }
    v->stretch = (float)g_bw / (float)g_bh * 0.75f;
    return 1;
}

static struct {
    double last, t_in, t_move, t_chosen; /* last drawn; came up; the skater changed; was chosen (ms) */
    int sel, next, dir;
    float stat[SKATER_STATS]; /* the bars, on their way to the skater's */
} g_skater;

#define S_BAND_Y 1080

/* One of the game's emblems, centred on a board point of the band, which leans. */
static void skater_emblem(SkaterEmblem *e, float x, float y, float w, float h, DWORD c)
{
    const float a = TITLE_TILT * 3.14159265f / 180, dx = TX(x) - 640, dy = TB(y - S_BAND_Y - 110);
    e->x = X(640 + dx * cosf(a) + dy * sinf(a)) * 640 / (float)g_bw;
    e->y = Y(TB(S_BAND_Y + 110) - dx * sinf(a) + dy * cosf(a)) * 480 / (float)g_bh;
    e->w = TB(w) * g_scale * 480 / (float)g_bh;
    e->h = TB(h) * g_scale * 480 / (float)g_bh;
    e->turn = a;
    e->colour = c;
}

/* The heading, top left: a picture (a sprite, or an area's own icon) and words, from board x on; slide: canvas units. */
static void heading(const char *words, int id, float x, float slide)
{
    const int v0 = g_nv, s0 = g_nsv;
    const float at = TX(x + 230) + slide, w = letters(words, at, TB(196), TB(840), TB(84), C_FIELD);
    soft_box(canvas_left() - 200, TB(130), at + w + TB(50), TB(262), C_INK);
    menu_tile(TX(x + 92) + slide, TB(146), TB(100), id, 0, 1, 0);
    turn_drawn(v0, s0, TITLE_TILT, TX(x + 600), TB(196));
}

static void page_heading(const char *words, int id, float in) { heading(words, id, board_left(), TB(1300) * (in - 1)); }

int menu_skater_draw(const SkaterScreen *k, SkaterEmblem out[3])
{
    static const char *const names[SKATER_STATS] = {"Stamina", "Graffiti Stamina", "Spray", "Graffiti", "Acceleration", "Cornering", "Grind"};
    const double t = now_ms();
    const float L = canvas_left() - 200, R = canvas_right() + 200;
    SkaterBoard b;
    float e, in, slide, x, cx;
    int v0, s0;
    if (!g_spr[SPR_LETTERS].aw || !screen_begin())
        return 0;
    if (!views_take()) {
        screen_end();
        return 0;
    }
    skater_board(&b);
    if (t - g_skater.last > 500) { /* it has just come up */
        memset(&g_skater, 0, sizeof g_skater);
        g_skater.t_in = t;
        g_skater.t_move = -1000;
        g_skater.sel = k->sel;
    }
    if (k->sel != g_skater.sel) {
        g_skater.dir = k->sel == g_skater.next ? 1 : -1;
        g_skater.sel = k->sel;
        g_skater.t_move = t;
    }
    g_skater.next = k->next;
    if (!k->chosen)
        g_skater.t_chosen = 0;
    else if (g_skater.t_chosen == 0)
        g_skater.t_chosen = t;
    for (int i = 0; i < SKATER_STATS; i++) {
        float step = clamp01((float)(t - g_skater.last) / 90);
        g_skater.stat[i] += (k->stat[i] - g_skater.stat[i]) * step;
    }
    g_skater.last = t;
    e = ease_out((float)((t - g_skater.t_move) / 180));
    in = ease_out((float)((t - g_skater.t_in) / 240));
    slide = (R - L) * (in - 1);

    screen_back(0xFF007A82u, 0xFF00606Au, 800, 0xFF00606Au, t);
    board_frame(b.big, 4, 44, C_INK);
    board_frame(b.side, 4, 44, C_INK);
    views_quad(b.big);
    views_quad(b.side);
    board_frame(b.big, 4, 6, C_INK); /* smooths the pictures' edges */
    board_frame(b.side, 4, 6, C_INK);

    board_frame(b.stats, 4, 44, C_INK); /* the stats */
    board_shape(b.stats, 4, C_FIELD);
    for (int i = 0; i < SKATER_STATS; i++) {
        const float *p = b.stats, w = p[2] - p[0] - 90, x0 = p[0] + 60 - 7 * (float)i, y = 634 + 58 * (float)i, h = 36;
        const float bx = x0 + w * 0.47f, seg = w * 0.53f / 10;
        info_line(FONT_SMALL, 1.12f, TX(x0), TB(y), C_INK, names[i]);
        for (int j = 0; j < 10; j++) {
            const float full = clamp01(g_skater.stat[i] * 10 - (float)j), a = bx + seg * (float)j;
            soft_box(TX(a), TB(y - h / 2), TX(a + seg - 6), TB(y + h / 2), 0xFFD67A0Au);
            if (full > 0)
                soft_box(TX(a), TB(y - h / 2), TX(a + (seg - 6) * full), TB(y + h / 2), C_CYAN);
        }
    }

    x = b.big[0] - 70;
    heading("SELECT YOUR SKATER", game_picture(SPR_GAME_SKATER), x, 0);

    v0 = g_nv, s0 = g_nsv; /* the band: the skater, and those either side */
    g_ox += slide * g_scale;
    {
        static const float bars[] = {20, 88, 20, 60};
        title_bars(TX(x + 170), TB(S_BAND_Y - 6), TB(62), 1, bars, 4, t);
    }
    plain_band(TB(S_BAND_Y), L, R, t);
    cx = b.cx;
    {
        const float y = S_BAND_Y + 118, z = 168, move = (float)g_skater.dir * 160 * (1 - e), pop = 0.55f + 0.45f * ease_back((float)((t - g_skater.t_move) / 260));
        const float flash = k->chosen ? 1 - clamp01((float)((t - g_skater.t_chosen) / 320)) : 0;
        const float nudge = 8 * (float)fabs(sin(t / 1000.0 * 4)), l0 = board_left() + 30 > 250 ? board_left() + 30 : 250, r1 = board_right() - 30 < 2440 ? board_right() - 30 : 2440;
        const float left[] = {cx - 410 - nudge, y - 50, cx - 410 - nudge, y + 50, cx - 474 - nudge, y};
        const float right[] = {cx + 510 + nudge, y - 50, cx + 510 + nudge, y + 50, cx + 574 + nudge, y};
        const float side[2][2] = {{l0, cx - 510}, {cx + 640, r1}};
        menu_tile(TX(cx - 350), TB(y - z / 2), TB(z), -1, 1, 1, flash);
        g_fade = e;
        letters(k->name[1], TX(cx - 120 + move), TB(y), TB(580), TB(128), C_INK);
        g_fade = 1;
        board_shape(left, 3, C_INK);
        board_shape(right, 3, C_INK);
        skater_emblem(&out[1], cx - 350 + z / 2, y, pop * 140, pop * 140, C_INK);
        for (int i = 0; i < 2; i++) {
            const float x0 = side[i][0], x1 = side[i][1];
            soft_box(TX(x0), TB(y - 70), TX(x1), TB(y + 70), C_INK);
            g_fade = 0.35f + 0.65f * e;
            letters_two(k->name[2 * i], TX(x0 + 170), TB(y), TB(x1 - x0 - 200), TB(58), 0xFFFFF3D9u);
            g_fade = 1;
            skater_emblem(&out[2 * i], x0 + 86, y, 118, 92, C_CYAN);
        }
    }
    g_ox -= slide * g_scale;
    turn_drawn(v0, s0, TITLE_TILT, 640, TB(S_BAND_Y + 110));
    for (int i = 0; i < 3; i++)
        out[i].x += slide * g_scale * 640 / (float)g_bw;

    title_footer("Who's hitting the streets?", k->busy ? KEYS_NONE : k->can_go_back ? KEYS_SKATER_BACK : KEYS_SKATER, 1, 1);
    screen_end();
    return 1;
}

/* ------------------------------------------------------------------ the map */

/* The areas in the game's order for the map (menu_map_area): as a heading, and for the map's labels. */
static const struct { short stage; const char *title, *label; } AREAS[] = {
    {10, "SHIBUYA TERMINAL", "Shibuya Terminal"},
    {11, "CHUO STREET", "Chuo Street"},
    {12, "DOGENZAKA HILL", "Dogenzaka Hill"},
    {13, "HIKAGE STREET", "Hikage Street"},
    {20, "ROKKAKU-DAI HEIGHTS", "Rokkaku-dai Heights"},
    {21, "SEWAGE FACILITY", "Underground Sewage Facility"},
    {22, "KIBOGAOKA HILL", "Kibogaoka Hill"},
    {23, "BOTTOM OF THE SEWAGE", "Bottom Point of the Sewage Facility"},
    {24, "FORTIFIED ZONE", "Fortified Residential Zone"},
    {30, "99TH STREET", "99th Street"},
    {31, "DINOSAURIAN SQUARE", "Sky Dinosaurian Square"},
    {32, "ROKKAKU EXPO STADIUM", "Future Site of Rokkaku Expo Stadium"},
    {33, "HIGHWAY ZERO", "Highway Zero"},
    {34, "SKYSCRAPER DISTRICT", "Skyscraper District and Pharaoh Park"},
};

static const char *area_label(int i)
{
    return i == MAP_GARAGE ? "Garage" : i >= 0 && i < (int)(sizeof AREAS / sizeof AREAS[0]) ? AREAS[i].label : NULL;
}

/* An achievement's picture, where it says the same thing here. */
static int ach_picture(int kind, int arg, int goal, int without)
{
    for (int i = 0; i < achkit_count(); i++) {
        const AchDef *d = achkit_def(i);
        if ((int)d->kind == kind && d->arg == arg && d->goal == goal && g_spr[SPR_ACH0 + i].aw)
            return SPR_ACH0 + i;
    }
    return without;
}

static int area_icon(int stage) { return ach_picture(ACH_AREA_TAGS, achkit_area_of_stage(stage), 0, SPR_PICT_TAG); }
static int soul_icon(void) { return ach_picture(ACH_SOULS, 0, 1, SPR_PICT_TAG); }

/* The drawing paper all the map's pages are on. */
static void paper_back(double t)
{
    const float L = canvas_left() - 4, R = canvas_right() + 4, step = TB(82);
    screen_back(0xFF007A82u, 0xFF00646Eu, TB(900), 0xFF00606Au, t);
    for (float x = 640 - step * ceilf((640 - L) / step); x < R; x += step)
        box(x, canvas_top() - 4, x + TB(4), canvas_bottom() + 4, 0, 0xFF006C75u);
    for (float y = TB(24); y < canvas_bottom(); y += step)
        box(L, y, R, y + TB(4), 0, 0xFF006C75u);
}

/* Where the list of what to do starts; the map has the rest. */
static float map_split(void)
{
    const float wide = board_right() - board_left();
    return board_right() - (wide < 2200 ? 740 : 920);
}

static struct {
    double last, t_in, t_move;
    int choice, dir;
} g_map;

int menu_map_back(MapPlace *p, int page)
{
    const float l = board_left() + 60, r = map_split() - 40;
    float s, cx;
    if (!g_spr[SPR_LETTERS].aw || !screen_begin())
        return 0;
    if (page)
        paper_back(now_ms());
    screen_end();
    s = (r - l) / 1420;
    s = s > 1.03f ? 1.03f : s;
    cx = (l + r) / 2;
    p->scale = s;
    p->dx = 2 * X(TX(cx)) / (float)g_bw - 1;
    p->dy = 1 - 2 * Y(TB(715)) / (float)g_bh;
    p->list_x = (X(TX(map_split() + 60)) - (float)g_bw / 2) / (float)g_bh;
    p->line_x = 2 * TB(7) * g_scale / (float)g_bw;
    p->line_y = 2 * TB(7) * g_scale / (float)g_bh;
    return 1;
}

static void picture_book(float x, float y, float z)
{
    const float cx = x + z / 2, cy = y + z / 2;
    for (int s = -1; s <= 1; s += 2) {
        const float p[] = {cx + (float)s * z * 0.03f, cy - z * 0.24f, cx + (float)s * z * 0.36f, cy - z * 0.32f,
                           cx + (float)s * z * 0.36f, cy + z * 0.22f, cx + (float)s * z * 0.03f, cy + z * 0.32f};
        soft_shape(p, 4, 0, 0, 1, C_INK);
    }
}

/* The map's names on labels, each with its middle at its place, kept left of the list and off each other. */
static void map_label(const char *s, float x, float y, int here);

static void map_labels(const MapScreen *m)
{
    float x[MAP_LABELS], y[MAP_LABELS], w[MAP_LABELS];
    const float h = TB(60);
    const char *s[MAP_LABELS];
    int n = 0, here = -1;
    for (int i = 0; i < m->labels; i++) {
        float l, r;
        if ((s[n] = area_label(m->label[i].area)) == NULL)
            continue;
        if (m->city && m->label[i].area == m->here)
            here = n;
        w[n] = text_width(FONT_SMALL, s[n]) + TB(42);
        l = canvas_left() + TB(20) + w[n] / 2, r = TX(map_split() - 20) - w[n] / 2;
        x[n] = (m->label[i].x - g_ox) / g_scale;
        x[n] = x[n] < l ? l : x[n] > r ? r : x[n];
        y[n] = (m->label[i].y - g_oy) / g_scale;
        n++;
    }
    for (int again = 0; again < 9; again++) {
        for (int i = 0; i < n; i++) { /* below the heading, which rises to the right, and the line under it */
            const float left = x[i] - w[i] / 2, end = TX(board_left() + (m->news ? 960.0f : 1100.0f));
            const float under = TB(m->news ? 344 : 280) + (TX(board_left() + 600) - left) * tanf(TITLE_TILT * 3.14159265f / 180);
            if (left < end && y[i] < under + h / 2 + TB(8))
                y[i] = under + h / 2 + TB(8);
        }
        for (int i = 0; again < 8 && i < n; i++) /* off what matters more than a name: souls, people, targets, the player */
            for (int j = 0; j < m->marks; j++) {
                const float mx = (m->mark[j].x - g_ox) / g_scale, my = (m->mark[j].y - g_oy) / g_scale, off = h / 2 + TB(18);
                if (fabsf(x[i] - mx) < w[i] / 2 + TB(12) && fabsf(y[i] - my) < off)
                    y[i] = my + (y[i] < my ? -off : off);
            }
        for (int i = 0; again < 8 && i < n; i++)
            for (int j = 0; j < i; j++)
                if (fabsf(x[i] - x[j]) < (w[i] + w[j]) / 2 && fabsf(y[i] - y[j]) < h) {
                    const float by = (h - fabsf(y[i] - y[j])) / 2 * (y[i] < y[j] ? -1.0f : 1.0f);
                    y[i] += by;
                    y[j] -= by;
                }
    }
    for (int i = 0; i < n; i++)
        map_label(s[i], x[i], y[i], i == here);
}

static void map_label(const char *s, float x, float y, int here)
{
    const float w = text_width(FONT_SMALL, s) + TB(36), h = TB(56);
    soft_box(x - w / 2, y - h / 2, x + w / 2, y + h / 2, C_INK);
    if (here)
        soft_box(x - w / 2 + TB(5), y - h / 2 + TB(5), x + w / 2 - TB(5), y + h / 2 - TB(5), C_FIELD);
    text(FONT_SMALL, x, y - g_font_px[FONT_SMALL] / g_scale / 2, 1, here ? C_INK : C_WHITE, s);
}

/* A count: "GRAFFITI SOULS  02 / 05", its numbers starting at `at`. */
static float count_line(float x, float cy, int id, const char *what, float at, const char *numbers)
{
    menu_tile(x, cy - TB(38), TB(76), id, 0, 1, 0);
    info_line(FONT_SMALL, 1.0f, x + TB(104), cy + TB(4), C_WHITE, what);
    info_line(FONT_ITEM, 1.0f, at, cy, C_FIELD, numbers);
    return at + text_width(FONT_ITEM, numbers);
}

static void count_of(char *out, size_t size, int n, int all)
{
    if (all > 0 && n <= all)
        snprintf(out, size, "%02d / %02d", n, all);
    else
        snprintf(out, size, "%d", n);
}

/* The game's scrolling line on the map, on a strip of its own under the area's name. */
static void map_news(const char *s, double t, float in)
{
    const int v0 = g_nv, s0 = g_nsv;
    const float x = board_left(), l = canvas_left(), slide = TB(1300) * (in - 1), r = TX(x + 960) + slide, k = 1.15f;
    float w, at;
    soft_box(l - 200, TB(276), r, TB(344), C_INK);
    g_tscale = k;
    w = text_width(FONT_SMALL, s);
    g_tscale = 1;
    at = r - (float)fmod(t * TB(210) / 1000, (double)(r - l + w + TB(80)));
    g_clip_x0 = X(l);
    g_clip_x1 = X(r - TB(14));
    if (g_clip_x1 > g_clip_x0)
        info_line(FONT_SMALL, k, at, TB(310), C_WHITE, s);
    g_clip_x0 = g_clip_x1 = 0;
    turn_drawn(v0, s0, TITLE_TILT, TX(x + 600), TB(196));
}

int menu_map_front(const MapScreen *m)
{
    const struct { const char *name, *help; int id; } DO[] = {
        {"CHANGE SKATER", "Switch to another skater.", game_picture(SPR_GAME_SKATER)},
        {"SAVE GAME", "Save your current progress.", game_picture(SPR_GAME_SAVE)},
        {"GG NOTEBOOK", "Check your challenges and records.", -1},
        {"BACK TO GAME", "Get back on the streets.", SPR_MENU_RESUME},
        {"RESTART MISSION", "Try this mission again from the beginning.", SPR_PICT_BOLT},
        {"START MISSION", "Hit the streets when you're ready.", SPR_MENU_RESUME},
        {"GRAFFITI", "Change the graffiti you spray.", game_picture(SPR_GAME_PICK)},
    };
    const double t = now_ms();
    const float x0 = map_split(), R = board_right() + 300, y = 410, step = m->n > 4 ? 128.0f : 140.0f; /* five just fit */
    float in, e;
    int v0, s0, n = m->n;
    char number[24];
    if (!screen_begin())
        return 0;
    if (t - g_map.last > 500) {
        memset(&g_map, 0, sizeof g_map);
        g_map.t_in = t;
        g_map.t_move = -1000;
        g_map.choice = m->choice;
    }
    if (m->choice != g_map.choice) {
        g_map.dir = (m->choice - g_map.choice + n) % n == 1 ? 1 : -1;
        g_map.choice = m->choice;
        g_map.t_move = t;
    }
    g_map.last = t;
    g_map_frame = d3d_frame();
    in = ease_out((float)((t - g_map.t_in) / 240));
    e = ease_out((float)((t - g_map.t_move) / 160));

    map_labels(m);
    if (m->city)
        page_heading("TOKYO-TO", SPR_PICT_TAG, in);
    else if (m->here >= 0 && m->here < (int)(sizeof AREAS / sizeof AREAS[0]))
        page_heading(AREAS[m->here].title, area_icon(AREAS[m->here].stage), in);
    else
        page_heading(m->here == MAP_GARAGE ? "GARAGE" : "MAP", SPR_PICT_TAG, in);

    if (m->news)
        map_news(m->news, t - g_map.t_in, in);

    if (m->counts) {
        const float x = canvas_left() + TB(64);
        if (!m->city) {
            const float at = x + TB(178) + text_width(FONT_SMALL, "GRAFFITI SOULS");
            char all_of[40];
            soft_box(x, TB(1090), at + TB(390), TB(1300), C_INK);
            count_of(number, sizeof number, m->souls, m->souls_here);
            count_line(x + TB(26), TB(1146), soul_icon(), "GRAFFITI SOULS", at, number);
            count_of(number, sizeof number, m->tags, m->tags_here);
            snprintf(all_of, sizeof all_of, "%s   %d%%", number, m->percent);
            count_line(x + TB(26), TB(1244), SPR_PICT_TAG, "GRAFFITI TAGS", at, all_of);
        }
        count_of(number, sizeof number, m->souls_all, m->souls_total);
        {
            const float at = canvas_right() - TB(40) - text_width(FONT_ITEM, number), l = at - TB(152) - text_width(FONT_SMALL, "TOTAL SOULS");
            soft_box(l - TB(18), TB(150), canvas_right() + 4, TB(250), C_INK);
            count_line(l, TB(200), soul_icon(), "TOTAL SOULS", at, number);
        }
    }

    v0 = g_nv, s0 = g_nsv; /* the list: the chosen one on the band, the rest after it in turn */
    {
        static const float bars[] = {26, 60, 20, 88, 20};
        title_bars(TX(x0 + 330), TB(y - 20), TB(62), 1, bars, 5, t);
        soft_box(TX(x0), TB(y - 14), TX(R), TB(y + 224), C_INK);
        soft_box(TX(x0 + 16), TB(y), TX(R), TB(y + 116), C_FIELD);
        soft_box(TX(x0 + 16), TB(y + 116), TX(R), TB(y + 210), 0xFFFFB217u);
        for (int i = 0; i < n; i++) {
            const int w = m->list[(m->choice + i) % n], on = m->enabled[(m->choice + i) % n];
            const float back = (float)g_map.dir * (1 - e), dim = on ? 1.0f : 0.35f;
            if (i == 0) {
                const float z = TB(150), x = TX(x0 + 50), yy = TB(y + 30);
                picture_tile(x, yy, z, DO[w].id, z * (w < 2 ? 1.0f : 0.8f), 1, 1, 0);
                if (DO[w].id < 0)
                    picture_book(x, yy, z);
                g_fade = e * (on ? 1.0f : 0.5f);
                letters(DO[w].name, TX(x0 + 250) + TB(60) * back, TB(y + 105), TX(board_right() - 50) - TX(x0 + 250), TB(104), C_INK);
                g_fade = 1;
            }
            else {
                const float yy = y + 286 + (float)(i - 1) * step + 60 * back, x = x0 + 150;
                g_fade = dim;
                soft_box(TX(x), TB(yy), TX(R), TB(yy + 118), C_INK);
                menu_tile(TX(x + 20), TB(yy + 17), TB(84), DO[w].id, 0, 1, 0);
                g_fade = dim;
                if (DO[w].id < 0)
                    picture_book(TX(x + 20), TB(yy + 17), TB(84));
                letters(DO[w].name, TX(x + 140), TB(yy + 59), TX(board_right() - 50) - TX(x + 140), TB(52), 0xFFFFF3D9u);
                g_fade = 1;
            }
        }
    }
    if (m->kind > 0 && m->kind <= 5) { /* what kind of mission it is, after them */
        static const char *const KIND[5] = {"CITY RUSH", "BALL HOG", "FLAG", "GRAFFITI WARS", "TAGGER'S TAG"};
        const float yy = y + 286 + (float)(n - 1) * step + 24, x = x0 + 150;
        soft_box(TX(x), TB(yy), TX(R), TB(yy + 118), C_INK);
        menu_tile(TX(x + 20), TB(yy + 17), TB(84), SPR_VS_MISSION + m->kind - 1, 0, 1, 0);
        letters(KIND[m->kind - 1], TX(x + 140), TB(yy + 59), TX(board_right() - 50) - TX(x + 140), TB(60), C_FIELD);
    }
    turn_drawn(v0, s0, TITLE_TILT, TX(x0 + 360), TB(720));
    for (int i = v0; i < g_nv; i++)
        g_v[i].x += TB(1100) * (1 - in) * g_scale;
    for (int i = s0; i < g_nsv; i++)
        g_sv[i].x += TB(1100) * (1 - in) * g_scale;

    g_map_hints = (m->can_change ? m->city ? 2 : 1 : 0) | (m->city ? 0 : 4);
    title_footer(DO[m->list[m->choice]].help, m->list[0] == 5 ? KEYS_BRIEF : KEYS_MAP, 1, e);
    screen_end();
    return 1;
}

/* ------------------------------------------------------------------ the GG notebook */

int menu_notebook_draw(const NotebookScreen *b)
{
    static double last, t_in, t_move;
    static int page;
    const double t = now_ms();
    const float wide = board_right() - board_left(), w = wide < 2200 ? 1640.0f : 1800.0f, l = 1280 - w / 2, r = 1280 + w / 2;
    float in, e, y = 390;
    int v0, s0;
    if (!g_spr[SPR_LETTERS].aw || b->area < 0 || b->area >= (int)(sizeof AREAS / sizeof AREAS[0]) || !screen_begin())
        return 0;
    if (t - last > 500) {
        t_in = t;
        t_move = -1000;
        page = b->area;
    }
    if (page != b->area) {
        page = b->area;
        t_move = t;
    }
    last = t;
    in = ease_out((float)((t - t_in) / 240));
    e = ease_out((float)((t - t_move) / 180));
    paper_back(t);
    page_heading(AREAS[b->area].title, area_icon(AREAS[b->area].stage), in * e);
    info_line(FONT_ITEM, 1.0f, canvas_right() - TB(64) - text_width(FONT_ITEM, "GG Notebook"), TB(200), C_FIELD, "GG Notebook");
    v0 = g_nv, s0 = g_nsv;
    for (int i = 0; i < NOTEBOOK_LINES; i++) {
        const int done = b->done[i];
        const float h = i ? 100.0f : 124.0f, cy = y + h / 2;
        if (!b->text[i][0]) {
            if (i)
                y += h + 14;
            continue;
        }
        if (i < 2) {
            letters(i ? "STREET CHALLENGES" : "GRAFFITI", TX(l), TB(y + 4), TB(w), TB(52), 0xFFFFF3D9u);
            y += 50;
        }
        soft_box(TX(l), TB(y), TX(r), TB(y + h), C_INK);
        if (done) {
            soft_box(TX(r - 330), TB(y + 8), TX(r - 8), TB(y + h - 8), C_FIELD);
            letters("CLEARED", TX(r - 300), TB(y + h / 2), TB(264), TB(50), C_INK);
        }
        menu_tile(TX(l + 18), TB(y + h / 2 - 35), TB(70), i ? SPR_PICT_BOLT : SPR_PICT_SPRAY, done, 1, 0);
        info_line(FONT_SMALL, 1.25f, TX(l + 120), TB(y + h / 2), done ? 0xFF8FA0A4u : C_WHITE, b->text[i]);
        (void)cy;
        y += h + (i ? 14 : 60);
    }
    for (int i = v0; i < g_nv; i++)
        g_v[i].x += TB(500) * (1 - in * e) * g_scale;
    for (int i = s0; i < g_nsv; i++)
        g_sv[i].x += TB(500) * (1 - in * e) * g_scale;
    if (b->arrows) {
        const float n = 10 * (float)fabs(sin(t / 1000.0 * 4)), a = l - 60 - n, c = r + 60 + n;
        const float left[] = {a, 670, a, 790, a - 76, 730}, right[] = {c, 670, c, 790, c + 76, 730};
        board_frame(left, 3, 14, C_INK);
        board_frame(right, 3, 14, C_INK);
        board_shape(left, 3, C_FIELD);
        board_shape(right, 3, C_FIELD);
    }
    g_map_hints = b->arrows ? 8 : 0;
    title_footer("Check your challenges and records.", KEYS_BOOK, 1, 1);
    screen_end();
    return 1;
}

/* ------------------------------------------------------------------ change skater, from the map */

int menu_grid_draw(const GridScreen *k, SkaterEmblem out[GRID_SLOTS + 1])
{
    static double last, t_in, t_move;
    static int sel;
    const double t = now_ms();
    const float wide = board_right() - board_left(), w = wide < 2200 ? 1780.0f : 2200.0f, l = 1280 - w / 2, cw = w / 4;
    const float L = canvas_left() - 200, R = canvas_right() + 200;
    float in, e;
    int v0, s0;
    if (!g_spr[SPR_LETTERS].aw || k->sel < 0 || k->sel >= GRID_SLOTS || !screen_begin())
        return 0;
    if (t - last > 500) {
        t_in = t;
        t_move = -1000;
        sel = k->sel;
    }
    if (sel != k->sel) {
        sel = k->sel;
        t_move = t;
    }
    last = t;
    in = ease_out((float)((t - t_in) / 240));
    e = ease_out((float)((t - t_move) / 180));
    memset(out, 0, (GRID_SLOTS + 1) * sizeof out[0]);
    paper_back(t);
    page_heading("CHANGE SKATER", game_picture(SPR_GAME_SKATER), in);
    for (int i = 0; i < GRID_SLOTS; i++) {
        const float x0 = l + cw * (float)(i % 4), x1 = x0 + cw - 16, y = 312 + 116 * (float)(i / 4), h = 102;
        const int on = i == k->sel, there = k->name[i] != NULL;
        if (on) {
            const float g = 8 + 4 * sinf((float)fmod(t / 1000.0, 6283.1853) * 5);
            soft_box(TX(x0 - g), TB(y - g), TX(x1 + g), TB(y + h + g), C_CYAN);
        }
        g_fade = there ? 1.0f : 0.4f;
        soft_box(TX(x0), TB(y), TX(x1), TB(y + h), on ? C_WHITE : C_INK);
        g_fade = 1;
        if (!there)
            continue;
        out[i].x = X(TX(x0 + 80)) * 640 / (float)g_bw;
        out[i].y = Y(TB(y + h / 2)) * 480 / (float)g_bh;
        out[i].w = TB(116) * g_scale * 480 / (float)g_bh;
        out[i].h = TB(72) * g_scale * 480 / (float)g_bh;
        out[i].colour = on ? C_INK : k->open[i] ? C_CYAN : 0xFF4A5256u;
        info_line(FONT_SMALL, 1.2f, TX(x0 + 160), TB(y + h / 2), on ? C_INK : k->open[i] ? C_WHITE : 0xFF7A8488u, k->name[i]);
    }
    v0 = g_nv, s0 = g_nsv;
    plain_band(TB(S_BAND_Y), L, R, t);
    menu_tile(TX(660), TB(S_BAND_Y + 34), TB(168), -1, 1, 1, 0);
    if (k->name[k->sel]) {
        const float pop = 0.55f + 0.45f * ease_back((float)((t - t_move) / 260));
        char name[32];
        strcpy_s(name, sizeof name, k->name[k->sel]);
        CharUpperA(name);
        g_fade = e;
        letters(name, TX(890) + TB(90) * (1 - e), TB(S_BAND_Y + 118), TB(900), TB(128), C_INK);
        g_fade = 1;
        skater_emblem(&out[GRID_SLOTS], 744, S_BAND_Y + 118, pop * 140, pop * 140, C_INK);
    }
    turn_drawn(v0, s0, TITLE_TILT, 640, TB(S_BAND_Y + 110));
    g_map_hints = 0;
    title_footer("Who's hitting the streets?", KEYS_SKATER_BACK, 1, 1);
    screen_end();
    return 1;
}

/* ------------------------------------------------------------------ the Garage's menus */

typedef struct GarageAnim { double last, t_in, t_move; int sel, dir; } GarageAnim;

/* A page's movements: `in` as it comes up, `e` since its choice last changed (both 0 to 1). */
static void garage_anim(GarageAnim *a, int sel, double t, float *in, float *e)
{
    if (t - a->last > 200) {
        a->t_in = t;
        a->t_move = -1000;
        a->sel = sel;
    }
    if (sel != a->sel) {
        a->dir = sel > a->sel ? 1 : -1;
        a->sel = sel;
        a->t_move = t;
    }
    a->last = t;
    *in = ease_out((float)((t - a->t_in) / 240));
    *e = ease_out((float)((t - a->t_move) / 160));
}

/* The yellow page they're all on, with the crossed circle and the arrows at the bottom. */
static void garage_back(double t, int arrows)
{
    const float cx = board_left() + 210, cy = 1190, r = 68, spin = (float)fmod(t / 1000.0 * 0.6, 6.2831853);
    const float dx = cosf(spin) * r, dy = sinf(spin) * r;
    screen_back(C_FIELD, C_ORANGE, TB(760), C_ORANGE, t);
    for (int i = 0; i < 48; i++) {
        const float a = 6.2831853f * (float)i / 48, b = 6.2831853f * (float)(i + 1) / 48;
        soft_line(TX(cx + r * cosf(a)), TB(cy + r * sinf(a)), TX(cx + r * cosf(b)), TB(cy + r * sinf(b)), TB(8), 0, 0, 1, C_FIELD);
    }
    soft_line(TX(cx - dx), TB(cy - dy), TX(cx + dx), TB(cy + dy), TB(8), 0, 0, 1, C_FIELD);
    if (arrows)
        run_arrows(TX(cx + 180), TB(cy), TB(130), 6, t, C_FIELD);
}

/* What was drawn since v0 / s0, turned with the page and still `away` board units off to the right. */
static void garage_lean(int v0, int s0, float cy, float away)
{
    turn_drawn(v0, s0, TITLE_TILT, 640, TB(cy));
    for (int i = v0; i < g_nv; i++)
        g_v[i].x += TB(away) * g_scale;
    for (int i = s0; i < g_nsv; i++)
        g_sv[i].x += TB(away) * g_scale;
}

/* Over the title's views of the city: a small strip where the game says "Please press Start to begin". */
int menu_demo_draw(void)
{
    static double t_in, last;
    const double t = now_ms();
    const float L = board_left(), cap = 40, pulse = 0.5f + 0.5f * cosf((float)(t / 1000.0) * 6.2831853f / 2.4f);
    float in, x, w;
    int v0, s0, icon;
    if (!g_settings.title_menu || !DEV || !ready() || !g_spr[SPR_LETTERS].aw || photo_active() || !d3d_begin_overlay())
        return 0;
    g_fade = 1, g_italic = 0, g_tscale = 1;
    if (t - last > 500)
        t_in = t;
    last = t;
    in = ease_out((float)((t - t_in) / 260));
    v0 = g_nv, s0 = g_nsv;
    icon = pad_connected() ? bind_icon(g_settings.binds.pad[ACT_MAP]) : -1;
    w = 64 + (icon >= 0 ? button_width(icon, TB(56)) * 1.5f + 24 : 0) + letters_wide("PRESS START") * cap + 56;
    x = L - (w + 60) * (1 - in);
    soft_box(TX(x) - 60, TB(110), TX(x + w), TB(206), C_INK);
    soft_box(TX(x) - 60, TB(206), TX(x + w), TB(214), C_FIELD);
    x += 64;
    if (icon >= 0)
        x += button_icon(icon, TX(x), TB(130), TB(56)) * 1.5f + 24;
    g_fade = 0.55f + 0.45f * pulse;
    letters("PRESS START", TX(x), TB(158), TB(2000), TB(cap), C_WHITE);
    g_fade = 1;
    garage_lean(v0, s0, 160, 0);
    screen_end();
    return 1;
}

/* The black strip the tiles are on. */
static void garage_strip(float y0, float y1)
{
    const float L = canvas_left() - 300, R = canvas_right() + 300;
    soft_box(L, TB(y0), R, TB(y1), C_INK);
    soft_box(L, TB(y0 + 18), R, TB(y0 + 28), C_FIELD);
    soft_box(L, TB(y1 - 28), R, TB(y1 - 18), C_FIELD);
}

int menu_garage_rail(int page, int sel, unsigned open)
{
    typedef struct { const char *name, *help; int id; } Tile;
    static const struct { const char *title; int id, n; Tile tile[6]; } PAGES[GARAGE_RAILS] = {
        {"GARAGE", SPR_PICT_TAG, 6, {
            {"SYSTEM", "Save your game and change its settings.", SPR_GAME_SYSTEM},
            {"CHANGE SKATER", "Switch to another skater.", SPR_GAME_SKATER},
            {"PRACTICE", "Roboy will teach you the basics.", SPR_GAME_PRACTICE},
            {"GRAFFITI", "Pick, create and edit your graffiti.", SPR_GAME_GRAFFITI},
            {"SOUND", "Change the music in the Garage.", SPR_GAME_SOUND},
            {"TEST RUN", "Try out the challenges of Tokyo-to.", SPR_GAME_RUN}}},
        {"SYSTEM", SPR_GAME_SYSTEM, 2, {
            {"SAVE GAME", "Save your current progress.", SPR_GAME_SAVE},
            {"OPTIONS", "Change the vibration and the volume.", SPR_GAME_OPTIONS}}},
        {"GRAFFITI", SPR_GAME_GRAFFITI, 3, {
            {"PICK", "Choose the graffiti you spray.", SPR_GAME_PICK},
            {"CREATE", "Create your own graffiti.", SPR_GAME_CREATE},
            {"EDIT", "Change the graffiti you've made.", SPR_GAME_EDIT}}},
        {"TEST RUN", SPR_GAME_RUN, 4, {
            {"JET GRAFFITI", "Spray every tag before the time runs out.", SPR_GAME_JETGRAFFITI},
            {"JET TECH", "Score as many points as you can.", SPR_GAME_JETTECH},
            {"JET DASH", "Race round the course.", SPR_GAME_JETDASH},
            {"JET FLAG", "Be the first to the flags.", SPR_GAME_JETFLAG}}},
    };
    static GarageAnim anim[GARAGE_RAILS];
    const double t = now_ms();
    const float wide = board_right() - board_left(), step = (wide - 420) / 5 < 384 ? (wide - 420) / 5 : 384.0f, x0 = 1280 - step * 2.5f, cy = 615;
    const Tile *c;
    float in, e, pop;
    int v0, s0, id, n;
    if (page < 0 || page >= GARAGE_RAILS || sel < 0 || sel >= PAGES[page].n || !g_spr[SPR_LETTERS].aw || !screen_begin())
        return 0;
    n = PAGES[page].n;
    c = &PAGES[page].tile[sel];
    garage_anim(&anim[page], sel, t, &in, &e);
    garage_back(t, 1);
    id = PAGES[page].id;
    page_heading(PAGES[page].title, id >= SPR_GAME_SYSTEM ? game_picture(id) : id, in);

    v0 = g_nv, s0 = g_nsv;
    garage_strip(470, 760);
    pop = 0.6f + 0.4f * ease_back((float)((t - anim[page].t_move) / 260));
    for (int i = 0; i < n; i++) {
        const int on = i == sel, can = open >> i & 1;
        const float z = on ? 300 * pop : 190, x = x0 + step * (float)i;
        menu_tile(TX(x - z / 2), TB(cy - z / 2), TB(z), game_picture(PAGES[page].tile[i].id), on, can ? 1.0f : 0.4f, 0);
    }
    {
        const int can = open >> sel & 1;
        const float most = TB(wide - 260), h = letters_height(c->name, most, TB(130)), w = letters_wide(c->name) * h * 1.5f;
        float x = x0 + step * (float)sel - 150;
        if (x + w + 90 > board_right() - 40)
            x = board_right() - 130 - w;
        x += 90 * (float)anim[page].dir * (1 - e);
        g_fade = e;
        soft_box(TX(x), TB(830), TX(x + w + 90), TB(1010), C_INK);
        letters(c->name, TX(x + 45), TB(920), most, h, can ? C_FIELD : 0xFF7A8488u);
        g_fade = 1;
    }
    garage_lean(v0, s0, 700, (wide + 400) * (1 - in));
    title_footer(open >> sel & 1 ? c->help : "Not unlocked yet.", KEYS_SKATER_BACK, 1, e);
    screen_end();
    return 1;
}

int menu_garage_options(int row, int vibration, float music, float effects)
{
    static const struct { const char *name, *help; int id; } ROWS[3] = {
        {"VIBRATION", "Whether the controller shakes.", SPR_GAME_VIBRATION},
        {"MUSIC", "How loud the music is.", SPR_GAME_MUSIC},
        {"SOUND EFFECTS", "How loud everything else is.", SPR_GAME_EFFECTS},
    };
    static GarageAnim anim;
    const double t = now_ms();
    const float R = board_right() + 400, wide = board_right() - board_left(), k = wide < 2200 ? 0.78f : 1.0f; /* 4:3 is narrower */
    const float x1 = board_right() - 160, bars = x1 - 980 * k;
    float in, e;
    int v0, s0;
    if (row < 0 || row > 2 || !g_spr[SPR_LETTERS].aw || !screen_begin())
        return 0;
    garage_anim(&anim, row, t, &in, &e);
    garage_back(t, 0);
    page_heading("OPTIONS", game_picture(SPR_GAME_OPTIONS), in);
    v0 = g_nv, s0 = g_nsv;
    for (int i = 0; i < 3; i++) {
        const int on = i == row;
        const float y = 390 + 262 * (float)i, x = board_left() + 300 * k - (on ? 80 * k * e : 0), cy = y + 100, z = on ? 140.0f : 116.0f;
        const float value = i == 1 ? clamp01(music) : clamp01(effects), h = on ? 92.0f : 66.0f;
        soft_box(TX(x - 16), TB(y - 16), TX(R), TB(y + 216), C_INK);
        if (on) {
            soft_box(TX(x), TB(y), TX(R), TB(y + 200), C_FIELD);
            box(TX(x), TB(y + 110), TX(R), TB(y + 200), 0, 0xFFF9B216u);
        }
        menu_tile(TX(x + 130 * k - z / 2), TB(cy - z / 2), TB(z), game_picture(ROWS[i].id), on, 1, 0);
        letters(ROWS[i].name, TX(x + 250 * k), TB(cy), TX(bars - 40) - TX(x + 250 * k), TB(h), on ? C_INK : 0xFFFFF3D9u);
        if (i == 0) {
            for (int j = 0; j < 2; j++) {
                const float a = bars + 260 * k * (float)j, w = 220 * k;
                const char *word = j ? "ON" : "OFF";
                const int lit = j == (vibration != 0);
                soft_box(TX(a), TB(cy - 56), TX(a + w), TB(cy + 56), lit ? on ? C_INK : C_CYAN : on ? 0xFFD67A0Au : 0xFF34383Au);
                letters(word, TX(a + w / 2) - letters_wide(word) * TB(52) / 2, TB(cy), TB(400), TB(52), lit ? on ? C_FIELD : C_INK : on ? 0xFF8A4F08u : 0xFF82827Du);
            }
        }
        else {
            char percent[8];
            for (int j = 0; j < 10; j++) {
                const float full = clamp01(value * 10 - (float)j), a = bars + 80 * k * (float)j, w = 66 * k;
                soft_box(TX(a), TB(cy - 56), TX(a + w), TB(cy + 56), on ? 0xFFD67A0Au : 0xFF34383Au);
                if (full > 0)
                    soft_box(TX(a), TB(cy - 56), TX(a + w * full), TB(cy + 56), on ? C_INK : C_CYAN);
            }
            snprintf(percent, sizeof percent, "%d%%", (int)(value * 100 + 0.5f));
            info_line(FONT_SMALL, 1.5f, TX(bars + 822 * k), TB(cy), on ? C_INK : 0xFFFFF3D9u, percent);
        }
    }
    garage_lean(v0, s0, 700, (wide + 400) * (1 - in));
    title_footer(ROWS[row].help, KEYS_OPTIONS, 1, e);
    screen_end();
    return 1;
}

int menu_garage_practice(int sel, const int state[PRACTICE_LESSONS])
{
    static const struct { const char *name, *more; } LESSON[PRACTICE_LESSONS] = {
        {"BASIC CONTROLS", ""}, {"COP BATTLE", "Beginner"}, {"TURNING", ""}, {"WALLRIDE", ""}, {"PHONE POLE GRIND", ""},
        {"COP BATTLE", "A Step Up"}, {"DRAWING GRAFFITI", "A Step Up"}, {"GRIND COMBOS", ""}, {"MYSTERY TAPES", ""}, {"HALFPIPE", ""},
        {"PHONE POLE GRIND", "A Step Up"}, {"LOCK DASH", ""}, {"COMBO AIR", ""},
    };
    static GarageAnim anim;
    const double t = now_ms();
    const float wide = board_right() - board_left(), step = (wide - 320) / 12 < 184 ? (wide - 320) / 12 : 184.0f, x0 = 1280 - step * 6 + 6, k = step / 184;
    const float l = 560, r = 2170, cy = 535;
    char number[24];
    float in, e, pop;
    int v0, s0, can;
    if (sel < 0 || sel >= PRACTICE_LESSONS || !g_spr[SPR_LETTERS].aw || !screen_begin())
        return 0;
    garage_anim(&anim, sel, t, &in, &e);
    garage_back(t, 0);
    page_heading("PRACTICE", game_picture(SPR_GAME_PRACTICE), in);
    v0 = g_nv, s0 = g_nsv;
    garage_strip(430, 640);
    pop = 0.6f + 0.4f * ease_back((float)((t - anim.t_move) / 260));
    for (int i = 0; i < PRACTICE_LESSONS; i++) {
        const int on = i == sel, there = state[i] == 0 || state[i] == 1;
        const float z = (on ? 170 * pop : 116) * k, x = x0 + step * (float)i, h = z * 0.42f;
        menu_tile(TX(x - z / 2), TB(cy - z / 2), TB(z), -1, on, there ? 1.0f : 0.35f, 0);
        snprintf(number, sizeof number, "%d", i + 1);
        letters(number, TX(x) - letters_wide(number) * TB(h) / 2, TB(cy), TB(z), TB(h), C_INK);
        if (state[i] == 0 && !on) {
            const float a = x - 10 * k, w = 86 * k;
            soft_box(TX(a), TB(cy - 72), TX(a + w), TB(cy - 40), C_FIELD);
            info_line(FONT_SMALL, 0.72f * k, TX(a + w / 2) - text_width(FONT_SMALL, "NEW") * 0.36f * k, TB(cy - 56), C_INK, "NEW");
        }
    }
    can = state[sel] == 0 || state[sel] == 1;
    soft_box(TX(l), TB(730), TX(r), TB(1190), C_INK); /* the television */
    soft_box(TX(l + 140), TB(764), TX(r - 34), TB(1156), can ? 0xFF007A6Au : 0xFF23292Cu);
    for (float y = 772; y < 1150 && can; y += 14)
        box(TX(l + 140), TB(y), TX(r - 34), TB(y + 4), 0, 0xFF007062u);
    if (can) { /* the picture rolls through */
        const float roll = 764 + (float)fmod(t / 2600.0, 1.0) * 340;
        box(TX(l + 140), TB(roll), TX(r - 34), TB(roll + 50), 0, 0x18FFFFFFu);
    }
    soft_disc(TX(l + 70), TB(820), TB(30), 0, 0, 1, 0xFF3C3E40u);
    soft_disc(TX(l + 70), TB(900), TB(30), 0, 0, 1, 0xFF3C3E40u);
    for (int i = 0; i < 7; i++)
        soft_box(TX(l + 34), TB(980 + 26 * (float)i), TX(l + 106), TB(990 + 26 * (float)i), 0xFF3C3E40u);
    g_fade = e;
    snprintf(number, sizeof number, "LESSON %d", sel + 1);
    info_line(FONT_SMALL, 1.3f, TX(l + 200), TB(840), can ? C_FIELD : 0xFF7A8488u, number);
    letters(can ? LESSON[sel].name : "LOCKED", TX(l + 200), TB(950), TB(r - l - 290), TB(110), can ? C_WHITE : 0xFF7A8488u);
    if (can)
        info_line(FONT_SMALL, 1.5f, TX(l + 200), TB(1074), 0xFFFFF3D9u, LESSON[sel].more);
    g_fade = 1;
    garage_lean(v0, s0, 700, (wide + 400) * (1 - in));
    title_footer("Roboy will teach you the basics.", KEYS_SKATER_BACK, 1, 1);
    screen_end();
    return 1;
}

/* The game's words ("LINE $n(more)") as lines without the marks; returns how many. */
static int garage_lines(const char *s, char out[3][40])
{
    int n = 0;
    while (*s && n < 3) {
        const char *end = strstr(s, "$n");
        size_t len = end ? (size_t)(end - s) : strlen(s);
        const char *next = s + len + (end ? 2 : 0);
        while (len && *s == ' ')
            s++, len--;
        while (len && s[len - 1] == ' ')
            len--;
        if (len > 39)
            len = 39;
        if (len) {
            memcpy(out[n], s, len);
            out[n++][len] = 0;
        }
        s = next;
    }
    return n;
}

static void turntable(float cx, float cy, float k, double t, int playing)
{
    const float X0 = cx - 130 * k, Y0 = cy - 20 * k, turn = playing ? (float)fmod(t / 1000.0 * 200, 360) : 0; /* 33 a minute */
    const float px = cx + 360 * k, py = cy - 210 * k, ex = cx + (playing ? 330 : 372) * k, ey = cy + 90 * k, hx = cx + (playing ? 140 : 300) * k, hy = cy + (playing ? 150 : 236) * k;
    int v0, s0;
    soft_box(TX(cx - 520 * k), TB(cy - 330 * k), TX(cx + 520 * k), TB(cy + 330 * k), 0xFFEF960Cu);
    soft_box(TX(cx - 540 * k), TB(cy - 350 * k), TX(cx + 500 * k), TB(cy + 310 * k), C_INK);
    soft_box(TX(cx - 520 * k), TB(cy - 330 * k), TX(cx + 480 * k), TB(cy + 290 * k), C_FIELD);
    soft_disc(TX(X0), TB(Y0), TB(300 * k), 0, 0, 1, 0xFFF9B216u);
    soft_disc(TX(X0), TB(Y0), TB(280 * k), 0, 0, 1, C_INK);
    for (int i = 0; i < 4; i++) {
        soft_disc(TX(X0), TB(Y0), TB((250 - 30 * (float)i) * k), 0, 0, 1, 0xFF2C2E30u);
        soft_disc(TX(X0), TB(Y0), TB((246 - 30 * (float)i) * k), 0, 0, 1, C_INK);
    }
    v0 = g_nv, s0 = g_nsv;
    for (int s = -1; s <= 1; s += 2) { /* the light on it */
        const float a = 0.5f + (s > 0 ? 3.14159265f : 0), b = a + 0.22f, r0 = 120 * k, r1 = 270 * k;
        const float p[] = {X0 + r0 * cosf(a), Y0 + r0 * sinf(a), X0 + r1 * cosf(a), Y0 + r1 * sinf(a), X0 + r1 * cosf(b), Y0 + r1 * sinf(b), X0 + r0 * cosf(b), Y0 + r0 * sinf(b)};
        board_shape(p, 4, 0x20FFFFFFu);
    }
    soft_disc(TX(X0), TB(Y0), TB(105 * k), 0, 0, 1, 0xFFE23426u);
    letters("REJET", TX(X0) - letters_wide("REJET") * TB(38 * k) / 2, TB(Y0 - 46 * k), TB(400), TB(38 * k), C_FIELD);
    letters("132 FM", TX(X0) - letters_wide("132 FM") * TB(24 * k) / 2, TB(Y0 + 48 * k), TB(400), TB(24 * k), C_FIELD);
    soft_disc(TX(X0), TB(Y0), TB(12 * k), 0, 0, 1, C_INK);
    turn_drawn(v0, s0, -turn, TX(X0), TB(Y0));
    soft_disc(TX(px), TB(py), TB(82 * k), 0, 0, 1, C_INK); /* the arm */
    soft_disc(TX(px), TB(py), TB(72 * k), 0, 0, 1, 0xFFF9B216u);
    soft_line(TX(px), TB(py), TX(ex), TB(ey), TB(34 * k), 0, 0, 1, C_INK);
    soft_line(TX(ex), TB(ey), TX(hx), TB(hy), TB(34 * k), 0, 0, 1, C_INK);
    soft_disc(TX(ex), TB(ey), TB(17 * k), 0, 0, 1, C_INK);
    soft_line(TX(px), TB(py), TX(ex), TB(ey), TB(14 * k), 0, 0, 1, C_WHITE);
    soft_line(TX(ex), TB(ey), TX(hx), TB(hy), TB(14 * k), 0, 0, 1, C_WHITE);
    soft_box(TX(hx - 60 * k), TB(hy - 30 * k), TX(hx + 30 * k), TB(hy + 30 * k), C_INK);
    soft_disc(TX(px), TB(py), TB(26 * k), 0, 0, 1, C_INK);
    soft_box(TX(cx - 480 * k), TB(cy + 226 * k), TX(cx - 420 * k), TB(cy + 262 * k), C_INK);
}

int menu_garage_sound(int track, int number, int tracks, int playing, const char *title, const char *artist)
{
    static GarageAnim anim;
    const double t = now_ms();
    const float wide = board_right() - board_left(), k = wide < 2200 ? 0.78f : 1.0f, L = board_left(), r = L + 1140 * k, x = L + 180 * k;
    char line[3][40], who[128] = "", text_[16], words[128];
    const char *amp;
    float in, e, y = 670, nudge;
    int v0, s0, n;
    if (!g_spr[SPR_LETTERS].aw || !title || !artist || !screen_begin())
        return 0;
    garage_anim(&anim, track, t, &in, &e);
    garage_back(t, 0);
    page_heading("SOUND", game_picture(SPR_GAME_SOUND), in);
    v0 = g_nv, s0 = g_nsv;
    turntable(board_right() - 710 * k, 740, 1.02f * k, t, playing);
    garage_lean(v0, s0, 740, wide * (1 - in));
    v0 = g_nv, s0 = g_nsv;
    soft_box(canvas_left() - 300, TB(440), TX(r), TB(1010), C_INK);
    soft_box(canvas_left() - 300, TB(452), TX(r), TB(462), C_FIELD);
    soft_box(canvas_left() - 300, TB(988), TX(r), TB(998), C_FIELD);
    nudge = 8 * (float)fabs(sin(t / 1000.0 * 4));
    {
        const float a = x + 330 * k; /* clear of the crossed circle */
        const float up[] = {a - 40, 400 - nudge, a + 40, 400 - nudge, a, 350 - nudge}, down[] = {a - 40, 1050 + nudge, a + 40, 1050 + nudge, a, 1100 + nudge};
        board_shape(up, 3, C_INK);
        board_shape(down, 3, C_INK);
    }
    g_fade = e;
    info_line(FONT_SMALL, 1.3f, TX(x), TB(540), C_CYAN, "TRACK");
    snprintf(text_, sizeof text_, "%02d", number);
    {
        const float at = TX(x) + text_width(FONT_SMALL, "TRACK") * 1.3f + TB(28), w = letters(text_, at, TB(538), TB(300), TB(74), C_WHITE);
        snprintf(text_, sizeof text_, "/ %d", tracks);
        info_line(FONT_SMALL, 1.2f, at + w + TB(24), TB(544), 0xFF969691u, text_);
        if (playing) {
            const float px = TX(r) - TB(60) - text_width(FONT_SMALL, "PLAYING") * 1.1f;
            info_line(FONT_SMALL, 1.1f, px, TB(540), C_FIELD, "PLAYING");
        }
    }
    amp = strchr(title, '&'); /* not in the lettering */
    snprintf(words, sizeof words, "%.*s%s%s", amp ? (int)(amp - title) : 100, title, amp ? "AND" : "", amp ? amp + 1 : "");
    n = garage_lines(words, line);
    if (n == 3 && line[1][0] == '(') { /* "(Love Love Super / Dimension Mix)" */
        strcat_s(line[1], sizeof line[1], " ");
        strcat_s(line[1], sizeof line[1], line[2]);
        n = 2;
    }
    for (int i = 0; i < n; i++) {
        const float most = TX(r - 60) - TX(x);
        if (line[i][0] != '(') {
            CharUpperA(line[i]);
            if ((n == 1 || line[1][0] == '(') && i == 0 && letters_height(line[i], most, TB(84)) < TB(72) && strchr(line[i], ' ')) { /* a long one on two lines */
                char *cut = line[i] + strlen(line[i]) / 2, *a = cut, *b = cut;
                while (a > line[i] && *a != ' ')
                    a--;
                while (*b && *b != ' ')
                    b++;
                cut = a > line[i] && (!*b || cut - a <= b - cut) ? a : b;
                *cut = 0;
                letters(line[i], TX(x), TB(y), most, TB(84), C_FIELD);
                y += 106;
                letters(cut + 1, TX(x), TB(y), most, TB(84), C_FIELD);
            }
            else
                letters(line[i], TX(x), TB(y), most, TB(84), C_FIELD);
            y += 100;
        }
        else { /* "(D.S.Remix)" */
            char *s = line[i];
            while (*s == '(')
                s++;
            if (*s && s[strlen(s) - 1] == ')')
                s[strlen(s) - 1] = 0;
            info_line(FONT_SMALL, 1.35f, TX(x), TB(y - 6), C_WHITE, s);
            y += 56;
        }
    }
    n = garage_lines(artist, line);
    for (int i = 0; i < n; i++) {
        if (i)
            strcat_s(who, sizeof who, " ");
        strcat_s(who, sizeof who, line[i]);
    }
    {
        float size = 1.2f, w = text_width(FONT_SMALL, who), most = TX(r - 60) - TX(x);
        if (w * size > most)
            size = most / w;
        info_line(FONT_SMALL, size, TX(x), TB(y > 930 ? 950 : 930), 0xFFFFF3D9u, who);
    }
    g_fade = 1;
    garage_lean(v0, s0, 740, -(wide + 400) * (1 - in));
    title_footer("Choose what plays in the Garage.", KEYS_SOUND, 1, 1);
    screen_end();
    return 1;
}

/* ------------------------------------------------------------------ the Garage: pick graffiti */

/* Part of a sprite (u0..u1, v0..v1 of it) over a box on the canvas. */
static void sprite_piece(int id, float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, DWORD c)
{
    Vertex *v = g_sv + g_nsv;
    const int n = g_nsv;
    if (!sprite_part(id, x0, y0, 1, 0, 1, c) || g_nsv != n + 6)
        return;
    for (int i = 0; i < 6; i++) {
        const int right = i == 1 || i == 3 || i == 4, low = i == 2 || i == 4 || i == 5;
        v[i].x = X(right ? x1 : x0) - 0.5f;
        v[i].y = Y(low ? y1 : y0) - 0.5f;
        v[i].u = ((float)g_spr[id].ax + (right ? u1 : u0) * (float)g_spr[id].aw) / g_spr_size;
        v[i].v = ((float)g_spr[id].ay + (low ? v1 : v0) * (float)g_spr[id].ah) / g_spr_size;
    }
}

#define C_WALL 0xFFA9A59Au /* concrete, behind a design */
static const float PICK_WIDE[PICK_SIZES] = {1, 1, 1.5f, 2, 4}; /* a design's width, in heights */

/* Where the design in use goes, in board units: top right, under the heading where the screen is narrow. */
static void pick_frame(int size, float f[4])
{
    const float wide = board_right() - board_left(), right = board_right() - 110, room = wide - 110 - 1290;
    float h = 384, w = h * PICK_WIDE[size];
    f[1] = 110;
    if (room < 500) {
        f[1] = 320;
        h = 330;
        w = h * PICK_WIDE[size];
    }
    else if (w > room) {
        w = room;
        h = w / PICK_WIDE[size];
    }
    f[0] = right - w;
    f[2] = right;
    f[3] = f[1] + h;
}

float menu_garage_pick_place(int size, float *x, float *y, float *height)
{
    const float cw = canvas_right() - canvas_left(), ch = canvas_bottom() - canvas_top(), k = 480 / ch;
    float f[4];
    pick_frame(size, f);
    *x = 320 + (TX(f[0]) - 640) * k;
    *y = (TB(f[1]) - canvas_top()) * k;
    *height = TB(f[3] - f[1]) * k;
    return cw / ch / (4.0f / 3);
}

/* A question (`no` 0 or 1, the answer under the cursor) or a message (-1), on a band over everything. */
/* The same, `down` board units lower; over a talk it leaves the picture bright. */
static void answers_band_at(const char *title, const char *say, const char *const *words, int n, int sel, float down, int dim)
{
    int v0, s0;
    const double t = now_ms();
    const float L = board_left(), R = board_right(), wide = R - L, k = wide < 2200 ? 0.78f : 1.0f, x = L + (n > 2 ? 160 : 260) * k;
    float wide_of[4] = {0}, at = 0, answers = R - 236 * k + 64 * k;
    for (int i = 0; i < n; i++) {
        wide_of[i] = fmaxf(280 * k, letters_wide(words[i]) * 76 * k + 90 * k);
        answers -= wide_of[i] + 64 * k;
    }
    if (dim)
        box(canvas_left() - 4, canvas_top() - 4, canvas_right() + 4, canvas_bottom() + 4, 0, 0x78000000u);
    v0 = g_nv, s0 = g_nsv;
    garage_strip(560 + down, 880 + down);
    letters(title, TX(x), TB(672 + down), TB((n ? answers : R - 200) - x - 60), TB(92 * k), C_FIELD);
    info_line(FONT_SMALL, 1.5f * k, TX(x), TB(780 + down), C_WHITE, say);
    for (int i = 0; i < n; i++) {
        const int on = i == sel;
        const float w = wide_of[i], h = 160 * k, bx = answers + at, by = 720 + down - h / 2, g = on ? 8 + 4 * sinf((float)fmod(t / 1000.0 * 6, 6.2831853)) : 0;
        const char *word = words[i];
        at += w + 64 * k;
        if (on) {
            soft_box(TX(bx - g - 6), TB(by - g - 6), TX(bx + w + g + 6), TB(by + h + g + 6), 0xFF00E5FFu);
            soft_box(TX(bx - 6), TB(by - 6), TX(bx + w + 6), TB(by + h + 6), C_INK);
        }
        soft_box(TX(bx), TB(by), TX(bx + w), TB(by + h), on ? C_WHITE : C_CYAN);
        letters(word, TX(bx + w / 2) - letters_wide(word) * TB(76 * k) / 2, TB(720 + down), TB(w), TB(76 * k), C_INK);
    }
    garage_lean(v0, s0, 720 + down, 0);
}

static void answers_band(const char *title, const char *say, const char *const *words, int n, int sel)
{
    answers_band_at(title, say, words, n, sel, 0, 1);
}

static void editor_band(const char *title, const char *say, int no)
{
    static const char *const WORDS[2] = {"YES", "NO"};
    answers_band(title, say, WORDS, no < 0 ? 0 : 2, no != 0);
}

/* Whether the game's own questions and messages can be drawn as ReJet's. */
static int band_begin(void)
{
    return g_settings.title_menu && DEV && ready() && g_spr[SPR_LETTERS].aw && screen_begin();
}

int menu_question(const char *asks, int no)
{
    static const char *const WORDS[2] = {"YES", "NO"};
    static const struct { const char *asks, *title, *say; } KNOWN[] = {
        {"Are you ready?", "ARE YOU READY?", "Say yes and the mission starts."},
        {"Retry?", "RETRY?", "Start this mission again from the beginning."},
        {"Continue?", "CONTINUE?", "Keep going?"},
    };
    static ULONG last = (ULONG)-1;
    if (last == d3d_frame()) /* the game draws it in two passes */
        return 1;
    if (!band_begin())
        return 0;
    last = d3d_frame();
    for (int i = 0; asks && i < (int)(sizeof KNOWN / sizeof KNOWN[0]); i++)
        if (!strcmp(asks, KNOWN[i].asks)) {
            answers_band(KNOWN[i].title, KNOWN[i].say, WORDS, 2, no);
            title_footer("", KEYS_SKATER_BACK, 1, 1);
            screen_end();
            return 1;
        }
    answers_band_at("YES OR NO?", "What do you say?", WORDS, 2, no, 260, 0); /* asked in a speech bubble: under it */
    title_footer("", KEYS_SKATER_BACK, 1, 1);
    screen_end();
    return 1;
}

int menu_message(int kind, int port)
{
    static const struct { const char *title, *say, *help; int keys; } SAYS[MESSAGE_KINDS] = {
        {"CONTROLLER LOST", 0, "The game's on hold until it's back.", KEYS_NONE},
        {"CONTROLLER LOST", 0, "Then press Start to carry on.", KEYS_START},
        {"CAN'T LOAD SAVE", "This save couldn't be read.", "", KEYS_GO_ON},
        {"SAVING", "Don't close ReJet yet.", "", KEYS_NONE},
        {"SAVE FAILED", "Your game couldn't be saved.", "", KEYS_GO_ON},
        {"LOADED", "Your save is ready.", "", KEYS_GO_ON},
        {"SAVED", "Your game is saved.", "", KEYS_GO_ON},
        {"CAN'T LOAD GRAFFITI", "Your graffiti couldn't be read.", "", KEYS_GO_ON},
        {"NOT ENOUGH ROOM", "There isn't enough room to save this size.", "", KEYS_GO_ON},
    };
    char line[64];
    if (kind < 0 || kind >= MESSAGE_KINDS || !band_begin())
        return 0;
    if (port >= 0 && port < 4)
        snprintf(line, sizeof line, "Reconnect controller %d.", port + 1);
    else
        snprintf(line, sizeof line, "Reconnect your controller.");
    if (SAYS[kind].say)
        snprintf(line, sizeof line, "%s", SAYS[kind].say);
    if (kind == MESSAGE_CANT_SAVE && io_saves_blocked())
        snprintf(line, sizeof line, "Saving is off: a debug tool was used.");
    answers_band(SAYS[kind].title, line, NULL, 0, 0);
    title_footer(SAYS[kind].help, SAYS[kind].keys, 1, 1);
    screen_end();
    return 1;
}

int menu_pick_ready(void) { return g_spr[SPR_LETTERS].aw && screen_begin(); }

static void versus_shown(const VersusPicture *p, float x0, float y0, float x1, float y1);

int menu_garage_pick(const PickPage *p)
{
    static const char *const SIZE[PICK_SIZES] = {"SS", "S", "M", "L", "XL"};
    static GarageAnim anim[2];
    const double t = now_ms();
    const int grid = p->choosing != 0, own = p->page == PICK_SIZES;
    const float L = board_left(), R = board_right(), wide = R - L, k = wide < 2200 ? 0.8f : 1.0f;
    float in, e, pop, head;
    char s[64];
    int v0, s0;
    if (p->page < 0 || p->page > PICK_SIZES || !g_spr[SPR_LETTERS].aw || !screen_begin())
        return 0;
    garage_anim(&anim[grid], p->choosing == 2 ? -1 - p->no : grid ? p->page * 1000 + p->x + p->y * 7 + p->sheet * 28 : p->page, t, &in, &e);
    if (t - anim[!grid].last > 200 && t - anim[grid].t_in < 1000)
        head = in;
    else
        head = 1; /* from one part of the page to the other the heading stays */
    pop = 0.6f + 0.4f * ease_back((float)((t - anim[grid].t_move) / 260));
    if (p->picture)
        paper_back(t);
    page_heading(p->saving ? "SAVE GRAFFITI" : p->editing ? "EDIT GRAFFITI" : "PICK GRAFFITI", game_picture(p->saving ? SPR_GAME_SAVE : p->editing ? SPR_GAME_EDIT : SPR_GAME_PICK), head);
    if (p->shown >= 0 && p->shown < PICK_SIZES) { /* the design, framed: the game has drawn it already */
        float f[4], w;
        pick_frame(p->shown, f);
        soft_box(TX(f[0] - 20), TB(f[1] - 20), TX(f[2] + 20), TB(f[1]), C_INK);
        soft_box(TX(f[0] - 20), TB(f[3]), TX(f[2] + 20), TB(f[3] + 20), C_INK);
        soft_box(TX(f[0] - 20), TB(f[1]), TX(f[0]), TB(f[3]), C_INK);
        soft_box(TX(f[2]), TB(f[1]), TX(f[2] + 20), TB(f[3]), C_INK);
        if (p->picture) {
            const VersusPicture shown = {p->picture, 0, 0, p->picture_u, p->picture_v, 0};
            soft_box(TX(f[0]), TB(f[1]), TX(f[2]), TB(f[3]), C_WALL);
            versus_shown(&shown, f[0], f[1], f[2], f[3]);
        }
        else if (!p->drawn)
            soft_box(TX(f[0]), TB(f[1]), TX(f[2]), TB(f[3]), C_INK);
        if (p->shown_name) {
            w = text_width(FONT_SMALL, p->shown_name) * 1.2f * 1.5f + 60;
            soft_box(TX(f[2] + 20 - w), TB(f[3] + 20), TX(f[2] + 20), TB(f[3] + 92), C_INK);
            info_line(FONT_SMALL, 1.2f, TX(f[2] + 50 - w), TB(f[3] + 52), C_FIELD, p->shown_name);
        }
    }
    v0 = g_nv, s0 = g_nsv;
    if (!grid) {
        const float step = 240 * k, x0 = L + 210, cy = 1070;
        garage_strip(935, 1205);
        for (int i = 0; i <= PICK_SIZES; i++) {
            const int on = i == p->page;
            const float z = (on ? 214 * pop : 128) * k, x = x0 + step * (float)i, h = z * (i == 0 || i == 4 ? 0.36f : 0.44f);
            menu_tile(TX(x - z / 2), TB(cy - z / 2), TB(z), i == PICK_SIZES ? game_picture(SPR_GAME_EDIT) : -1, on, 1, 0);
            if (i < PICK_SIZES)
                letters(SIZE[i], TX(x) - letters_wide(SIZE[i]) * TB(h) / 2, TB(cy), TB(z), TB(h), C_INK);
        }
        garage_lean(v0, s0, 1070, (wide + 400) * (1 - in));
    }
    else {
        const float z = 84 * k, gap = 10 * k, step = z + gap, gw = step * 7 - gap, gh = step * 4 - gap, gx = R - 190 * k - gw, gy = 1070 - gh / 2;
        const int number = p->sheet * 28 + p->y * 7 + p->x, at = p->y * 7 + p->x;
        const int inside = p->x >= 0 && p->x < 7 && p->y >= 0 && p->y < 4, can = inside && p->have[at];
        const float x = L + 390 * k, soul = step * 4 - gap;
        garage_strip(820, 1310);
        menu_tile(TX(L + 90 * k), TB(1070 - 115 * k), TB(230 * k), own ? game_picture(SPR_GAME_EDIT) : -1, 1, 1, 0);
        if (!own)
            letters(SIZE[p->page], TX(L + 205 * k) - letters_wide(SIZE[p->page]) * TB(92 * k) / 2, TB(1070), TB(230 * k), TB(92 * k), C_INK);
        for (int n = 0; n < 28 + inside && p->choosing != 2; n++) {
            const int on = n == 28, i = on ? at : n, there = p->have[i]; /* the one under the cursor last, so its glow is over the rest */
            const float cx = gx + step * (float)(i % 7), cy = gy + step * (float)(i / 7), g = on ? 8 + 4 * sinf((float)fmod(t / 1000.0 * 6, 6.2831853)) : 0;
            if (!on && inside && i == at)
                continue;
            if (on) {
                soft_box(TX(cx - g - 6), TB(cy - g - 6), TX(cx + z + g + 6), TB(cy + z + g + 6), 0xFF00E5FFu);
                soft_box(TX(cx - 6), TB(cy - 6), TX(cx + z + 6), TB(cy + z + 6), C_INK);
            }
            soft_box(TX(cx), TB(cy), TX(cx + z), TB(cy + z), on ? (there ? C_WHITE : 0xFF7A8488u) : i == p->in_use ? C_FIELD : there ? C_CYAN : 0xFF2B3336u);
            if (there && own) {
                const char *size = SIZE[p->tag[i] < PICK_SIZES ? p->tag[i] : 0];
                letters(size, TX(cx + z / 2) - letters_wide(size) * TB(34 * k) / 2, TB(cy + z / 2), TB(z), TB(34 * k), C_INK);
            }
            else if (there) { /* as in the game, the designs you have uncover a picture: a graffiti soul */
                const float left = gx + (gw - soul) / 2, u0 = (cx - left) / soul, u1 = (cx + z - left) / soul, a = u0 < 0 ? 0 : u0, b = u1 > 1 ? 1 : u1;
                if (a < b)
                    sprite_piece(soul_icon(), TX(left + a * soul), TB(cy), TX(left + b * soul), TB(cy + z), a, (cy - gy) / soul, b, (cy + z - gy) / soul, C_INK);
            }
        }
        if (p->choosing == 2) { /* yes or no */
            const float h = 130 * k, w = (gw - 40 * k) / 2;
            info_line(FONT_SMALL, 2 * k, TX(gx), TB(gy + 70 * k), C_FIELD, p->saving ? (can ? "Overwrite it?" : "Save it here?") : p->editing ? "Edit this one?" : "Use this one?");
            for (int i = 0; i < 2; i++) {
                const int on = i == (p->no != 0);
                const float bx = gx + (w + 40 * k) * (float)i, by = gy + 170 * k, g = on ? 8 + 4 * sinf((float)fmod(t / 1000.0 * 6, 6.2831853)) : 0;
                const char *word = i ? "NO" : "YES";
                if (on)
                    soft_box(TX(bx - g - 6), TB(by - g - 6), TX(bx + w + g + 6), TB(by + h + g + 6), 0xFF00E5FFu);
                soft_box(TX(bx), TB(by), TX(bx + w), TB(by + h), on ? C_WHITE : C_CYAN);
                letters(word, TX(bx + w / 2) - letters_wide(word) * TB(64 * k) / 2, TB(by + h / 2), TB(w), TB(64 * k), C_INK);
            }
        }
        else if (own) { /* its other sheets */
            const float ay = gy + gh / 2, m = 34 * k;
            const float l[] = {gx - 40 * k, ay - m, gx - 40 * k, ay + m, gx - 40 * k - m, ay}, r[] = {gx + gw + 40 * k, ay - m, gx + gw + 40 * k, ay + m, gx + gw + 40 * k + m, ay};
            board_shape(l, 3, p->x < 0 ? C_WHITE : p->sheet > 0 ? C_CYAN : 0xFF2B3336u);
            board_shape(r, 3, p->x > 6 ? C_WHITE : p->sheet < p->sheets - 1 ? C_CYAN : 0xFF2B3336u);
        }
        if (inside) {
            const float room = TB(gx - 110 * k - x), y = own ? 985.0f : 1000.0f;
            snprintf(s, sizeof s, "NO. %03d", number + 1 + (own ? 0 : p->page * 28));
            letters(s, TX(x), TB(y), room, TB(120 * k), can || p->saving ? C_FIELD : 0xFF7A8488u);
            if (!can)
                info_line(FONT_SMALL, 1.4f * k, TX(x), TB(y + 128), 0xFFFFF3D9u, own ? "Empty." : "Not unlocked yet.");
            else if (own)
                info_line(FONT_SMALL, 1.4f * k, TX(x), TB(y + 128), 0xFFFFF3D9u, "Your own graffiti.");
            else if (p->name) {
                const float full = text_width(FONT_SMALL, p->name);
                info_line(FONT_SMALL, full * 1.4f * k > room ? room / full : 1.4f * k, TX(x), TB(y + 128), 0xFFFFF3D9u, p->name);
            }
        }
        else {
            snprintf(s, sizeof s, p->x < 0 ? "Previous page" : "Next page");
            info_line(FONT_SMALL, 1.6f * k, TX(x), TB(1040), C_WHITE, s);
        }
        if (own) {
            snprintf(s, sizeof s, "Page %d of %d", p->sheet + 1, p->sheets);
            info_line(FONT_SMALL, 1.1f * k, TX(x), TB(1180), C_CYAN, s);
        }
        garage_lean(v0, s0, 1070, (wide + 400) * (1 - in));
    }
    if (p->saving >= SAVE_BUSY) {
        static const char *const TITLE[] = {"SAVING", "CAN'T LOAD IT", "NOT ENOUGH ROOM"};
        static const char *const SAY[] = {"Don't close ReJet yet.", "This graffiti couldn't be read.", "There isn't enough room to save this size."};
        editor_band(TITLE[p->saving - SAVE_BUSY], SAY[p->saving - SAVE_BUSY], -1);
        title_footer("", p->saving == SAVE_BUSY ? KEYS_NONE : KEYS_GO_ON, 1, 1);
    }
    else
        title_footer(p->saving ? (p->choosing == 2 ? "Is this what ya want?" : "Pick a place to save.") : p->editing ? (p->choosing == 2 ? "Your old one stays until you save." : "Choose the graffiti to edit.") : p->choosing == 2 ? "It goes on the walls you spray." : grid ? "Choose the graffiti to spray." : p->page == PICK_SIZES ? "Use graffiti you've made." : "Choose the size to change.",
                 p->choosing == 2 ? KEYS_SKATER_BACK : grid ? KEYS_SHEET : KEYS_SKATER_BACK, 1, 1);
    screen_end();
    return 1;
}

/* ------------------------------------------------------------------ VS Mode's setup and character select */

#define C_FIELD_TEAL 0xFF007880u
#define C_FIELD_TEAL_LOW 0xFF006068u
#define C_OFF 0xFF2B3336u
#define C_FAINT 0xFF7A8488u

int menu_versus_ready(void)
{
    return g_settings.title_menu && DEV && ready() && g_spr[SPR_LETTERS].aw && g_spr[SPR_VS_FACES].aw && !photo_active();
}

/* Cell `n` of a row of pictures, `across` in each, over a box in board units. */
static void versus_picture(int id, int n, int across, float x0, float y0, float x1, float y1, DWORD c)
{
    const float in = 0.004f; /* clear of its neighbours */
    const int k = n % across;
    sprite_piece(id + n / across, TX(x0), TB(y0), TX(x1), TB(y1), ((float)k + in) / (float)across, in, ((float)k + 1 - in) / (float)across, 1 - in, c);
}

/* The band's choice: its name and a line of help. */
static void versus_choice(float x, const char *name, const char *help, float most, float e, int dir)
{
    const float slide = 90 * (float)dir * (1 - e);
    g_fade = e;
    letters(name, TX(x + slide), TB(668), TB(most), TB(120), C_INK);
    { /* the longest place is made to fit */
        const float w = text_width(FONT_SMALL, help) * 1.5f, room = TB(most - 4);
        info_line(FONT_SMALL, w > room ? 1.5f * room / w : 1.5f, TX(x + 4 + slide), TB(782), C_INK, help);
    }
    g_fade = 1;
}

int menu_versus_setup(const VersusSetup *v)
{
    static const char *const STEP[5] = {"MODE", "MISSION", "STAGE", "PLAYERS", "TEAMS"};
    static const char *const MODE[2] = {"BATTLE", "PRACTICE"}, *const MODE_SAY[2] = {"Take on your friends.", "Try the missions out first."};
    static const char *const MISSION[5] = {"CITY RUSH", "BALL HOG", "FLAG", "GRAFFITI WARS", "TAGGER'S TAG"};
    static const char *const MISSION_SAY[5] = {"Race three laps. First to finish wins.", "Keep hold of the ball for a whole lap.", "Collect more flags than your rivals.",
                                               "Tag more than your rivals.", "Spray your rivals' backs."};
    static const char *const STAGE[9] = {"STAGE 1", "STAGE 2", "STAGE 3", "STAGE 1", "STAGE 2", "STAGE 3", "STAGE S1", "STAGE S2", "STAGE S3"};
    static const char *const STAGE_SHORT[9] = {"1", "2", "3", "1", "2", "3", "S1", "S2", "S3"};
    static const char *const TEAM[4] = {"EVERYONE FOR THEMSELVES", "1P 2P VS 3P 4P", "1P 3P VS 2P 4P", "1P 4P VS 2P 3P"};
    static const char *const FOOT[5] = {"How do you want to play?", "Pick a mission.", "Pick a stage.", "Press Start on each controller to join.", "Everyone in? Let's go."};
    static GarageAnim anim, joined;
    static double t_join[4];
    static int was[4];
    const double t = now_ms();
    const float L = board_left(), R = board_right(), wide = R - L, k = wide < 2200 ? 0.8f : 1.0f;
    const int step = v->step, band = step > 3 ? 3 : step, joins = v->mode == 0 || v->mission == 1;
    const int sel = step == 0 ? v->mode : step == 1 ? 10 + v->mission : step == 2 ? 20 + v->stage : 30;
    float in, e, pop, none;
    char place[64];
    int v0, s0, n = 0, count = 0;
    if (step < 0 || step > 4 || v->mode < 0 || v->mode > 1 || v->mission < 0 || v->mission > 4 || v->stage < 0 || v->stage > 8 || !menu_versus_ready() ||
        !screen_begin())
        return 0;
    garage_anim(&anim, sel, t, &in, &e);
    garage_anim(&joined, v->team, t, &none, &none);
    pop = 0.6f + 0.4f * ease_back((float)((t - anim.t_move) / 260));
    for (const char *p = v->place ? v->place : ""; *p && n + 1 < (int)sizeof place; p++) { /* on one line */
        const int gap = *p == ' ' || (p[0] == '$' && p[1] == 'n');
        if (p[0] == '$' && p[1])
            p++;
        if (!gap)
            place[n++] = *p;
        else if (n && place[n - 1] != ' ')
            place[n++] = ' ';
    }
    place[n] = 0;
    screen_back(C_FIELD_TEAL, C_FIELD_TEAL_LOW, 760, C_FIELD_TEAL_LOW, t);

    v0 = g_nv, s0 = g_nsv;
    for (int i = 0; i < band; i++) { /* what's been chosen, the last nearest the band */
        const float y = 462 - 94 * (float)i, x = L + 330 + 60 * (float)i, cy = y + 41;
        const int what = band - 1 - i;
        const int id = what == 0 ? SPR_VS_BATTLE + v->mode : what == 1 ? SPR_VS_MISSION + v->mission : SPR_VS_STAGE + v->stage;
        soft_box(TX(x), TB(y), canvas_right() + 300, TB(y + 82), C_INK);
        menu_tile(TX(x + 40), TB(cy - 30), TB(60), id, 0, 1, 0);
        letters(STEP[what], TX(x + 140), TB(cy), TB(400), TB(40), C_WHITE);
        letters(what == 0 ? MODE[v->mode] : what == 1 ? MISSION[v->mission] : STAGE[v->stage], TX(x + 570 * k), TB(cy), TB(900), TB(40), C_FIELD);
    }
    for (int i = band + 1; i < 5 && (i < 3 || joins); i++) { /* what's still to come */
        /* closer together on an ultrawide screen, where the lean takes their left ends further down */
        const float pitch = wide > 2800 ? 92.0f : 112.0f, y = 880 + pitch * (float)(i - band - 1), x = L + 330 + 60 * (float)(i - band - 1), mid = y + (wide > 2800 ? 40.0f : 48.0f);
        soft_box(TX(x), TB(y), canvas_right() + 300, TB(y + (wide > 2800 ? 80.0f : 96.0f)), C_INK);
        letters(STEP[i], TX(x + 40), TB(mid), TB(400), TB(40), step == 4 ? C_WHITE : C_FAINT);
        if (step == 4) {
            const float tx = x + 470 * k, w = letters_wide(TEAM[v->team & 3]) * 40;
            letters(TEAM[v->team & 3], TX(tx), TB(mid), TB(1200), TB(40), C_FIELD);
            if (v->teams)
                for (int s = -1; s <= 1; s += 2) { /* there are others */
                    const float ax = s < 0 ? tx - 34 : tx + w + 34, reach = (float)s * (18 + 4 * sinf((float)fmod(t / 1000.0 * 6, 6.2831853)));
                    const float p[6] = {ax, mid - 24, ax + reach, mid, ax, mid + 24};
                    board_shape(p, 3, C_CYAN);
                }
        }
    }
    soft_box(canvas_left() - 300, TB(560), canvas_right() + 300, TB(850), C_INK);
    soft_box(canvas_left() - 300, TB(574), canvas_right() + 300, TB(836), C_FIELD);
    if (step < 3) {
        const int most = step == 0 ? 2 : step == 1 ? 5 : 9, chosen = step == 0 ? v->mode : step == 1 ? v->mission : v->stage;
        const int first = step == 0 ? SPR_VS_BATTLE : step == 1 ? SPR_VS_MISSION : SPR_VS_STAGE;
        const float gap = 156 * k, big = 190 * k, ends = R - 130, reach = 5 * sinf((float)fmod(t / 1000.0 * 6, 6.2831853));
        float x;
        for (int i = 0; i < most; i++)
            count += i != chosen && (step < 2 || v->open >> i & 1);
        x = ends - gap * (float)count - big - 36 * k; /* every choice in its place, the chosen one large */
        versus_choice(L + 130, step == 0 ? MODE[chosen] : step == 1 ? MISSION[chosen] : STAGE[chosen],
                      step == 0 ? MODE_SAY[chosen] : step == 1 ? MISSION_SAY[chosen] : place, x - 110 - (L + 130), e, anim.dir);
        for (int s = -1; s <= 1 && count; s += 2) { /* left and right move along them */
            const float ax = s < 0 ? x - 26 : ends + 26, p[6] = {ax, 677, ax + (float)s * (30 + reach), 705, ax, 733};
            board_shape(p, 3, C_INK);
        }
        for (int i = 0; i < most; i++)
            if (i == chosen || step < 2 || v->open >> i & 1) {
                const float slot = i == chosen ? big + 36 * k : gap, z = i == chosen ? big * pop : 120 * k;
                menu_tile(TX(x + slot / 2 - z / 2), TB(705 - z / 2), TB(z), first + i, i == chosen, 1, 0);
                x += slot;
            }
    }
    else {
        const float bw = 236 * k, gap = 266 * k, x0 = R - 90 - 4 * gap;
        letters("PLAYERS", TX(L + 150), TB(655), TB(x0 - L - 230), TB(100), C_INK);
        info_line(FONT_SMALL, 1.4f * k, TX(L + 154), TB(770), C_INK, step == 3 && v->mode == 0 ? "You need at least two." : "Who's in?");
        for (int i = 0; i < 4; i++) {
            const int on = v->joined[i] != 0;
            const char *say = on ? "READY" : v->pad[i] ? "START" : "NO PAD";
            const float cx = x0 + gap * (float)i + bw / 2;
            float s;
            char name[3] = {(char)('1' + i), 'P', 0};
            if (on != was[i])
                was[i] = on, t_join[i] = t;
            s = on ? 0.85f + 0.15f * ease_back((float)((t - t_join[i]) / 240)) : 1;
            soft_box(TX(cx - bw / 2 * s), TB(705 - 105 * s), TX(cx + bw / 2 * s), TB(705 + 105 * s), C_INK);
            soft_box(TX(cx - (bw / 2 - 12) * s), TB(705 - 93 * s), TX(cx + (bw / 2 - 12) * s), TB(705 + 93 * s), on ? C_WHITE : C_OFF);
            letters(name, TX(cx) - letters_wide(name) * TB(78 * k) / 2, TB(676), TB(bw), TB(78 * k), on ? C_INK : C_FAINT);
            letters(say, TX(cx) - letters_wide(say) * TB(34 * k) / 2, TB(766), TB(bw), TB(34 * k), on ? C_INK : v->pad[i] ? C_FIELD : C_FAINT);
        }
    }
    garage_lean(v0, s0, 705, (wide + 400) * (1 - in));

    if (step == 2) { /* the stage itself */
        const float w = 620 * k, h = w * 153 / 267, x = R - 130 - w + 120 * (1 - e), y = 1190 - h;
        v0 = g_nv, s0 = g_nsv;
        screen_layer();
        v0 = g_nv, s0 = g_nsv;
        soft_box(TX(x - 16), TB(y - 16), TX(x + w + 16), TB(y + h + 76), C_INK);
        g_fade = e;
        versus_picture(SPR_VS_PLACES, v->stage, 3, x, y, x + w, y + h, C_WHITE);
        info_line(FONT_SMALL, 1.2f, TX(x + 14), TB(y + h + 34), C_WHITE, v->mode ? "Practice" : v->stage > 5 ? "One against one" : "Up to four players");
        g_fade = 1;
        turn_drawn(v0, s0, -2, TX(x + w / 2), TB(y + h / 2));
    }
    page_heading("VS MODE", SPR_VS_BATTLE, in);
    title_footer(FOOT[step], step < 3 ? KEYS_SKATER_BACK : step == 3 ? KEYS_JOIN : KEYS_JOINED, 1, 1);
    screen_end();
    return 1;
}

/* A match's three choices: the game's "RE" and arrow, and the menu's controller. */
int menu_versus_pause(int over, int choice)
{
    static const char *const NAME[2][3] = {{"RETRY", "BACK TO GAME", "BACK TO SETTINGS"}, {"RETRY", "BACK TO TITLE", "BACK TO SETTINGS"}};
    static const char *const HELP[2][3] = {{"Start this match again.", "Keep playing.", "Change the mission, the stage or the skaters."},
                                           {"Play the same match again.", "Leave VS Mode.", "Change the mission, the stage or the skaters."}};
    static GarageAnim anim;
    const double t = now_ms();
    const float L = board_left(), R = board_right(), wide = R - L, k = wide < 2200 ? 0.78f : 1.0f, gap = 236 * k;
    float in, e, x = R - 160 - 2 * gap;
    int v0, s0;
    over = over != 0;
    if (choice < 0 || choice > 2 || !menu_versus_ready() || !screen_begin())
        return 0;
    garage_anim(&anim, choice, t, &in, &e);
    g_fade = in;
    box(canvas_left() - 4, canvas_top() - 4, canvas_right() + 4, canvas_bottom() + 4, 0, 0x78000000u);
    g_fade = 1;
    v0 = g_nv, s0 = g_nsv;
    garage_strip(560, 880);
    letters(over ? "MATCH OVER" : "PAUSED", TX(L + 150), TB(672), TB(x - L - 330), TB(100 * k), C_FIELD);
    info_line(FONT_SMALL, 1.5f * k, TX(L + 154), TB(782), C_WHITE, over ? "What's next?" : "The match is on hold.");
    for (int i = 0; i < 3; i++, x += gap) {
        const int on = i == choice;
        const float z = (on ? 190 * (0.7f + 0.3f * ease_back((float)((t - anim.t_move) / 240))) : 130) * k, left = x - z / 2, top = 720 - z / 2;
        menu_tile(TX(left), TB(top), TB(z), i == 2 ? game_picture(SPR_GAME_OPTIONS) : -1, on, 1, 0);
        if (i == 0)
            letters("RE", TX(x) - letters_wide("RE") * TB(z * 0.4f) / 2, TB(720), TB(z), TB(z * 0.4f), C_INK);
        else if (i == 1) {
            const float p[8] = {x - z * 0.05f, 720 - z * 0.09f, x + z * 0.33f, 720 - z * 0.09f, x + z * 0.33f, 720 + z * 0.09f, x - z * 0.05f, 720 + z * 0.09f};
            const float q[6] = {x - z * 0.34f, 720, x, 720 - z * 0.3f, x, 720 + z * 0.3f};
            board_shape(p, 4, C_INK);
            board_shape(q, 3, C_INK);
        }
    }
    { /* what the chosen one is, on a plate under them */
        const char *name = NAME[over][choice];
        const float w = letters_wide(name) * 60 * k + 100, l = R - 90 - w;
        soft_box(TX(l), TB(900), TX(l + w), TB(1010), C_FIELD);
        g_fade = e;
        letters(name, TX(l + 50), TB(955), TB(w), TB(60 * k), C_INK);
        g_fade = 1;
    }
    garage_lean(v0, s0, 720, (wide + 400) * (1 - in));
    title_footer(HELP[over][choice], over ? KEYS_SHEET : KEYS_SKATER_BACK, 1, e);
    screen_end();
    return 1;
}

int menu_countdown(int at, const float bright[4], const float grow[4], int leaving)
{
    static const char *const SAY[4] = {"3", "2", "1", "GO"};
    static double t_in, last;
    const double t = now_ms();
    const float L = board_left(), R = board_right();
    float in, show;
    int v0, s0;
    if (hud_style_now() != 2 || at < 0 || at > 3 || !ready() || !DEV || !g_spr[SPR_LETTERS].aw || photo_active() || !d3d_begin_overlay())
        return 0;
    g_fade = 1, g_italic = 0, g_tscale = 1;
    if (t - last > 500)
        t_in = t;
    last = t;
    in = ease_out((float)((t - t_in) / 220));
    /* the game keeps GO up for a second (grow[3] runs from 1 to 0), then fades it; ReJet's is gone in three quarters */
    show = leaving ? 0 : at == 3 ? ease_out(clamp01((grow[3] - 0.25f) / 0.25f)) : 1;
    if (show <= 0) {
        screen_end();
        return 1;
    }
    g_count_shown = t;
    v0 = g_nv, s0 = g_nsv;
    { /* it opens from its middle, and closes as GO! fades */
        const float half = 160 * in * show;
        soft_box(canvas_left() - 300, TB(460 - half), canvas_right() + 300, TB(460 + half), 0xE0111111u);
        soft_box(canvas_left() - 300, TB(460 - half + 14 * show), canvas_right() + 300, TB(460 - half + 24 * show), C_FIELD);
        soft_box(canvas_left() - 300, TB(460 + half - 24 * show), canvas_right() + 300, TB(460 + half - 14 * show), C_FIELD);
    }
    for (int s = -1; s <= 1; s += 2) /* an arrow lights on each side with each count, toward the middle */
        for (int i = 0; i < 4; i++) {
            const float x = (s < 0 ? L : R) - (float)s * (150 + 160 * (float)i), d = (float)-s;
            const float p[12] = {x, 395, x + 45 * d, 395, x + 100 * d, 460, x + 45 * d, 525, x, 525, x + 55 * d, 460};
            const DWORD c = i <= at ? at == 3 ? C_CYAN : C_FIELD : 0xFF3A3A3Au;
            const float a[8] = {p[0], p[1], p[2], p[3], p[4], p[5], p[10], p[11]}, b[8] = {p[10], p[11], p[4], p[5], p[6], p[7], p[8], p[9]};
            g_fade = in * show;
            board_shape(a, 4, c);
            board_shape(b, 4, c);
        }
    for (int i = 0; i < 4; i++)
        if (bright[i] > 0) {
            const float h = 230 * (1 + 0.9f * clamp01(grow[i]) * clamp01(grow[i]));
            g_fade = clamp01(bright[i]) * show;
            letters(SAY[i], TX(1280) - letters_wide(SAY[i]) * TB(h) / 2, TB(460), TB(2000), TB(h), i == 3 ? C_WHITE : C_FIELD);
        }
    g_fade = 1;
    garage_lean(v0, s0, 460, 0);
    screen_end();
    return 1;
}

/* What the game says when a race, a match or a story mission is over (and FINAL LAP), by its own numbers. */
static const char *const RESULT_SAY[] = {"FINISH", "GAME OVER", "GAME SET", "YOU LOSE", "CLEARED", "PERFECT", "TIME OVER", "YOU WIN", 0, 0, 0,
                                         "TIME UP", "COMPLETE", "GRAFFITI CLEARED", "GRAFFITI COMPLETE"};
static const char *const RESULT_PLACE[4] = {"1ST", "2ND", "3RD", "4TH"};
enum { RESULT_FIRST = 0x28, RESULT_FINAL_LAP = 0x2C };
static const char *const RESULT_LESSON[2] = {"GO", "OK"}; /* from MENU_RESULT_LESSON */

int menu_result(int kind, float bar, float words, const void *whose)
{
    static const void *last_whose;
    static unsigned long last_frame;
    const char *say = kind == RESULT_FINAL_LAP ? "FINAL LAP" : kind == MENU_RESULT_LESSON || kind == MENU_RESULT_LESSON + 1 ? RESULT_LESSON[kind - MENU_RESULT_LESSON] : kind >= RESULT_FIRST && kind < RESULT_FIRST + 4 ? RESULT_PLACE[kind - RESULT_FIRST] : kind >= 0 && kind < (int)(sizeof RESULT_SAY / sizeof RESULT_SAY[0]) ? RESULT_SAY[kind] : 0;
    const int lap = kind == RESULT_FINAL_LAP || kind >= MENU_RESULT_LESSON /* in the middle of play: slimmer, under the HUD */, lost = kind == 1 || kind == 3 || kind == 6 || kind == 11 || (kind > RESULT_FIRST && kind < RESULT_FINAL_LAP);
    const float scale = g_scale, ox = g_ox, oy = g_oy;
    unsigned long x, y, w, h, sw, sh;
    float in, e, cy, half, pad = 300, room;
    int v0, s0, split;
    if (!say || hud_style_now() != 2 || !ready() || !DEV || !g_spr[SPR_LETTERS].aw || photo_active())
        return 0;
    if (whose == last_whose && last_frame == d3d_frame()) /* the game draws it in several passes */
        return 1;
    d3d_viewport(&x, &y, &w, &h, &sw, &sh);
    if (!d3d_begin_overlay())
        return 0;
    last_whose = whose;
    last_frame = d3d_frame();
    split = sw && sh && hudkit_split_viewport(w, h, sw, sh);
    if (split) { /* one player's: in their own part of the screen */
        const float bx = (float)g_bw / (float)sw, by = (float)g_bh / (float)sh;
        g_view_on = 1;
        g_view_x0 = (float)x * bx, g_view_x1 = (float)(x + w) * bx;
        g_view_y0 = (float)y * by, g_view_y1 = (float)(y + h) * by;
        g_scale = scale * 0.6f;
        g_ox = (g_view_x0 + g_view_x1) / 2 - 640 * g_scale;
        g_oy = g_view_y0;
        pad = 0;
    }
    g_fade = 1, g_italic = 0, g_tscale = 1;
    in = ease_out(clamp01(bar > words ? bar : words));
    e = ease_out(clamp01(words));
    cy = split ? 0.385f * (g_view_y1 - g_view_y0) / g_scale * 1.5f : lap ? 300.0f : 190.0f; /* split: under that player's HUD */
    half = (lap ? 70.0f : 95.0f) * in;
    room = (canvas_right() - canvas_left()) * 1.5f - 160;
    v0 = g_nv, s0 = g_nsv;
    soft_box(canvas_left() - pad, TB(cy - half), canvas_right() + pad, TB(cy + half), 0xE0111111u);
    soft_box(canvas_left() - pad, TB(cy - half + 12 * in), canvas_right() + pad, TB(cy - half + 22 * in), C_FIELD);
    soft_box(canvas_left() - pad, TB(cy + half - 22 * in), canvas_right() + pad, TB(cy + half - 12 * in), C_FIELD);
    {
        const float hh = lap ? 84.0f : 124.0f, full = letters_wide(say) * hh, wide = full < room ? full : room, k = lap ? 0.45f : 0.65f;
        g_fade = e;
        for (int s = -1; s <= 1; s += 2) /* arrows on each side, toward the words: lit, unless you lost */
            for (int i = 0; i < 3 && !split; i++) {
                const float ax = 1280 + (float)s * (wide / 2 + (220 + 160 * (float)i) * k + 160 * (1 - e)), d = (float)-s * k;
                const float a[8] = {ax, cy - 65 * k, ax + 45 * d, cy - 65 * k, ax + 100 * d, cy, ax + 55 * d, cy};
                const float b[8] = {ax + 55 * d, cy, ax + 100 * d, cy, ax + 45 * d, cy + 65 * k, ax, cy + 65 * k};
                const DWORD c = lost ? 0xFF3A3A3Au : lap ? C_FIELD : C_CYAN;
                board_shape(a, 4, c);
                board_shape(b, 4, c);
            }
        letters(say, TX(1280 - wide / 2), TB(cy), TB(room), TB(hh), lost ? C_WHITE : C_FIELD);
    }
    g_fade = 1;
    if (split) {
        screen_layer(); /* into the game's frame, before the view changes back */
        g_view_on = 0;
        g_scale = scale, g_ox = ox, g_oy = oy;
    }
    else
        garage_lean(v0, s0, cy, 0);
    screen_end();
    return 1;
}

/* Whether something of ReJet's can be drawn in the middle of the game's frame; begins it. */
static int in_game_begin(void)
{
    if (hud_style_now() != 2 || !ready() || !DEV || photo_active() || !d3d_begin_overlay())
        return 0;
    g_fade = 1, g_italic = 0, g_tscale = 1;
    return 1;
}

/* The arrow: cel-shaded, its top in one flat colour and its sides in two darker ones, with a thick outline. */
static void travel_arrow(float cx, float cy, float size, int turn)
{
    enum { N = 7 };
    static const float P[N][2] = {{0, -1.05f}, {0.95f, -0.05f}, {0.42f, -0.05f}, {0.42f, 0.95f}, {-0.42f, 0.95f}, {-0.42f, -0.05f}, {-0.95f, -0.05f}};
    static const float SHAFT[4][2] = {{0.42f, -0.2f}, {0.42f, 0.95f}, {-0.42f, 0.95f}, {-0.42f, -0.2f}};
    const float thick = 0.24f, a = (float)(turn & 0xFFFF) * (6.2831853f / 65536), line = size * 0.055f;
    float top[N][2], low[N][2], shaft[8], head[6], shine[2][2];
    int order[N], n = 0;
    for (int i = 0; i < N; i++) {
        hudkit_arrow_point(P[i][0], thick, P[i][1], turn, top[i]);
        hudkit_arrow_point(P[i][0], -thick, P[i][1], turn, low[i]);
        for (int j = 0; j < 2; j++) {
            top[i][j] = (j ? cy : cx) + top[i][j] * size * 0.36f;
            low[i][j] = (j ? cy : cx) + low[i][j] * size * 0.36f;
        }
    }
    for (int i = 0; i < 4; i++) {
        hudkit_arrow_point(SHAFT[i][0], thick, SHAFT[i][1], turn, shaft + 2 * i);
        shaft[2 * i] = cx + shaft[2 * i] * size * 0.36f, shaft[2 * i + 1] = cy + shaft[2 * i + 1] * size * 0.36f;
    }
    head[0] = top[0][0], head[1] = top[0][1], head[2] = top[1][0], head[3] = top[1][1], head[4] = top[6][0], head[5] = top[6][1];
    for (int i = 0; i < N; i++) { /* the sides that face you, the furthest first */
        const int j = (i + 1) % N;
        const float q[8] = {top[i][0], top[i][1], top[j][0], top[j][1], low[j][0], low[j][1], low[i][0], low[i][1]};
        float area = 0;
        int at = n;
        for (int k = 0; k < 4; k++)
            area += q[2 * k] * q[(2 * k + 3) % 8] - q[(2 * k + 2) % 8] * q[2 * k + 1];
        if (area >= 0)
            continue;
        while (at > 0 && low[order[at - 1]][1] + low[(order[at - 1] + 1) % N][1] > low[i][1] + low[j][1])
            order[at] = order[at - 1], at--;
        order[at] = i;
        n++;
    }
    for (int pass = 0; pass < 2; pass++) /* the outline round all of it, then the sides, each with a thin line */
        for (int k = 0; k < n; k++) {
            const int i = order[k], j = (i + 1) % N;
            const float q[8] = {top[i][0], top[i][1], top[j][0], top[j][1], low[j][0], low[j][1], low[i][0], low[i][1]};
            const float nx = P[j][1] - P[i][1], nz = P[i][0] - P[j][0], side = (nx * cosf(a) - nz * sinf(a)) / sqrtf(nx * nx + nz * nz);
            const float w = pass ? size * 0.012f : line;
            if (pass)
                soft_shape(q, 4, 0, 0, 1, side < 0.35f ? 0xFFF39A1Eu : 0xFFBE600Au);
            for (int e = 0; e < 4; e++) {
                const int f = (e + 1) % 4;
                soft_line(q[2 * e], q[2 * e + 1], q[2 * f], q[2 * f + 1], w, 0, 0, 1, C_INK);
                soft_disc(q[2 * e], q[2 * e + 1], w / 2, 0, 0, 1, C_INK);
            }
        }
    for (int i = 0; i < N; i++) {
        const int j = (i + 1) % N;
        soft_line(top[i][0], top[i][1], top[j][0], top[j][1], line, 0, 0, 1, C_INK);
        soft_disc(top[i][0], top[i][1], line / 2, 0, 0, 1, C_INK);
    }
    for (int k = 0; k < n; k++) { /* the sides again, over the inner half of the top's outline */
        const int i = order[k], j = (i + 1) % N;
        const float q[8] = {top[i][0], top[i][1], top[j][0], top[j][1], low[j][0], low[j][1], low[i][0], low[i][1]};
        const float nx = P[j][1] - P[i][1], nz = P[i][0] - P[j][0], side = (nx * cosf(a) - nz * sinf(a)) / sqrtf(nx * nx + nz * nz);
        soft_shape(q, 4, 0, 0, 1, side < 0.35f ? 0xFFF39A1Eu : 0xFFBE600Au);
    }
    soft_shape(head, 3, 0, 0, 1, V_YELLOW);
    soft_shape(shaft, 4, 0, 0, 1, V_YELLOW);
    for (int i = 0; i < N; i++)
        soft_line(top[i][0], top[i][1], top[(i + 1) % N][0], top[(i + 1) % N][1], size * 0.016f, 0, 0, 1, C_INK);
    hudkit_arrow_point(P[6][0] * 0.62f, thick, P[6][1] * 0.62f - 0.16f, turn, shine[0]); /* a shine on its left edge */
    hudkit_arrow_point(0, thick, P[0][1] * 0.62f - 0.16f, turn, shine[1]);
    soft_line(cx + shine[0][0] * size * 0.36f, cy + shine[0][1] * size * 0.36f, cx + shine[1][0] * size * 0.36f,
              cy + shine[1][1] * size * 0.36f, size * 0.03f, 0, 0, 1, 0xFFFFE178u);
}

int menu_travel(int turn, float in, int area, const void *whose)
{
    static const void *last_whose;
    static unsigned long last_frame;
    const char *name = area == MAP_GARAGE ? "GARAGE" : area >= 0 && area < (int)(sizeof AREAS / sizeof AREAS[0]) ? AREAS[area].title : NULL;
    const float e = ease_out(clamp01(in)), cy = 244, h = 64, half = h / 2, cap = 35.5f;
    unsigned long x, y, w, vh, sw, sh;
    float tw, wide, x0, at;
    int icon, has;
    if (!name || hud_style_now() != 2 || !ready() || !DEV || !g_spr[SPR_LETTERS].aw)
        return 0;
    if (photo_active() || (whose == last_whose && last_frame == d3d_frame())) /* the game draws it in several passes */
        return 1;
    d3d_viewport(&x, &y, &w, &vh, &sw, &sh);
    if ((sw && sh && hudkit_split_viewport(w, vh, sw, sh)) || !in_game_begin())
        return 0;
    last_whose = whose, last_frame = d3d_frame();
    icon = area == MAP_GARAGE ? SPR_PICT_TAG : area_icon(AREAS[area].stage);
    has = icon != SPR_PICT_TAG; /* the Garage has no picture */
    tw = letters_wide(name) * cap;
    at = has ? 98.0f : 40.0f;
    wide = at + tw + 36;
    x0 = 640 - wide / 2;
    g_fade = e;
    pgram(x0, cy - half, x0 + wide, cy + half, 0.25f, 0xF0111111u);
    pgram(x0, cy + half - 6, x0 + wide, cy + half, 0.25f, V_YELLOW);
    if (has) {
        pgram(x0 - 4.5f, cy - half - 3.5f, x0 + 70, cy + half + 3.5f, 0.25f, C_INK);
        pgram(x0 + 1, cy - half + 1, x0 + 65, cy + half - 1, 0.25f, V_CYAN);
        sprite(icon, x0 + 41 - sprite_width(icon, 41) / 2, cy - 20.5f, 41, C_INK);
    }
    letters(name, x0 + at, cy - 2, tw + 1, cap, V_IVORY);
    g_fade = 1;
    if (e > 0.02f) /* it grows in, and bobs a little */
        travel_arrow(640, 147 + 3 * sinf((float)fmod(now_ms() / 1000, 1000) * 3.2f), 151 * e, turn);
    screen_end();
    return 1;
}

/* The bubble's body and the two halves of its tail, on the canvas. */
static void talk_shape(int inner, float dx, float dy, DWORD c)
{
    static const float body[2][16] = {{178, 115, 586, 75, 1111, 115, 1120, 233, 1000, 242, 930, 245, 259, 259, 166, 232},
                                      {183, 119, 586, 80.5f, 1106, 119, 1114, 228, 990, 241, 930, 239, 261, 251.5f, 174, 228}};
    static const float upper[2][8] = {{929, 236, 1002, 230, 1026, 254, 966, 257}, {937, 232, 990, 228, 1010, 254, 981, 257}};
    static const float lower[2][6] = {{966, 252, 1026, 254, 891, 300}, {978, 254, 1010, 253.5f, 910, 293}};
    soft_shape(body[inner], 8, dx, dy, 1, c);
    soft_shape(upper[inner], 4, dx, dy, 1, c);
    soft_shape(lower[inner], 3, dx, dy, 1, c);
}

/* The bubbles' own letters, capitals and small (tools/art/talk_letters.py): -1 if there isn't one. */
static int talk_letter(char c)
{
    for (int i = 0; i < (int)(sizeof TALK_LETTERS / sizeof TALK_LETTERS[0]); i++)
        if (TALK_LETTERS[i].c == c)
            return i;
    return -1;
}

/* English only, and all of it: the other languages' accents aren't drawn, so they keep the plain font. */
static int talk_lettered(const char *s)
{
    if (*(const int *)(UINT_PTR)GA(0x258818) != 1 || !g_spr[SPR_TALK].aw)
        return 0;
    for (; *s; s++)
        if (*s != ' ' && *s != '\n' && talk_letter(*s) < 0)
            return 0;
    return 1;
}

#define TALK_H 34.0f  /* a capital's height */
#define TALK_W 850.0f /* the widest line */
#define TALK_W_BUTTON 800.0f /* and beside the button, which the first line is above */
#define TALK_SMALL 0.76f /* three lines */

static float talk_wide(const char *s, int n)
{
    float w = 0;
    for (int i = 0; i < n && s[i]; i++) {
        const int l = talk_letter(s[i]);
        w += (l < 0 ? TALK_SPACE : TALK_LETTERS[l].w + TALK_GAP) * TALK_H;
    }
    return w;
}

/* As talk_words below, in those letters, with the line at y. */
static void talk_drawn(const HudTalk *k, int first, int end, float x, float y)
{
    const float h = TALK_H * g_tscale;
    for (int i = first; i < end; i++) {
        const int l = talk_letter(k->text[i]);
        if (l < 0) {
            x += TALK_SPACE * h;
            continue;
        }
        sprite_part((g_tscale > 0.8f ? SPR_TALK : SPR_TALK_S) + TALK_LETTERS[l].strip, x, y - h, h * TALK_ROOM, (float)TALK_LETTERS[l].cell / TALK_CELLS,
                    ((float)TALK_LETTERS[l].cell + TALK_LETTERS[l].w / TALK_CELL) / TALK_CELLS, k->marked[i] ? C_FIELD_TEAL : C_INK);
        x += (TALK_LETTERS[l].w + TALK_GAP) * h;
    }
}

/* Who's speaking, on a yellow tab at the bubble's top left. */
static void talk_tab(const char *name)
{
    const float h = 29, w = letters_wide(name) * h, x0 = 190, x1 = x0 + w + 44;
    const float edge[] = {x0 - 1, 67, x1 + 5, 57, x1 - 1, 109, x0 - 7, 113}, face[] = {x0 + 3, 71, x1, 61.5f, x1 - 5, 105, x0 - 2, 109};
    soft_shape(edge, 4, 0, 0, 1, C_INK);
    soft_shape(face, 4, 0, 0, 1, V_YELLOW);
    letters(name, x0 + 20, 86.5f, w + 1, h, C_INK);
}

/* Part of what's said, on one line; returns how wide it is. Its letters are black, or teal where the game colours them. */
static float talk_words(const HudTalk *k, int first, int end, float x, float y, int draw)
{
    const float x0 = x;
    for (int i = first; i < end;) {
        char run[sizeof k->text];
        const int mark = k->marked[i];
        int n = 0;
        while (i < end && k->marked[i] == mark)
            run[n++] = k->text[i++];
        run[n] = 0;
        if (draw)
            text(FONT_TALK, x, y - g_font_base[FONT_TALK] * g_tscale / g_scale, 0, mark ? C_FIELD_TEAL : C_INK, run);
        x += text_width(FONT_TALK, run);
    }
    return x - x0;
}

int menu_talk_box(const HudTalk *said)
{
    static HudTalk page;
    const HudTalk *const k = &page;
    static const void *bubble;
    static unsigned long last;
    static double t_in, t_button;
    const unsigned long f = d3d_frame();
    const double t = now_ms();
    int v0, sv0, ours, start[5], lines = 0;
    float in, wide = 0;
    page = *said;
    if (k->bubble == bubble && f == last) /* the game goes over it more than once a frame */
        return 1;
    if (!in_game_begin())
        return 0;
    if (k->bubble != bubble || f - last > 2)
        t_in = t;
    bubble = k->bubble, last = f;
    if (!k->button)
        t_button = t;
    v0 = g_nv, sv0 = g_nsv;
    ours = talk_lettered(k->text);
    if (ours)
        hudkit_talk_wrap(page.text, TALK_W_BUTTON / 0.8f, talk_wide);
    talk_shape(0, 6.5f, 8, V_YELLOW);
    talk_shape(0, 0, 0, C_INK);
    talk_shape(1, 0, 0, V_IVORY);
    if (k->name[0])
        talk_tab(k->name);
    start[0] = 0;
    for (int i = 0; k->text[i] && lines < 3; i++)
        if (k->text[i] == '\n')
            start[++lines] = i + 1;
    start[++lines] = (int)strlen(k->text) + 1;
    for (int i = 0; i < lines; i++)
        wide = fmaxf(wide, (ours ? talk_wide(k->text + start[i], start[i + 1] - 1 - start[i]) : talk_words(k, start[i], start[i + 1] - 1, 0, 0, 0)) /
                               (i ? TALK_W_BUTTON : TALK_W));
    g_fade = k->fade;
    g_tscale = wide > 1 ? 1 / wide : 1;
    if (lines > 2 && g_tscale > TALK_SMALL)
        g_tscale = TALK_SMALL;
    for (int i = 0; i < lines; i++) {
        const int end = start[i + 1] - 1 < k->shown ? start[i + 1] - 1 : k->shown;
        const float y = lines > 2 ? 148 + 39 * (float)i : 166 + 53 * (float)i;
        if (end > start[i] && ours)
            talk_drawn(k, start[i], end, 222, y + 3);
        else if (end > start[i])
            talk_words(k, start[i], end, 222, y, 1);
    }
    g_tscale = 1;
    g_fade = 1;
    if (k->button) { /* what to press, as the controller in use has it: it bobs */
        const float bob = 2.5f * sinf((float)fmod((t - t_button) / 1000, 1000) * 6), r = 21 * ease_back((float)((t - t_button) / 180));
        soft_disc(1062, 203 + bob, r, 0, 0, 1, C_INK);
        if (r > 15)
            button_icon(BTN_A, 1062 - 17, 203 + bob - 17, 34);
    }
    in = ease_back((float)((t - t_in) / 200)); /* it pops out of its tail */
    if (in < 1 || t - t_in < 200) {
        for (Vertex *v = g_v + v0; v < g_v + g_nv; v++) {
            v->x = X(891) + (v->x - X(891)) * in;
            v->y = Y(300) + (v->y - Y(300)) * in;
        }
        for (Vertex *v = g_sv + sv0; v < g_sv + g_nsv; v++) { /* its letters */
            v->x = X(891) + (v->x - X(891)) * in;
            v->y = Y(300) + (v->y - Y(300)) * in;
        }
    }
    screen_end();
    return 1;
}

/* A point of the talk icon's model on the canvas, where the game puts it; 0 if it's behind the camera. */
static int icon_point(const float *place, float x, float y, float out[2])
{
    const float w = x * place[2] + y * place[5] + place[8];
    if (w < 0.0001f)
        return 0;
    out[0] = canvas_left() + (canvas_right() - canvas_left()) * (x * place[0] + y * place[3] + place[6]) / w;
    out[1] = canvas_top() + (canvas_bottom() - canvas_top()) * (x * place[1] + y * place[4] + place[7]) / w;
    return 1;
}

/* A shape on the talk icon's model, grow[0] and [1] larger about the bubble's middle and moved by dx, dy, where the game
 * puts it. */
static void icon_shape(const float *place, const float *p, int n, const float *mid, const float *grow, float dx, float dy, DWORD c)
{
    float q[16];
    for (int i = 0; i < n && i < 8; i++) {
        if (!icon_point(place, mid[0] + (p[2 * i] - mid[0]) * grow[0] + dx, mid[1] + (p[2 * i + 1] - mid[1]) * grow[1] + dy, q + 2 * i))
            return;
    }
    soft_shape(q, n, 0, 0, 1, c);
}

/* One of the title menu's letters on it, from x across, `tall` units high with its middle at y. */
static void icon_letter(const float *place, int i, float x, float y, float tall, DWORD c)
{
    const float x1 = x + LETTERS[i].w * tall, from = (float)LETTERS[i].cell / LETTER_CELLS;
    Vertex *v = g_sv + g_nsv;
    float p[4][2];
    if (!icon_point(place, x, y + tall / 2, p[0]) || !icon_point(place, x1, y + tall / 2, p[1]) || !icon_point(place, x, y - tall / 2, p[2]) ||
        !icon_point(place, x1, y - tall / 2, p[3]) ||
        sprite_part((p[2][1] - p[0][1] > 44 ? SPR_LETTERS : SPR_LETTERS_S) + LETTERS[i].strip, 0, 0, 10, from, from + LETTERS[i].w / LETTER_CELL / LETTER_CELLS, c) <= 0)
        return;
    for (int k = 0; k < 6; k++) { /* sprite_part's corners: 0 1 2, 1 3 2 */
        static const int CORNER[6] = {0, 1, 2, 1, 3, 2};
        v[k].x = X(p[CORNER[k]][0]) - 0.5f;
        v[k].y = Y(p[CORNER[k]][1]) - 0.5f;
    }
}

/* The title menu's letters on it, `tall` units high with their middle at x, y, or less where they'd be wider than `most`. */
static void icon_letters(const float *place, const char *s, float x, float y, float tall, float most, DWORD c)
{
    enum { N = sizeof LETTERS / sizeof LETTERS[0] };
    tall = letters_height(s, most, tall);
    x -= letters_wide(s) * tall / 2;
    for (; *s; s++) {
        int i = 0;
        while (i < N && LETTERS[i].c != *s)
            i++;
        if (i == N)
            continue;
        icon_letter(place, i, x, y, tall, c);
        x += (LETTERS[i].w + LETTER_GAP) * tall;
    }
}

/* A little speech bubble, as the game's is: with sound bars in it, as the calls' strip has, a design's size (not below 0),
 * or START and its button in a wider one. The icon's model is about 5 units wide (that one's 7), y up. */
enum { BUBBLE_TALK = -1, BUBBLE_START = -2 };
static int bubble_icon(const float *place, int size)
{
    static const float start_body[] = {3.95f, 4.9f, 4.55f, 7.95f, 9.1f, 8.3f, 11.25f, 7.3f, 11.2f, 4.5f, 9.3f, 3.25f, 5.2f, 3.55f};
    static const float start_tail[] = {4.5f, 4.6f, 6.3f, 4.0f, 5.9f, 3.4f, 4.1f, 2.75f, 5.0f, 3.9f};
    static const float body[] = {4.65f, 5.15f, 5.1f, 7.75f, 7.65f, 8.25f, 8.8f, 7.0f, 8.8f, 4.7f, 7.8f, 3.55f, 5.3f, 3.95f};
    static const float tail[] = {5.0f, 4.7f, 6.0f, 4.0f, 5.5f, 3.8f, 3.8f, 3.15f, 4.95f, 4.2f};
    static const float tall[5] = {1.1f, 2.2f, 1.55f, 2.5f, 1.25f};
    static const float middle[2][2] = {{6.72f, 5.9f}, {7.6f, 5.8f}}, edge[2][2] = {{1.15f, 1.15f}, {1.085f, 1.13f}}, same[2] = {1, 1};
    const int wide = size == BUBBLE_START;
    const float t = (float)fmod(now_ms(), 1e6) / 1000, *const mid = middle[wide];
    float at[2], top[2];
    unsigned long x, y, w, h, sw, sh;
    int split;
    if (!place)
        return hud_style_now() == 2 && ready() && DEV && !photo_active();
    d3d_viewport(&x, &y, &w, &h, &sw, &sh);
    if (!in_game_begin())
        return 0;
    split = sw && sh && hudkit_split_viewport(w, h, sw, sh);
    if (split) { /* in that player's part of the screen */
        const float bx = (float)g_bw / (float)sw, by = (float)g_bh / (float)sh;
        g_view_on = 1;
        g_view_x0 = (float)x * bx, g_view_x1 = (float)(x + w) * bx;
        g_view_y0 = (float)y * by, g_view_y1 = (float)(y + h) * by;
    }
    for (int layer = 0; layer < 3; layer++) {
        const float *const grow = layer < 2 ? edge[wide] : same, dx = layer ? 0 : 0.14f, dy = layer ? 0 : -0.17f;
        const DWORD c = layer == 0 ? 0xFF966400u : layer == 1 ? C_INK : V_YELLOW;
        icon_shape(place, wide ? start_tail : tail, 5, mid, grow, dx, dy, c);
        icon_shape(place, wide ? start_body : body, 7, mid, grow, dx, dy, c);
    }
    if (size >= 0)
        icon_letters(place, graffkit_size_name(size), 6.72f, 5.92f, 1.85f, 2.6f, C_INK);
    if (wide)
        icon_letters(place, "START", 7.6f, 7.0f, 1.3f, 5.2f, C_INK);
    if (wide && icon_point(place, 7.6f, 4.9f, at) && icon_point(place, 7.6f, 6.0f, top))
        button_icon(BTN_START, at[0] - (at[1] - top[1]), top[1], 2 * (at[1] - top[1]));
    for (int i = 0; i < 5 && size == BUBBLE_TALK; i++) {
        const float move = 0.62f + 0.38f * fabsf(sinf(t * (3.1f + 0.7f * (float)i) + (float)i * 1.9f));
        const float x0 = 5.5f + 0.54f * (float)i, up = tall[i] / 2 * move;
        const float bar[8] = {x0, 5.92f - up, x0 + 0.3f, 5.92f - up, x0 + 0.3f, 5.92f + up, x0, 5.92f + up};
        icon_shape(place, bar, 4, mid, same, 0, 0, C_INK);
    }
    screen_end();
    g_view_on = 0;
    return 1;
}

int menu_talk_icon(const float *place)
{
    return bubble_icon(place, BUBBLE_TALK);
}

int menu_start_icon(const float *place)
{
    return bubble_icon(place, BUBBLE_START);
}

int menu_size_icon(const float *place, int size)
{
    return bubble_icon(place, size);
}

/* After a mission's been lost: have another go, or leave. It goes up and down, as the game's does. */
int menu_retry(int again, int to_garage)
{
    static GarageAnim anim;
    const double t = now_ms();
    const float R = board_right(), k = R - board_left() < 2200 ? 0.8f : 1.0f, x = R - 200 * k;
    const char *const NAME[2] = {"RETRY", to_garage ? "BACK TO GARAGE" : "BACK TO TITLE"};
    const int choice = !again;
    float in, e;
    if (!menu_versus_ready() || !screen_begin())
        return 0;
    garage_anim(&anim, choice, t, &in, &e);
    for (int i = 0; i < 2; i++) {
        const int on = i == choice;
        const float z = (on ? 190 * (0.7f + 0.3f * ease_back((float)((t - anim.t_move) / 240))) : 130) * k, cy = 960 + 214 * (float)i * k, off = 500 * (1 - in);
        menu_tile(TX(x + off - z / 2), TB(cy - z / 2), TB(z), -1, on, 1, 0);
        if (i == 0)
            letters("RE", TX(x + off) - letters_wide("RE") * TB(z * 0.4f) / 2, TB(cy), TB(z), TB(z * 0.4f), C_INK);
        else {
            const float c = x + off;
            const float p[8] = {c - z * 0.05f, cy - z * 0.09f, c + z * 0.33f, cy - z * 0.09f, c + z * 0.33f, cy + z * 0.09f, c - z * 0.05f, cy + z * 0.09f};
            const float q[6] = {c - z * 0.34f, cy, c, cy - z * 0.3f, c, cy + z * 0.3f};
            board_shape(p, 4, C_INK);
            board_shape(q, 3, C_INK);
        }
        if (on) { /* what it is, on a plate beside it */
            const float w = letters_wide(NAME[i]) * 60 * k + 100, l = x - 130 * k - w;
            g_fade = in * e;
            soft_box(TX(l), TB(cy - 55), TX(l + w), TB(cy + 55), C_FIELD);
            letters(NAME[i], TX(l + 50), TB(cy), TB(w), TB(60 * k), C_INK);
            g_fade = 1;
        }
    }
    title_footer(choice ? to_garage ? "Head back to the Garage." : "Give up and go to the title screen." : "Try it again from the start.", KEYS_LIST, 1, e);
    screen_end();
    return 1;
}

static const DWORD PLAYER_COLOUR[4] = {0xFFFF8C28u, 0xFFBEDC28u, 0xFF3C82E6u, 0xFF3CBE5Au};

int menu_scores_ready(void)
{
    return DEV && g_spr[SPR_VS_FACES].aw && g_spr[SPR_LETTERS].aw;
}

/* The players' scores in a match (Graffiti Wars and the like), and in the story's battles: a black plate each with their
 * colour and number, their face and how many. In the middle between four players' screens, near the bottom otherwise. */
static void draw_scores(void)
{
    static int last[4];
    static double t_last[4];
    HudScores s;
    const double t = now_ms();
    const float k = fminf((float)g_settings.hud_size / 100.0f, 1.2f), h = 58 * k, w = 270 * k, step = 296 * k;
    if (!hud_scores(&s) || !menu_scores_ready())
        return;
    g_fade = 1;
    g_italic = 0;
    for (int i = 0; i < s.n; i++) {
        const int p = s.p[i].player, named = p >= 0 && p < 4;
        const float x0 = 1280 + step * ((float)i - (float)(s.n - 1) / 2) - w / 2, cy = s.middle ? 720 : canvas_bottom() * 1.5f - 138, y0 = cy - h / 2, y1 = cy + h / 2;
        const float tab = (named ? 66 : 20) * k, face = h - 8 * k, fx = x0 + tab + 18 * k;
        const DWORD colour = named ? PLAYER_COLOUR[p] : V_RED;
        char n[8];
        float pop, dh;
        if (s.p[i].score != last[i])
            last[i] = s.p[i].score, t_last[i] = t;
        pop = 1 + 0.35f * (1 - ease_out(progress(t_last[i], 260)));
        pgram(TX(x0), TB(y0), TX(x0 + w), TB(y1), 0.25f, C_INK);
        pgram(TX(x0), TB(y0), TX(x0 + tab), TB(y1), 0.25f, colour);
        if (s.p[i].team) /* whose side they're on */
            pgram(TX(x0 + tab), TB(y1 - 7 * k), TX(x0 + w), TB(y1), 0.25f, s.p[i].team == 1 ? C_FIELD : C_CYAN);
        if (named) {
            const char tag[3] = {(char)('1' + p), 'P', 0};
            letters(tag, TX(x0 + 40 * k) - letters_wide(tag) * TB(24 * k) / 2, TB(cy), TB(60 * k), TB(24 * k), C_INK);
        }
        if (s.p[i].face >= 0 && s.p[i].face < 33)
            versus_picture(SPR_VS_FACES, s.p[i].face, 11, fx, cy - face / 2, fx + face, cy + face / 2, C_WHITE);
        snprintf(n, sizeof n, "%d", s.p[i].score < 0 ? 0 : s.p[i].score > 999 ? 999 : s.p[i].score);
        dh = 40 * k * pop;
        letters(n, TX((fx + face + x0 + w) / 2) - letters_wide(n) * TB(dh) / 2, TB(cy - (s.p[i].team ? 3 * k : 0)), TB(130 * k), TB(dh), C_WHITE);
    }
}


/* One player's card: their skater, name and stats. */
static void versus_card(const VersusSelect *v, int i, float x, float y, float w, float h, float bar[7], float e, int face)
{
    static const char *const STAT[7] = {"Stamina", "G-Stamina", "Spray", "Graffiti", "Acceleration", "Cornering", "Grind"};
    const int on = v->player[i].on;
    const float z = w > 700 ? 300.0f : 236.0f, sx = x + z + 60, bx = sx + (w > 700 ? 250.0f : 186.0f), k = w > 700 ? 1.0f : 0.78f;
    const DWORD colour = PLAYER_COLOUR[i];
    char tag[4] = {(char)('1' + i), 'P', 0};
    if (v->player[i].com)
        memcpy(tag, "COM", 4);
    soft_box(TX(x), TB(y), TX(x + w), TB(y + h), C_INK);
    soft_box(TX(x), TB(y), TX(x + w), TB(y + 12), on ? colour : C_OFF);
    if (!on) {
        letters(tag, TX(x + 36), TB(y + 76), TB(200), TB(60), C_FAINT);
        info_line(FONT_SMALL, 1.5f, TX(x + w / 2) - text_width(FONT_SMALL, "Not playing") * 0.75f, TB(y + h / 2), C_FAINT, "Not playing");
        return;
    }
    if (v->player[i].done) {
        const float g = 8 + 3 * sinf((float)fmod(now_ms() / 1000.0 * 6, 6.2831853));
        soft_box(TX(x + 30 - g), TB(y + 36 - g), TX(x + 30 + z + g), TB(y + 36 + z + g), colour);
    }
    soft_box(TX(x + 30), TB(y + 36), TX(x + 30 + z), TB(y + 36 + z), C_OFF);
    g_fade = e;
    if (face >= 0)
        versus_picture(SPR_VS_FACES, face, 11, x + 30, y + 36, x + 30 + z, y + 36 + z, C_WHITE);
    else
        info_line(FONT_SMALL, 6, TX(x + 30 + z / 2) - text_width(FONT_SMALL, "?") * 3, TB(y + 36 + z / 2), C_CYAN, "?");
    g_fade = 1;
    { /* the tag, then the name */
        const float ty = y + 36 + z + (h - 36 - z) / 2 + 2, tw = letters_wide(tag) * 44 + 36;
        char name[24];
        soft_box(TX(x + 30), TB(ty - 36), TX(x + 30 + tw), TB(ty + 36), colour);
        letters(tag, TX(x + 48), TB(ty), TB(200), TB(44), C_INK);
        snprintf(name, sizeof name, "%s", face >= 0 && v->player[i].name ? v->player[i].name : "LOCKED");
        CharUpperA(name);
        g_fade = e;
        letters(name, TX(x + 30 + tw + 26), TB(ty), TB(sx + 60 - x - 30 - tw > 0 ? w - tw - 110 : w), TB(60), C_FIELD);
        g_fade = 1;
    }
    for (int j = 0; j < 7; j++) {
        const float cy = y + 56 + (float)j * (z > 250 ? 42.0f : 36.0f), full = x + w - 30 - bx;
        const float want = face >= 0 ? v->player[i].stat[j] : 0;
        bar[j] += (want - bar[j]) * 0.18f;
        info_line(FONT_SMALL, 1.15f * k, TX(sx), TB(cy), C_WHITE, STAT[j]);
        soft_box(TX(bx), TB(cy - 9), TX(bx + full), TB(cy + 9), C_OFF);
        soft_box(TX(bx), TB(cy - 9), TX(bx + full * clamp01(bar[j])), TB(cy + 9), C_CYAN);
    }
}

int menu_versus_select(const VersusSelect *v)
{
    static GarageAnim page, card[4];
    static float bars[4][7];
    const double t = now_ms();
    const float L = board_left(), R = board_right(), z = 92, step = 100, cy = 775, pulse = 4 * sinf((float)fmod(t / 1000.0 * 6, 6.2831853));
    const float w = fminf(850, 1280 - 2.65f * step - 20 - (L + 24)), h = 440;
    float in, e;
    if (!menu_versus_ready() || !screen_begin())
        return 0;
    garage_anim(&page, 0, t, &in, &e);
    screen_back(C_FIELD_TEAL, C_FIELD_TEAL_LOW, 760, C_FIELD_TEAL_LOW, t);
    for (int i = 0; i < 4; i++) {
        const int c = v->player[i].cell, face = c >= 0 && c < VERSUS_CELLS && v->cell[c].open ? v->cell[c].face : -1;
        const float away = 1100 * (1 - in) * (i & 1 ? 1.0f : -1.0f);
        float none;
        garage_anim(&card[i], c, t, &none, &e);
        versus_card(v, i, (i & 1 ? R - 24 - w : L + 24) + away, i < 2 ? cy - 50 - h : cy + 50, w, h, bars[i], e, face >= 0 && face < 33 ? face : -1);
    }
    g_fade = in;
    for (int i = 0; i < VERSUS_CELLS; i++) {
        const float x = 1280 + step * v->cell[i].x, y = cy + step * v->cell[i].y, r = z / 2 * in;
        int by = -1, n = 0;
        for (int p = 0; p < 4; p++)
            if (v->player[p].on && v->player[p].cell == i) {
                const float g = 9 + (v->player[p].done ? 0 : pulse) + 8 * (float)n++;
                by = by < 0 ? p : by;
                soft_box(TX(x - r - g), TB(y - r - g), TX(x + r + g), TB(y + r + g), PLAYER_COLOUR[p]);
            }
        soft_box(TX(x - r), TB(y - r), TX(x + r), TB(y + r), C_INK);
        if (v->cell[i].open && v->cell[i].face >= 0 && v->cell[i].face < 33)
            versus_picture(SPR_VS_FACES, v->cell[i].face, 11, x - r + 5, y - r + 5, x + r - 5, y + r - 5, C_WHITE);
        else
            info_line(FONT_SMALL, 2, TX(x) - text_width(FONT_SMALL, "?"), TB(y), 0xFF5A969Bu, "?");
    }
    screen_layer();
    for (int p = 0; p < 4; p++) { /* whose each cursor is */
        const int c = v->player[p].cell;
        char tag[4] = {(char)('1' + p), 'P', 0};
        float x, y;
        if (!v->player[p].on || c < 0 || c >= VERSUS_CELLS)
            continue;
        if (v->player[p].com)
            memcpy(tag, "COM", 4);
        x = 1280 + step * v->cell[c].x + (p & 1 ? z / 2 - 34 : -z / 2 - 12), y = cy + step * v->cell[c].y + (p > 1 ? z / 2 - 22 : -z / 2 - 14);
        soft_box(TX(x), TB(y), TX(x + letters_wide(tag) * 24 + 14), TB(y + 36), PLAYER_COLOUR[p]);
        letters(tag, TX(x + 7), TB(y + 18), TB(120), TB(24), C_INK);
    }
    g_fade = 1;
    page_heading("CHOOSE A SKATER", game_picture(SPR_GAME_SKATER), in);
    if (v->asking) {
        static const char *const WORDS[3] = {"OK", "NO", "GRAFFITI"};
        static const char *const FOOT[3] = {"Let's go!", "Go back and change your skaters.", "Change what each player sprays."};
        screen_layer();
        answers_band("READY TO GO", "Is this what ya want?", WORDS, 3, v->answer);
        title_footer(FOOT[v->answer >= 0 && v->answer < 3 ? v->answer : 0], KEYS_SKATER_BACK, 1, 1);
    }
    else
        title_footer("Everyone pick a skater.", KEYS_SHEET, 1, 1);
    screen_end();
    return 1;
}

/* A box with the cursor's cyan frame round it. */
static void editor_framed(float x0, float y0, float x1, float y1, float g, DWORD c)
{
    soft_box(TX(x0 - g - 6), TB(y0 - g - 6), TX(x1 + g + 6), TB(y1 + g + 6), 0xFF00E5FFu);
    soft_box(TX(x0 - 6), TB(y0 - 6), TX(x1 + 6), TB(y1 + 6), C_INK);
    soft_box(TX(x0), TB(y0), TX(x1), TB(y1), c);
}

/* One of the game's textures over a box in board units. */
static void versus_shown(const VersusPicture *p, float x0, float y0, float x1, float y1)
{
    static const int corner[6] = {0, 1, 2, 1, 3, 2};
    float s[2] = {1, 1}, u1 = p->u1, v1 = p->v1;
    IDirect3DBaseTexture9 *tex = p->texture && g_nshown < (int)(sizeof g_shown / sizeof g_shown[0])
                                     ? tex_get((IDirect3DDevice9 *)DEV, (const XD3DPixelContainer *)p->texture, s) : NULL;
    if (!tex)
        return;
    if (p->pixels && s[0] < 1) /* one addressed by its pixels */
        u1 *= s[0], v1 *= s[1];
    else if (p->pixels)
        u1 = v1 = 1;
    g_shown[g_nshown].tex = tex;
    for (int i = 0; i < 6; i++) {
        const int c = corner[i];
        g_shown[g_nshown].v[i] = (Vertex){X(TX(c & 1 ? x1 : x0)) - 0.5f, Y(TB(c & 2 ? y1 : y0)) - 0.5f, 0, 1, with_alpha(C_WHITE, g_fade),
                                          c & 1 ? u1 : p->u0, c & 2 ? v1 : p->v0};
    }
    g_nshown++;
}

/* One player's card: the five sizes with what they'd spray, then the size being changed, its design and OK. */
static void versus_wall(const VersusGraffiti *v, int i, float x, float y, float w, float h, float t_ready, float e)
{
    static const char *const SIZE[PICK_SIZES] = {"SS", "S", "M", "L", "XL"};
    const float k = w / 1200, tall = 118 * k;
    const DWORD colour = PLAYER_COLOUR[i];
    const char tag[3] = {(char)('1' + i), 'P', 0};
    const int on = v->player[i].on, at = v->player[i].at, size = v->player[i].size;
    float px = x + 30 * k;
    char words[3][24];
    soft_box(TX(x), TB(y), TX(x + w), TB(y + h), C_INK);
    soft_box(TX(x), TB(y), TX(x + w), TB(y + 12), on ? colour : C_OFF);
    if (!on) {
        letters(tag, TX(x + 36), TB(y + 76), TB(200), TB(60), C_FAINT);
        info_line(FONT_SMALL, 1.5f, TX(x + w / 2) - text_width(FONT_SMALL, "Not playing") * 0.75f, TB(y + h / 2), C_FAINT, "Not playing");
        return;
    }
    {
        const float tw = letters_wide(tag) * 44 + 36;
        char name[24];
        soft_box(TX(x + 30 * k), TB(y + 34), TX(x + 30 * k + tw), TB(y + 106), colour);
        letters(tag, TX(x + 30 * k + 18), TB(y + 70), TB(200), TB(44), C_INK);
        snprintf(name, sizeof name, "%s", v->player[i].name ? v->player[i].name : "");
        CharUpperA(name);
        letters(name, TX(x + 30 * k + tw + 26), TB(y + 70), TB(w - tw - 120), TB(54), C_FIELD);
    }
    for (int s = 0; s < v->sizes; s++) { /* each in its own shape; the widest is a little lower to fit */
        const float ph = v->sizes == 1 ? 180 : s == PICK_SIZES - 1 ? 82 * k : tall, pw = ph * PICK_WIDE[s], py = v->sizes == 1 ? y + 144 : y + 196 - ph / 2;
        const int now = s == size;
        if (now)
            soft_box(TX(px - 11 * k), TB(py - 11 * k), TX(px + pw + 11 * k), TB(py + ph + 11 * k), colour);
        soft_box(TX(px - 5 * k), TB(py - 5 * k), TX(px + pw + 5 * k), TB(py + ph + 5 * k), C_INK);
        soft_box(TX(px), TB(py), TX(px + pw), TB(py + ph), C_OFF);
        versus_shown(&v->player[i].picture[s], px, py, px + pw, py + ph);
        if (v->sizes == 1) {
            info_line(FONT_SMALL, 1.3f, TX(px + pw + 44 * k), TB(py + ph / 2), C_WHITE, "This mission only uses size SS.");
            break;
        }
        letters(SIZE[s], TX(px + pw / 2) - letters_wide(SIZE[s]) * TB(34) / 2, TB(y + 292), TB(200), TB(34), now ? colour : C_WHITE);
        px += pw + 34 * k;
    }
    if (v->sizes == 1)
        snprintf(words[0], sizeof words[0], v->player[i].own ? "MY OWN" : "GAME'S");
    else
        snprintf(words[0], sizeof words[0], "%s %s", v->player[i].own ? "OWN" : "SIZE", SIZE[size]);
    if (v->player[i].number >= 0)
        snprintf(words[1], sizeof words[1], "%s %d", v->player[i].own ? "OWN" : "DESIGN", v->player[i].number + 1);
    else
        snprintf(words[1], sizeof words[1], v->player[i].none ? "NONE SAVED" : "PICK ONE");
    snprintf(words[2], sizeof words[2], at == WALL_READY ? "READY" : "OK");
    px = x + 30 * k;
    for (int b = 0; b < 3; b++) {
        static const float WIDE[3] = {340, 480, 270};
        const int mine = b == (at == WALL_SIZE ? 0 : at == WALL_DESIGN ? 1 : 2), ready = at == WALL_READY, lit = mine && !ready;
        const float bw = WIDE[b] * k, y0 = y + 356, y1 = y0 + 100, cy = y0 + 50, room = b < 2 ? bw - 110 * k : bw - 40 * k;
        const float grow = ready && b == 2 ? 10 * (1 - t_ready) : 0, high = 46 * (k < 0.85f ? 0.85f : 1);
        const float full = letters_wide(words[b]) * high, ww = full > room ? room : full;
        const DWORD ink = lit || b == 2 ? C_INK : ready ? C_FAINT : C_WHITE;
        if (lit)
            editor_framed(px, y0, px + bw, y1, 4 + 2 * sinf((float)fmod(now_ms() / 1000.0 * 6, 6.2831853)), C_WHITE);
        else
            soft_box(TX(px - grow), TB(y0 - grow), TX(px + bw + grow), TB(y1 + grow), b < 2 ? C_OFF : ready ? colour : C_CYAN);
        g_fade = mine ? e : 1;
        letters(words[b], TX(b < 2 ? px + 30 * k : px + (bw - ww) / 2), TB(cy), TB(room), TB(high), ink);
        g_fade = 1;
        for (int s = -1; s <= 1 && b < 2 && !ready; s += 2) { /* up and down change it */
            const float ax = px + bw - 46 * k, ay = cy + (float)s * 10, p[6] = {ax - 20 * k, ay, ax + 20 * k, ay, ax, ay + (float)s * 24};
            board_shape(p, 3, lit ? C_INK : C_FAINT);
        }
        px += bw + 25 * k;
    }
}

/* What each player sprays: a card for each, laid out as the character select's are. */
int menu_versus_graffiti(const VersusGraffiti *v)
{
    static GarageAnim page, card[4];
    static double t_ready[4];
    static int was[4];
    const double t = now_ms();
    const float L = board_left(), R = board_right(), w = fminf(1220, (R - L) / 2 - 60), h = 486;
    int waiting = 0;
    float in, e;
    if (!menu_versus_ready() || !screen_begin())
        return 0;
    garage_anim(&page, 0, t, &in, &e);
    screen_back(C_FIELD_TEAL, C_FIELD_TEAL_LOW, 760, C_FIELD_TEAL_LOW, t);
    for (int i = 0; i < 4; i++) {
        const float away = 1400 * (1 - in) * (i & 1 ? 1.0f : -1.0f);
        const int ready = v->player[i].at == WALL_READY;
        float none;
        garage_anim(&card[i], v->player[i].at * 100 + v->player[i].size * 1000 + v->player[i].number, t, &none, &e);
        if (ready != was[i])
            was[i] = ready, t_ready[i] = t;
        waiting += v->player[i].on && !ready;
        versus_wall(v, i, (i & 1 ? 1280 + 20 : 1280 - 20 - w) + away, i < 2 ? 306.0f : 824.0f, w, h, ease_out((float)((t - t_ready[i]) / 250)), e);
    }
    page_heading("PICK YOUR GRAFFITI", SPR_VS_MISSION + 3, in);
    title_footer(!waiting ? "Let's go!" : v->sizes == 1 ? "Pick a design. OK when you're ready." : "Pick a size, then its design. OK when you're ready.", KEYS_SHEET, 1, 1);
    screen_end();
    return 1;
}

/* ------------------------------------------------------------------ the graffiti editor */

int menu_editor_ready(void)
{
    return g_settings.title_menu && DEV && ready() && g_spr[SPR_LETTERS].aw && g_spr[SPR_EDIT_LETTERS].aw && !photo_active();
}

/* A letter by its place in the game's sheet, h high in a cell centred on (cx, cy). */
static void editor_letter(int n, float cx, float cy, float h, DWORD c)
{
    static const char PLAIN[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    if (n < 0 || n >= EDIT_LETTERS_ACROSS * (EDIT_LETTER_ROWS + 1))
        return;
    if (n < 36) {
        const char s[2] = {PLAIN[n], 0};
        letters(s, TX(cx) - letters_wide(s) * TB(h) / 2, TB(cy), TB(400), TB(h), c);
    }
    else {
        const float z = h * 1.6f, u = (float)(n % EDIT_LETTERS_ACROSS), v = (float)(n / EDIT_LETTERS_ACROSS - 1);
        sprite_piece(SPR_EDIT_LETTERS, TX(cx - z / 2), TB(cy - z / 2), TX(cx + z / 2), TB(cy + z / 2), u / EDIT_LETTERS_ACROSS, v / EDIT_LETTER_ROWS,
                     (u + 1) / EDIT_LETTERS_ACROSS, (v + 1) / EDIT_LETTER_ROWS, c);
    }
}

static int editor_page_of(int code) { return code < 0x5E ? code == 0x5D ? 0x5B : code : code + 0x3B; }

/* What the tool works with, on the dock's right-hand end at x, `k` of its full size. */
static void editor_values(const EditorPage *p, float x, float k)
{
    static const float NIB[5] = {14, 16, 18, 20, 24}; /* pixels of the canvas */
    char s[48];
    if (p->tool == EDIT_SPRAY || p->tool == EDIT_ERASER) {
        const float z = 190 * k, y = 1203 - z / 2, bx = p->tool == EDIT_SPRAY ? x : x + 860 * k;
        soft_box(TX(bx), TB(y), TX(bx + z), TB(y + z), 0xFF2E2F32u);
        soft_disc(TX(bx + z / 2), TB(1203), TB(NIB[p->nib] / 24 * 68 * k), 0, 0, 1, p->tool == EDIT_SPRAY ? p->colour : C_WHITE);
        if (p->tool == EDIT_SPRAY) {
            const float px = x + z + 30 * k, w = 53 * k, h = z / 8;
            for (int i = 0; i < 128; i++) {
                const unsigned char *c = p->palette + 3 * i;
                box(TX(px + w * (float)(i % 16)), TB(y + h * (float)(i / 16)), TX(px + w * (float)(i % 16 + 1)) + 0.4f, TB(y + h * (float)(i / 16 + 1)) + 0.4f, 0,
                    0xFF000000u | (DWORD)c[0] << 16 | (DWORD)c[1] << 8 | c[2]);
            }
            {
                const float cx = px + w * (float)p->colour_x, cy = y + h * (float)p->colour_y;
                editor_framed(cx - 4, cy - 4, cx + w + 4, cy + h + 4, 2, p->colour);
            }
        }
    }
    else if (p->tool == EDIT_ZOOM)
        for (int i = 0; i < 3; i++) {
            static const char *const BY[3] = {"X1", "X2", "X4"};
            const int on = i == p->zoom;
            const float z = (on ? 170 : 116) * k, cx = x + (600 + 180 * (float)i) * k;
            if (on)
                editor_framed(cx - z / 2, 1203 - z / 2, cx + z / 2, 1203 + z / 2, 4, C_WHITE);
            else
                soft_box(TX(cx - z / 2), TB(1203 - z / 2), TX(cx + z / 2), TB(1203 + z / 2), C_CYAN);
            letters(BY[i], TX(cx) - letters_wide(BY[i]) * TB(z * 0.4f) / 2, TB(1203), TB(z), TB(z * 0.4f), C_INK);
        }
    else if (p->tool == EDIT_STAMP) {
        for (int i = -2; i <= 2; i++) {
            const int n = (p->stamp + i + 64) % 64;
            const float z = (i ? 116 : 170) * k, cx = x + (600 + (float)i * 150 + (i ? i < 0 ? -28.0f : 28.0f : 0)) * k, pic = z * 0.4f;
            if (i)
                soft_box(TX(cx - z / 2), TB(1203 - z / 2), TX(cx + z / 2), TB(1203 + z / 2), C_CYAN);
            else
                editor_framed(cx - z / 2, 1203 - z / 2, cx + z / 2, 1203 + z / 2, 4, C_WHITE);
            sprite_piece(SPR_EDIT_STAMPS, TX(cx - pic), TB(1203 - pic), TX(cx + pic), TB(1203 + pic), (float)(n % 8) / 8, (float)(n / 8) / 8,
                         (float)(n % 8 + 1) / 8, (float)(n / 8 + 1) / 8, C_INK);
        }
    }
    else if (p->tool == EDIT_VIEW)
        for (int i = 1; i <= 7; i++) {
            const float cx = x + (560 + 80 * (float)(i - 1)) * k, r = (i == p->view ? 30 : 16) * k;
            soft_disc(TX(cx), TB(1203), TB(r), 0, 0, 1, i == p->view ? C_WHITE : C_CYAN);
        }
    else if (p->tool >= EDIT_FONTS) { /* the letters written, and which is being changed */
        const int fonts = p->tool == EDIT_FONTS, all = p->chosen < 0, empty = !all && p->letter[p->chosen] < 0;
        const char *const who = !all ? NULL : !fonts ? "All the letters" : p->chosen == -2 ? "All the English letters" : "All the Japanese letters";
        for (int i = 0; i < EDIT_SLOTS; i++) {
            const int n = p->letter[i], english = n < 36, on = i == p->chosen || (all && n >= 0 && (!fonts || (n < 0x99 && english == (p->chosen == -2))));
            const float z = 62 * k, bx = x + 1060 * k - (float)(EDIT_SLOTS - i) * 70 * k, y = 1250 - z / 2;
            if (on)
                soft_box(TX(bx - 5), TB(y - 5), TX(bx + z + 5), TB(y + z + 5), 0xFF00E5FFu);
            soft_box(TX(bx), TB(y), TX(bx + z), TB(y + z), on ? C_WHITE : n < 0 ? 0xFF2B3336u : C_CYAN);
            editor_letter(n, bx + z / 2, 1250, 38 * k, C_INK);
        }
        if (who)
            snprintf(s, sizeof s, "%s", who);
        else
            snprintf(s, sizeof s, empty ? "Letter %d is empty" : "Letter %d", p->chosen + 1);
        if (!empty && (fonts || p->tool == EDIT_DESIGN) && (all || !fonts || p->letter[p->chosen] < 0x99))
            snprintf(s + strlen(s), sizeof s - strlen(s), fonts ? ": font %d" : ": design %d", (fonts ? p->font : p->design) + 1);
        info_line(FONT_SMALL, 1.2f * k, TX(x + 10 * k), TB(1134), C_WHITE, s);
    }
}

/* The keyboard: the slots it writes to, three pages of letters, and what else can be done down the right. */
static void editor_keyboard(const EditorPage *p, float up)
{
    static const char *const PAGES[3] = {"JPN", "ENG", "ICON"}; /* as the rows go */
    static const int PAGE[3] = {1, 0, 2};
    const float wide = board_right() - board_left(), k = wide < 2420 ? wide / 2420 : 1.0f, down = (1 - up) * 480;
#define EX(x) (TX(1280 + ((x) - 1280) * k))
#define EY(y) (TB(1326 + ((y) - 1326) * k + down))
#define EBOX(x0, y0, x1, y1, c) soft_box(EX(x0), EY(y0), EX(x1), EY(y1), c)
    const float cy = 1326 + down;
    soft_box(canvas_left() - 4, EY(882), canvas_right() + 4, TB(1400), C_INK);
    soft_box(canvas_left() - 4, EY(874), canvas_right() + 4, EY(882), C_FIELD);
    for (int i = 0; i < EDIT_SLOTS; i++) {
        const float x = 140 + 110 * (float)i;
        const int on = i == p->slot;
        if (on)
            EBOX(x - 6, 902, x + 106, 990, 0xFF00E5FFu);
        EBOX(x, 908, x + 100, 984, on ? C_WHITE : 0xFF2E3A3Du);
        editor_letter(p->letter[i], 1280 + (x + 50 - 1280) * k, cy + (946 - 1326) * k, 44 * k, on ? C_INK : C_FIELD);
    }
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 18; c++) {
            const int code = p->key[r][c], on = r == p->row && c == p->col;
            const float y0 = 1006 + 78 * (float)r, y1 = y0 + 70;
            const char *word = NULL;
            float x0, x1;
            if (c == 0) {
                if (r > 2)
                    continue;
                x0 = 140, x1 = 340;
                word = PAGES[r];
            }
            else if (c < 16)
                x0 = 364 + 114 * (float)(c - 1), x1 = x0 + 106;
            else if (r == 0)
                x0 = c == 16 ? 2094.0f : 2261.0f, x1 = x0 + 159;
            else if (c == 17) {
                x0 = 2094, x1 = 2420;
                word = r == 1 ? "ERASE" : r == 2 ? "SPACE" : "ENTER";
            }
            else
                continue;
            if (on)
                EBOX(x0 - 8, y0 - 8, x1 + 8, y1 + 8, 0xFF00E5FFu);
            EBOX(x0, y0, x1, y1, on ? C_WHITE : c == 0 && PAGE[r] == p->page ? C_FIELD : c == 0 || c >= 16 ? 0xFF3A4446u : code == 0x386 ? 0xFF1E2628u : C_CYAN);
            {
                const float mx = 1280 + ((x0 + x1) / 2 - 1280) * k, my = cy + ((y0 + y1) / 2 - 1326) * k;
                const DWORD ink = on || (c == 0 && PAGE[r] == p->page) ? C_INK : c == 17 && r == 3 ? C_FIELD : c == 0 || c >= 16 ? C_WHITE : C_INK;
                if (word)
                    letters(word, TX(mx) - letters_wide(word) * TB(36 * k) / 2, TB(my), TB(400), TB(36 * k), ink);
                else if (c >= 16) {
                    const float d = c == 16 ? -24 * k : 24 * k, a[] = {mx + d, my, mx - d * 0.6f, my - 22 * k, mx - d * 0.6f, my + 22 * k};
                    board_shape(a, 3, ink);
                }
                else if (code == 0x334) /* the marks that change the letter before */
                    for (int i = 0; i < 2; i++)
                        soft_line(TX(mx + (18 * (float)i - 14) * k), TB(my - 14 * k), TX(mx + (18 * (float)i - 4) * k), TB(my + 6 * k), TB(7 * k), 0, 0, 1, ink);
                else if (code == 0x335) {
                    soft_disc(TX(mx), TB(my), TB(15 * k), 0, 0, 1, ink);
                    soft_disc(TX(mx), TB(my), TB(8 * k), 0, 0, 1, on ? C_WHITE : C_CYAN);
                }
                else if (code < 0x84)
                    editor_letter(editor_page_of(code), mx, my, 40 * k, ink);
            }
        }
#undef EX
#undef EY
#undef EBOX
}

void menu_editor(const EditorPage *p)
{
    static const char *const SIZE[PICK_SIZES] = {"SS", "S", "M", "L", "XL"};
    static const struct { const char *name, *help, *using; int keys; } TOOL[EDIT_TOOLS + EDIT_LETTER_TOOLS] = {
        {"SPRAY", "Draw with the spray can.", "Move the can and spray.", KEYS_SPRAY},
        {"ERASER", "Rub out part of it.", "Move the eraser and rub out.", KEYS_ERASE},
        {"ZOOM", "Get a closer look.", "Get a closer look.", KEYS_ZOOM},
        {"STAMP", "Stamp shapes onto it.", "Pick a shape and stamp it.", KEYS_STAMP},
        {"LETTERING", "Write on it.", "", KEYS_SKATER_BACK},
        {"ERASE ALL", "Start again on a clean wall.", "You can't undo this.", KEYS_SKATER_BACK},
        {"SAVE", "Keep it, ready to spray.", "Next, pick a place to save.", KEYS_SKATER_BACK},
        {"WRITE", "Write up to 15 letters.", "Write up to 15 letters.", KEYS_WRITE},
        {"FONTS", "Change the font.", "Pick a letter and its font.", KEYS_LETTER},
        {"MOVE LETTER", "Move the letters around.", "Pick a letter and move it.", KEYS_LETTER},
        {"LETTER SIZE", "Make the letters bigger or smaller.", "Pick a letter and its size.", KEYS_LETTER},
        {"TURN LETTERS", "Turn the letters round.", "Pick a letter and turn it.", KEYS_LETTER},
        {"CHANGE VIEW", "Change how deep the letters look.", "Change how deep the letters look.", KEYS_VIEW},
        {"CHANGE DESIGN", "Change how the letters are filled in.", "Pick a letter and its design.", KEYS_LETTER},
        {"DELETE", "Take letters away.", "Pick a letter to take away.", KEYS_DELETE},
    };
    static GarageAnim sizes, tools;
    const double t = now_ms();
    const int lettering = p->tool >= EDIT_TOOLS && !p->sizes;
    const float L = board_left(), R = board_right(), wide = R - L, k = wide < 2420 ? wide / 2420 : 1.0f;
    float in, e;
    int v0, s0;
    if (p->size < 0 || p->size >= PICK_SIZES || p->tool < 0 || p->tool >= EDIT_TOOLS + EDIT_LETTER_TOOLS || !screen_begin())
        return;
    if (p->sizes) {
        const float step = 240 * k, x0 = L + 210;
        float pop;
        garage_anim(&sizes, p->size, t, &in, &e);
        pop = 0.6f + 0.4f * ease_back((float)((t - sizes.t_move) / 260));
        page_heading("CREATE GRAFFITI", game_picture(SPR_GAME_CREATE), in);
        if (p->in > 0) {
            v0 = g_nv, s0 = g_nsv;
            garage_strip(1050, 1280);
            for (int i = 0; i < PICK_SIZES; i++) {
                const int on = i == p->size;
                const float z = (on ? 170 * pop : 112) * k, x = x0 + step * (float)i, h = z * (i == 0 || i == 4 ? 0.36f : 0.44f);
                menu_tile(TX(x - z / 2), TB(1165 - z / 2), TB(z), -1, on, 1, 0);
                letters(SIZE[i], TX(x) - letters_wide(SIZE[i]) * TB(h) / 2, TB(1165), TB(z), TB(h), C_INK);
            }
            garage_lean(v0, s0, 1165, (wide + 400) * (1 - ease_out(p->in)));
        }
        title_footer("Pick a tag size, will ya?", KEYS_SKATER_BACK, 1, p->in);
        screen_end();
        return;
    }
    garage_anim(&tools, p->tool, t, &in, &e);
    {
        char s[16];
        float w;
        page_heading(lettering ? "LETTERING" : p->old ? "EDIT GRAFFITI" : "CREATE GRAFFITI",
                     lettering ? SPR_EDIT_LETTERING : game_picture(p->old ? SPR_GAME_EDIT : SPR_GAME_CREATE), in);
        snprintf(s, sizeof s, "Size %s", SIZE[p->size]);
        w = text_width(FONT_SMALL, s) * 1.5f + 60;
        v0 = g_nv, s0 = g_nsv;
        soft_box(TX(L + 60), TB(272), TX(L + 60 + w), TB(322), C_INK);
        info_line(FONT_SMALL, 1, TX(L + 90), TB(297), C_WHITE, s);
        turn_drawn(v0, s0, TITLE_TILT, TX(L + 600), TB(196));
    }
    {
        const float down = 300 * (1 - in), x1 = R - 1120 * k;
        const int first = lettering ? EDIT_TOOLS : 0, n = lettering ? EDIT_LETTER_TOOLS : EDIT_TOOLS, open = p->in_use && !p->asked, typing = p->keyboard > 0;
        const float pop = 0.7f + 0.3f * ease_back((float)((t - tools.t_move) / 220));
        float x = L + 64;
        v0 = g_nv, s0 = g_nsv;
        soft_box(canvas_left() - 4, TB(1062), canvas_right() + 4, TB(1070), C_FIELD);
        soft_box(canvas_left() - 4, TB(1070), canvas_right() + 4, TB(1400), C_INK);
        for (int i = 0; i < n && !typing; i++) {
            const int on = first + i == p->tool, can = !lettering || !i || p->written;
            const float room = (on ? 136 : 100) * k, z = on ? room * pop : room, mid = x + room / 2;
            menu_tile(TX(mid - z / 2), TB(1244 - z / 2), TB(z), first + i == EDIT_DELETE ? SPR_EDIT_ERASE_ALL : SPR_EDIT_SPRAY + first + i, on,
                      on ? 1.0f : !can ? 0.25f : p->in_use ? 0.45f : 1.0f, 0);
            x += room + 28 * k;
        }
        if (!typing)
            letters(TOOL[p->tool].name, TX(L + 64), TB(1112), TB(900 * k), TB(44 * k), C_FIELD);
        g_fade = open ? 1.0f : 0.45f;
        if ((!lettering || p->written) && !typing)
            editor_values(p, x1, k);
        g_fade = 1;
        for (int i = v0; i < g_nv; i++)
            g_v[i].y += TB(down) * g_scale;
        for (int i = s0; i < g_nsv; i++)
            g_sv[i].y += TB(down) * g_scale;
    }
    if (p->keyboard > 0)
        editor_keyboard(p, ease_out(p->keyboard));
    if (p->asked) {
        static const char *const TITLE[3] = {"LEAVE THE EDITOR", "ERASE ALL", "SAVE GRAFFITI"};
        static const char *const SAY[3] = {"It'll all get erased, yo...", "You wanna erase this?", "Is this what ya want?"};
        editor_band(TITLE[p->asked - 1], SAY[p->asked - 1], p->no != 0);
    }
    title_footer(p->asked == 1 ? "Any graffiti you haven't saved will be lost." : p->in_use ? TOOL[p->tool].using : TOOL[p->tool].help,
                 p->asked || !p->in_use ? KEYS_SKATER_BACK : TOOL[p->tool].keys, 1, 1);
    screen_end();
}

/* ReJet's own actions on a controller, if the player has given them a button: a screenshot, photo mode. */
static void bind_actions(void)
{
    static BindPad prev[PAD_PORTS];
    const unsigned char *b = g_settings.binds.pad;
    for (unsigned p = 0; p < PAD_PORTS; p++) {
        XINPUT_GAMEPAD g;
        BindPad now;
        pads_read_all(p, &g, &now);
        if (!g_swallow) {
            if (bind_down(&now, b[ACT_SCREENSHOT]) && !bind_down(&prev[p], b[ACT_SCREENSHOT]))
                capture_screenshot();
            if (bind_down(&now, b[ACT_PHOTO]) && !bind_down(&prev[p], b[ACT_PHOTO]))
                photo_toggle();
        }
        prev[p] = now;
    }
}

void menu_frame(unsigned long frame_draws)
{
    if (!DEV || !ready())
        return;
    draw_splash(frame_draws);
    achievements_frame();
    if (g_swallow && !any_input_held())
        InterlockedExchange(&g_swallow, 0);
    {
        int key = InterlockedExchange(&g_open_request, 0) != 0, pad = pad_open_combo();
        bind_actions();
        int help = photo_frame(key || pad); /* Back and F1 leave photo mode */
        static int was_photo;
        if (was_photo && !photo_wanted()) /* leaving: buttons still held don't reach the game */
            InterlockedExchange(&g_swallow, 1);
        if (!was_photo && photo_wanted())
            g_photo_t0 = now_ms(); /* the overlay slides in */
        was_photo = photo_wanted();
        if (photo_active()) { /* no HUD, no menu */
            if (help) {
                draw_photo_help();
                draw_photo_panel();
            }
            draw_toasts();
            flush();
            return;
        }
        if (key || pad) {
            log_printf("menu: open (%s)\n", key ? "F1" : "Back");
            run_menu();
        }
    }
    draw_rejet_hud();
    draw_skip_prompt();
    draw_ach_banner();
    draw_now_playing();
    draw_fps();
    draw_debug();
    draw_toasts();
    flush();
}

void menu_init(const MenuHost *host)
{
    static int once;
    if (!once) {
        InitializeCriticalSection(&g_toast_lock);
        InitializeCriticalSection(&g_event_lock);
        if (!g_logo_px)
            load_logo();
        achievements_init();
        once = 1;
    }
    g_host = *host;
    snprintf(g_music_help, sizeof g_music_help, "Custom plays your own songs instead of the game's, from %s.", radio_folder_label());
    sync_from_settings(); /* the welcome message comes when the splash ends */
}

/* ------------------------------------------------------------------ the ReJet menu's pages */

/* The look of ReJet's other menus (docs/MENU_DESIGN.md; the user, 2026-12-30): the main page's tiles lean on the black
 * band under the logo; the others have a heading, black rows with the chosen one white and glowing, and the paused game
 * leaning on the right. Places are board units. */

#define ROW_PITCH 114
#define ROW_H 92

static float menu_glow(void) { return 0.5f + 0.5f * sinf((float)fmod(now_ms() / 1000.0, 6283.1853) * 5.7f); }

/* The rows' bold font, or the small one, a little larger, for letters it doesn't have. */
static int row_font(const char *s, float *k)
{
    for (const char *p = s; *p; p++)
        if ((unsigned char)*p < FIRST_CHAR || g_glyph[FONT_ROW][(unsigned char)*p - FIRST_CHAR].adv <= 0) {
            *k *= 1.45f;
            return FONT_SMALL;
        }
    return FONT_ROW;
}

/* A line in the rows' font, `k` times its size, centred on cy; align as text()'s. Returns its width. All canvas units. */
static float row_text(const char *s, float k, float x, float cy, int align, DWORD c)
{
    const int font = row_font(s, &k);
    float w;
    g_tscale = k;
    text(font, x, cy - g_font_px[font] * k / g_scale / 2, align, c, s);
    w = text_width(font, s);
    g_tscale = 1;
    return w;
}

static float row_text_width(const char *s, float k)
{
    const int font = row_font(s, &k);
    float w;
    g_tscale = k;
    w = text_width(font, s);
    g_tscale = 1;
    return w;
}

/* A black box, or the chosen one: `fill` inside an ink edge and a glow that jumps out and then pulses. */
static void glow_box(float x0, float y0, float x1, float y1, int on, DWORD fill)
{
    if (on) {
        const float g = (14 + 4 * menu_glow()) * (0.4f + 0.6f * ease_back(progress(g_t_sel, 200)));
        soft_box(TX(x0 - g), TB(y0 - g), TX(x1 + g), TB(y1 + g), 0xFF00E5FFu);
        soft_box(TX(x0 - 8), TB(y0 - 8), TX(x1 + 8), TB(y1 + 8), C_INK);
    }
    soft_box(TX(x0), TB(y0), TX(x1), TB(y1), fill);
}

/* The Achievements groups and Custom graffiti sizes: a tab each, with its count. */
static void menu_tabs(float x, float y, const char *const *name, const char *const *count, int n, int sel)
{
    for (int i = 0; i < n; i++) {
        const int on = i == sel;
        const float a = row_text_width(name[i], 0.8f) * 1.5f, w = a + row_text_width(count[i], 0.8f) * 1.5f + 78, up = on ? 6.0f : 0;
        if (on)
            soft_box(TX(x - 8), TB(y - up - 8), TX(x + w + 8), TB(y + 80 + up + 8), C_INK);
        soft_box(TX(x), TB(y - up), TX(x + w), TB(y + 80 + up), on ? C_CYAN : C_INK);
        row_text(name[i], 0.8f, TX(x + 28), TB(y + 40), 0, on ? C_INK : C_WHITE);
        row_text(count[i], 0.8f, TX(x + 50 + a), TB(y + 40), 0, on ? C_INK : C_FIELD);
        x += w + 20;
    }
}

/* A row's value in its tag, with the arrows either side when it's the chosen row. */
static void row_value(const char *s, float right, float y, int on)
{
    const float w = row_text_width(s, 0.83f) * 1.5f, r = right - (on ? 76 : 36), cy = TB(y + ROW_H / 2);
    const float nudge = on ? 18 * (float)g_value_dir * (1 - ease_out(progress(g_t_value, 140))) : 0;
    soft_box(TX(r - w - 48 + nudge), TB(y + 14), TX(r + nudge), TB(y + ROW_H - 14), on ? C_CYAN : 0xFF2D2D2Du);
    row_text(s, 0.83f, TX(r - 24 + nudge), cy, 2, on ? C_INK : C_FIELD);
    if (on) {
        chevron(TX(r - w - 80), cy, 16, -1, 4, C_INK);
        chevron(TX(r + 32), cy, 16, 1, 4, C_INK);
    }
}

/* The end of a long value that fits in `room`; a folder is cut at one of its folders. */
static const char *row_value_cut(const Item *it, const char *val, float k, float room)
{
    static char cut[200];
    const char *v = val, *from;
    while (*v && row_text_width(v, k) > room)
        v++;
    if (v == val || it->type != IT_INFO)
        return v;
    from = hudkit_path_cut(val, (size_t)(v - val));
    for (;;) {
        snprintf(cut, sizeof cut, "...%s", from);
        if (row_text_width(cut, k) <= room || !*from)
            return cut;
        from = hudkit_path_cut(val, (size_t)(from - val) + 1);
    }
}

/* A page's rows from y down, `vis` at most; a longer page scrolls. */
static void menu_rows(const Item *items, int n, int sel, float x0, float x1, float y0, int vis, float slide)
{
    const double t = now_ms();
    const float o = g_fade;
    const int first = g_first[g_page] = hudkit_list_first(sel, n, vis, g_first[g_page]);
    if (first > 0)
        chevron_v(TX(x1 + 46), TB(y0 + 20), 20, -1, 5, C_INK);
    if (first + vis < n)
        chevron_v(TX(x1 + 46), TB(y0 + ROW_PITCH * (float)vis - 42), 20, 1, 5, C_INK);
    for (int i = first; i < n && i < first + vis; i++) {
        const Item *it = &items[i];
        const int on = i == sel, off = item_disabled(it);
        const float rp = ease_out(progress(g_t_page + 18.0 * (i - first), 160)), dx = 60 * (float)g_page_dir * (1 - rp) - 180 * slide;
        const float a = x0 + dx, b = x1 + dx, y = y0 + ROW_PITCH * (float)(i - first), cy = TB(y + ROW_H / 2), right = b - 36;
        const DWORD fg = on ? C_INK : off ? 0xFFCD9632u : C_WHITE;
        char val[200] = "";
        float room;
        g_fade = o * rp;
        glow_box(a, y, b, y + ROW_H, on, on ? C_WHITE : off ? 0xFF966614u : C_INK);
        room = (right - a - 42 - 90) / 1.5f - row_text(it->label, 1, TX(a + 42), cy, 0, fg);
        switch (it->type) {
        case IT_CHOICE:
        case IT_TOGGLE:
            snprintf(val, sizeof val, "%s%s", it->choices[*it->value], it->restart ? " *" : "");
            row_value(row_value_cut(it, val, 0.83f, room - TB(150)), b, y, on);
            break;
        case IT_SLIDER: {
            const float s1 = right - 130, s0 = s1 - 420, f = (float)*it->value / 100;
            soft_box(TX(s0), cy - TB(12), TX(s1), cy + TB(12), on ? 0xFFC9CDCEu : 0xFF3A3A3Au);
            if (f > 0)
                soft_box(TX(s0), cy - TB(12), TX(s0 + (s1 - s0) * f), cy + TB(12), on ? C_CYAN : C_FIELD);
            soft_box(TX(s0 + (s1 - s0) * f - 8), cy - TB(26), TX(s0 + (s1 - s0) * f + 8), cy + TB(26), on ? C_INK : C_WHITE);
            snprintf(val, sizeof val, "%d", *it->value);
            row_text(val, 0.83f, TX(right), cy, 2, on ? C_INK : C_FIELD);
            break;
        }
        case IT_TEXT:
            snprintf(val, sizeof val, "%s%s", g_note[0] ? g_note : (on ? "" : "(optional)"), on && fmod(t, 1000.0) < 500.0 ? "_" : "");
            row_text(row_value_cut(it, val, 0.83f, room), 0.83f, TX(right), cy, 2, on ? C_INK : C_FIELD);
            break;
        case IT_INFO:
            snprintf(val, sizeof val, it->pad[0] ? "/   %s" : "%s", it->info ? it->info : it->help);
            {
                const float w = row_text(row_value_cut(it, val, 0.75f, room), 0.75f, TX(right), cy, 2, on ? C_INK : C_FIELD), h = 34;
                float ix = TX(right) - w - 14;
                for (int k = 1; k >= 0; k--) /* the controller's buttons, left of the keys */
                    if (it->pad[k]) {
                        ix -= button_width(it->pad[k] - 1, h);
                        button_icon(it->pad[k] - 1, ix, cy - h / 2, h);
                        ix -= 8;
                    }
            }
            break;
        case IT_BIND:
            if (it->target == g_bind_act) { /* waiting: a cyan tag, blinking slowly */
                const char *ask = it->target < ACT_GAME_COUNT ? "Press a button or key" : it->target < ACT_PAD_COUNT ? "Press a button" : "Press a key";
                soft_box(TX(right - 40) - row_text_width(ask, 0.75f), TB(y + 14), TX(right), TB(y + ROW_H - 14), fmod(t, 900.0) < 600.0 ? C_CYAN : C_FIELD);
                row_text(ask, 0.75f, TX(right - 20), cy, 2, C_INK);
            }
            else
                draw_binding(it->target, TX(right), cy, on ? C_INK : C_FIELD);
            break;
        default: /* opens a page, or does something */
            chevron(TX(right + (on ? 8 : 0)), cy, 17, 1, 4.5f, on ? C_INK : off ? 0xFFCD9632u : C_FIELD);
            break;
        }
    }
    g_fade = o;
}

/* Photo mode's overlay, in the ReJet menu's look (MENU_DESIGN.md): a small heading strip and rows, black with yellow
 * values, the chosen one white with a cyan glow; the buttons are in a footer. Smaller than the menu's, so the picture
 * shows. It slides in as photo mode opens (120 ms) and is never in photos: they're saved before ReJet draws. */
/* The controls along the bottom: button icons with a controller, keys without one. */
static void draw_photo_help(void)
{
    static const struct { int b1, b2; const char *label; } pad[] = {
        {BTN_A, -1, "Photo"}, {BTN_LS, -1, "Move"}, {BTN_RS, -1, "Look"}, {BTN_LT, BTN_RT, "Down, up"},
        {BTN_LS, -1, "Press: fast"}, {BTN_DPAD, -1, "Options"}, {BTN_Y, -1, "Hide menu"}, {BTN_B, -1, "Leave"}};
    static const struct { const char *key, *label; } keys[] = {
        {"Space", "Photo"}, {"WASD", "Move"}, {"Arrows", "Look"}, {"Q  E", "Down, up"},
        {"Shift", "Fast"}, {"I J K L", "Options"}, {"H", "Hide menu"}, {"Esc", "Leave"}};
    const float h = 34, gap = 10, bh = TB(88), line = TB(8), in = ease_out(progress(g_photo_t0, 120));
    const int icons = pad_connected(), n = 8;
    const float y = canvas_bottom() + line - (bh + line) * in, cy = y + bh / 2, bars = canvas_left() + TB(64), x0 = bars + TB(80), x1 = canvas_right() - TB(64);
    float total = 0, x, sep;
    g_fade = 1;
    g_italic = 0;
    for (int i = 0; i < n; i++)
        total += (icons ? button_width(pad[i].b1, h) + (pad[i].b2 >= 0 ? 6 + button_width(pad[i].b2, h) : 0)
                        : text_width(FONT_SMALL, keys[i].key)) +
                 gap + text_width(FONT_SMALL, icons ? pad[i].label : keys[i].label);
    sep = fminf(44, (x1 - x0 - total) / (float)(n - 1));
    box(canvas_left() - 4, y, canvas_right() + 4, y + bh + 4, 0, C_INK);
    box(canvas_left() - 4, y - line, canvas_right() + 4, y, 0, C_FIELD);
    for (int i = 0; i < 3; i++)
        box(bars + TB(17) * (float)i, cy - TB(20), bars + TB(17) * (float)i + TB(8), cy + TB(20), 0, C_WHITE);
    x = x1 - total - sep * (float)(n - 1);
    for (int i = 0; i < n; i++) {
        const float ty = cy - g_font_px[FONT_SMALL] / g_scale / 2;
        if (icons) {
            x += button_icon(pad[i].b1, x, cy - h / 2, h);
            if (pad[i].b2 >= 0)
                x += 6 + button_icon(pad[i].b2, x + 6, cy - h / 2, h);
        }
        else {
            text(FONT_SMALL, x, ty, 0, C_FIELD, keys[i].key);
            x += text_width(FONT_SMALL, keys[i].key);
        }
        x += gap;
        text(FONT_SMALL, x, ty, 0, C_WHITE, icons ? pad[i].label : keys[i].label);
        x += text_width(FONT_SMALL, icons ? pad[i].label : keys[i].label) + sep;
    }
}

/* The options, top left: a strip titled PHOTO MODE, then a row each. Board units, as the menu's rows. */
static void draw_photo_panel(void)
{
    static int last_sel = -1;
    enum { PITCH = 82, HIGH = 66, WIDE = 700 };
    const float in = ease_out(progress(g_photo_t0, 120)), x0 = board_left() + 64 - 300 * (1 - in), top = canvas_top() * 1.5f;
    const int sel = photo_panel_row(), v0 = g_nv, s0 = g_nsv;
    float y = top + 112; /* under the notes at the top */
    if (sel != last_sel)
        last_sel = sel, g_t_sel = now_ms();
    g_fade = in;
    g_italic = 0;
    soft_box(TX(x0 - 200), TB(y), TX(x0 + 480), TB(y + 84), C_INK);
    soft_box(TX(x0 - 200), TB(y + 72), TX(x0 + 480), TB(y + 78), C_FIELD);
    letters("PHOTO MODE", TX(x0 + 8), TB(y + 37), TB(440), TB(48), C_FIELD);
    turn_drawn(v0, s0, TITLE_TILT, TX(x0 + 240), TB(y + 42));
    y += 84 + 46;
    for (int i = 0; i < PHOTO_ROWS; i++, y += PITCH) {
        const char *name;
        const int on = i == sel;
        const float cy = TB(y + HIGH / 2.0f), right = x0 + WIDE - (on ? 62 : 22);
        char value[48];
        float w;
        photo_panel_text(i, &name, value, sizeof value);
        glow_box(x0, y, x0 + WIDE, y + HIGH, on, on ? C_WHITE : C_INK);
        row_text(name, 0.74f, TX(x0 + 28), cy, 0, on ? C_INK : C_WHITE);
        w = row_text_width(value, 0.66f) * 1.5f;
        soft_box(TX(right - w - 36), TB(y + 10), TX(right), TB(y + HIGH - 10), on ? C_CYAN : 0xFF2D2D2Du);
        row_text(value, 0.66f, TX(right - 18), cy, 2, on ? C_INK : C_FIELD);
        if (on) {
            chevron(TX(right - w - 62), cy, 13, -1, 3.5f, C_INK);
            chevron(TX(right + 26), cy, 13, 1, 3.5f, C_INK);
        }
    }
    g_fade = 1;
}

/* The four corners (top left, top right, bottom left, bottom right) of a leaning picture given in board units, in pixels. */
static void leaning(const float *r, float cx, float cy, float *p)
{
    const float a = TITLE_TILT * 3.14159265f / 180, co = cosf(a), si = sinf(a), px = X(TX(cx)), py = Y(TB(cy));
    for (int i = 0; i < 4; i++) {
        const float dx = X(TX(r[i & 1 ? 2 : 0])) - px, dy = Y(TB(r[i & 2 ? 3 : 1])) - py;
        p[2 * i] = px + dx * co + dy * si - 0.5f;
        p[2 * i + 1] = py - dx * si + dy * co - 0.5f;
    }
}

static struct { float r[4], cx, cy; int on; double t_in; } g_picture; /* the picture to draw after the page (draw_menu) */

/* The page's picture, in the frame draw_menu left for it: the paused game, or the design being made. */
static void draw_picture(void)
{
    static const int edge[4][2] = {{0, 1}, {1, 3}, {3, 2}, {2, 0}};
    const float *r = g_picture.r, shape = (r[2] - r[0]) / (r[3] - r[1]), screen = (float)g_bw / (float)g_bh;
    const float half = g_page != PAGE_GRAFFITI && shape < screen ? shape / screen / 2 : 0.5f; /* the middle of the game's picture */
    float p[8];
    IDirect3DTexture9 *tex = g_frozen;
    if (!g_picture.on)
        return;
    if (g_page == PAGE_GRAFFITI) {
        gr_preview_update();
        tex = g_gr_tex;
    }
    leaning(r, g_picture.cx, g_picture.cy, p);
    tex_quad_at(tex, p, C_WHITE, 0.5f - half, 0.5f + half);
    for (int i = 0; i < 4; i++) { /* over its edges, which nothing smooths */
        const float *a = p + 2 * edge[i][0], *b = p + 2 * edge[i][1];
        soft_line((a[0] - g_ox) / g_scale, (a[1] - g_oy) / g_scale, (b[0] - g_ox) / g_scale, (b[1] - g_oy) / g_scale, TB(6), 0, 0, 1, C_INK);
    }
    flush();
}

/* Its frame: the picture is w x h, the middle of the frame at (cx, cy), with `foot` more below for a caption. */
static void picture_frame(float cx, float cy, float w, float h, float foot, float slide)
{
    float *r = g_picture.r;
    if (!g_picture.on)
        g_picture.t_in = now_ms();
    cx += 1100 * (slide > 0 ? slide : 1 - ease_out(progress(g_picture.t_in, 240)));
    g_picture.on = 1;
    g_picture.cx = cx, g_picture.cy = cy;
    r[0] = cx - w / 2, r[1] = cy - (h + foot) / 2, r[2] = r[0] + w, r[3] = r[1] + h;
    soft_box(TX(r[0] - 18), TB(r[1] - 18), TX(r[2] + 18), TB(r[3] + 18 + foot), C_INK);
}

/* Words in the title lettering, at most `most` high, all in w x h (canvas units): on more lines only where that makes
 * them clearly larger, and with the lines as even as they go. */
static void letters_block(const char *s, float x, float cy, float w, float h, float most, DWORD c)
{
    char word[6][32], line[3][96];
    int n = 0, best = 0, lines = 0;
    float size = 0;
    for (int l; n < 6 && *s; s += l + (s[l] == ' ')) {
        l = (int)strcspn(s, " ");
        snprintf(word[n++], sizeof word[0], "%.*s", l, s);
    }
    for (int want = 1; want <= 4; want++) { /* 1 to 3 lines; then the best again, to draw it */
        float narrow = 1e9f, k;
        int found = -1;
        for (int cut = want < 4 ? 0 : best; cut < (want < 4 ? 1 << (n > 0 ? n - 1 : 0) : best + 1); cut++) { /* a set bit: a new line after that word */
            float wide = 0;
            int at = 0;
            line[0][0] = 0;
            for (int i = 0; i < n && at < 3; i++) {
                const size_t used = strlen(line[at]);
                snprintf(line[at] + used, sizeof line[0] - used, "%s%s", used ? " " : "", word[i]);
                if (i + 1 < n && cut >> i & 1 && ++at < 3)
                    line[at][0] = 0;
            }
            if (want < 4 && at + 1 != want)
                continue;
            for (int i = 0; i <= at; i++)
                wide = fmaxf(wide, letters_wide(line[i]));
            if (wide < narrow)
                narrow = wide, found = cut;
        }
        if (want == 4 || found < 0)
            continue;
        k = fminf(most, fminf(w / narrow, h / (1 + 1.35f * (float)(want - 1))));
        if (k > size * 1.2f)
            size = k, best = found, lines = want;
    }
    for (int i = 0; i < lines; i++)
        letters(line[i], x, cy + ((float)i - (float)(lines - 1) / 2) * size * 1.35f, w, size, c);
}

/* An achievement's tile, `half` either side of its middle. */
static void ach_tile(int k, float cx, float cy, float half, int on)
{
    const int done = g_ach_done[k];
    const float x0 = cx - half, y0 = cy - half, x1 = cx + half, y1 = cy + half, z = TB(half * 1.5f);
    if (on)
        glow_box(x0, y0, x1, y1, 1, C_WHITE);
    else {
        soft_box(TX(x0 - 8), TB(y0 - 8), TX(x1 + 14), TB(y1 + 14), C_INK);
        soft_box(TX(x0), TB(y0), TX(x1), TB(y1), done ? C_CYAN : 0xFF343A3Cu);
    }
    ach_icon_draw(g_ach_idx[k], TX(cx), TB(cy) - z / 2, z, done ? C_INK : on ? 0xFF5A6264u : 0xFF788082u);
    if (done) { /* earned: a yellow corner */
        const float p[6] = {x1 - 54, y0, x1, y0, x1, y0 + 54};
        board_shape(p, 3, C_FIELD);
    }
    else if (g_ach_goal[k] > 1 && g_ach_cur[k] > 0) { /* on the way */
        soft_box(TX(x0), TB(y1 - 12), TX(x1), TB(y1), 0xFF1C1F20u);
        soft_box(TX(x0), TB(y1 - 12), TX(x0 + 2 * half * (float)g_ach_cur[k] / (float)g_ach_goal[k]), TB(y1), C_FIELD);
    }
}

static void menu_achievements(int sel, float L, float R, float slide)
{
    const float o = g_fade, dx = -180 * slide, left = L + 238 + dx, step = 262, rows_step = 244;
    const int vis = 3, n = g_ach_n[g_ach_tab], base = g_ach_start[g_ach_tab], rows = (n + ACH_COLS - 1) / ACH_COLS;
    const int first = g_first[PAGE_ACH] = hudkit_list_first(sel / ACH_COLS, rows, vis, g_first[PAGE_ACH]);
    const char *name[ACH_GROUPS], *count[ACH_GROUPS];
    char counts[ACH_GROUPS][16], s[64];
    for (int g = 0; g < ACH_GROUPS; g++) {
        snprintf(counts[g], sizeof counts[0], "%d/%d", g_ach_got[g], g_ach_n[g]);
        name[g] = achkit_group_name(g);
        count[g] = counts[g];
    }
    menu_tabs(L + 128 + dx, 330, name, count, ACH_GROUPS, g_ach_tab);
    { /* how many of them all, top right */
        const float r = R - 120 + 300 * slide, h = TB(72), cy = TB(112), gap = h * 0.35f;
        float x;
        snprintf(s, sizeof s, "%d", g_ach_total);
        x = TX(r) - letters_wide(s) * h;
        letters(s, x, cy, TB(900), h, C_INK);
        soft_line(x - gap - h * 0.42f, cy + h * 0.5f, x - gap, cy - h * 0.5f, h * 0.16f, 0, 0, 1, C_INK);
        snprintf(s, sizeof s, "%d", g_ach_earned);
        letters(s, x - 2 * gap - h * 0.42f - letters_wide(s) * h, cy, TB(900), h, C_INK);
        row_text("EARNED", 0.72f, TX(r), TB(192), 2, C_INK);
        soft_box(TX(r - 480), TB(222), TX(r), TB(248), C_INK);
        if (g_ach_total > 0 && g_ach_earned > 0)
            soft_box(TX(r - 475), TB(227), TX(r - 475 + 470 * (float)g_ach_earned / (float)g_ach_total), TB(243), C_CYAN);
    }
    if (first > 0)
        chevron_v(TX(left + 4 * step + 190), TB(510), 20, -1, 5, C_INK);
    if (first + vis < rows)
        chevron_v(TX(left + 4 * step + 190), TB(600 + 2 * rows_step + 96), 20, 1, 5, C_INK);
    for (int pass = 0; pass < 2; pass++) /* the chosen one last, over the others */
        for (int i = first * ACH_COLS; i < n && i < (first + vis) * ACH_COLS; i++) {
            const int at = i - first * ACH_COLS;
            const float rp = ease_out(progress(g_t_page + 14.0 * at, 160));
            if ((i == sel) != pass)
                continue;
            g_fade = o * rp;
            ach_tile(base + i, left + step * (float)(at % ACH_COLS) + 60 * (float)g_page_dir * (1 - rp), 600 + rows_step * (float)(at / ACH_COLS),
                     pass ? 100 + 26 * ease_back(progress(g_t_sel, 180)) : 100, pass);
        }
    g_fade = o;
    if (n) { /* the chosen one, on its card */
        const int k = base + (sel < n ? sel : 0), done = g_ach_done[k], goal = g_ach_goal[k], cur = done ? goal : g_ach_cur[k];
        const float x0 = R - 980 + 1100 * slide, x1 = x0 + 860, y0 = 520, y1 = 1180;
        const int v0 = g_nv, s0 = g_nsv;
        char title[96];
        soft_box(TX(x0), TB(y0), TX(x1), TB(y1), C_INK);
        soft_box(TX(x0), TB(y0 + 20), TX(x1), TB(y0 + 30), C_FIELD);
        soft_box(TX(x0), TB(y1 - 30), TX(x1), TB(y1 - 20), C_FIELD);
        g_fade = o * (0.35f + 0.65f * ease_out(progress(g_t_sel, 140)));
        soft_box(TX(x0 + 42), TB(590), TX(x0 + 242), TB(790), done ? C_CYAN : 0xFF343A3Cu);
        ach_icon_draw(g_ach_idx[k], TX(x0 + 142), TB(690 - 76), TB(152), done ? C_INK : 0xFF9AA2A4u);
        upper(title, sizeof title, g_ach_name[k]);
        letters_block(title, TX(x0 + 282), TB(690), TB(540), TB(210), TB(74), C_FIELD);
        g_tscale = 1.35f;
        text_wrapped(FONT_SMALL, TX(x0 + 42), TB(866) - g_font_px[FONT_SMALL] * 1.35f / g_scale / 2, TB(776), TB(64), 3, C_WHITE, g_ach_desc[k]);
        g_tscale = 1;
        if (done) {
            soft_box(TX(x0 + 42), TB(1026), TX(x0 + 90) + row_text_width("EARNED", 0.83f), TB(1100), C_CYAN);
            row_text("EARNED", 0.83f, TX(x0 + 66), TB(1063), 0, C_INK);
        }
        else if (goal > 1) {
            soft_box(TX(x0 + 42), TB(1050), TX(x0 + 520), TB(1076), 0xFF3A3A3Au);
            if (cur > 0)
                soft_box(TX(x0 + 42), TB(1050), TX(x0 + 42 + 478 * (float)cur / (float)goal), TB(1076), C_FIELD);
        }
        else
            row_text("Not earned yet", 0.83f, TX(x0 + 42), TB(1063), 0, 0xFF9AA2A4u);
        if (goal > 1) {
            snprintf(s, sizeof s, "%d / %d", cur, goal);
            row_text(s, 1, TX(x1 - 44), TB(1063), 2, C_FIELD);
        }
        g_fade = o;
        turn_drawn(v0, s0, TITLE_TILT, TX(x0 + 430), TB(850));
    }
}

static void menu_graffiti(const Item *items, int n, int sel, float L, float R, float slide)
{
    const char *name[GRAFF_SIZES], *count[GRAFF_SIZES];
    char counts[GRAFF_SIZES][16], s[32];
    unsigned dw, dh;
    float w, h, k;
    int v0, s0;
    for (int g = 0; g < GRAFF_SIZES; g++) {
        int c = 0;
        for (int i = 0; i < g_gr_nall; i++)
            c += g_gr_all[i].size == g;
        snprintf(counts[g], sizeof counts[0], "%d", c);
        name[g] = graffkit_size_name(g);
        count[g] = counts[g];
    }
    menu_tabs(L + 128 - 180 * slide, 330, name, count, GRAFF_SIZES, g_gr_tab);
    menu_rows(items, n, sel, L + 128, R - 1230, 474, 7, slide);
    graffkit_design_size(g_gr_tab, &dw, &dh);
    k = fminf(974 / (float)dw, 600 / (float)dh);
    w = (float)dw * k, h = (float)dh * k;
    v0 = g_nv, s0 = g_nsv;
    picture_frame(R - 610, 800, w, h, 112, slide);
    snprintf(s, sizeof s, "SIZE %s", graffkit_size_name(g_gr_tab));
    letters(s, TX(g_picture.r[0] + 14), TB(g_picture.r[3] + 68), TB(w - 260), TB(60), C_FIELD);
    snprintf(s, sizeof s, "%u x %u", dw, dh);
    row_text(s, 0.8f, TX(g_picture.r[2] - 14), TB(g_picture.r[3] + 68), 2, C_WHITE);
    turn_drawn(v0, s0, TITLE_TILT, TX(g_picture.cx), TB(g_picture.cy));
}

/* Short names for the main page (the footer says the rest). */
static const char *tile_label(const Item *it)
{
    return it->target == PAGE_REPORT ? "Report" : it->target == PAGE_QUIT ? "Quit" : it->label;
}

static int page_icon(int target)
{
    switch (target) {
    case -1: return SPR_MENU_RESUME;
    case PAGE_DISPLAY: return SPR_MENU_DISPLAY;
    case PAGE_GRAPHICS: return SPR_MENU_GRAPHICS;
    case PAGE_AUDIO: return SPR_MENU_AUDIO;
    case PAGE_GAME: return SPR_MENU_GAME;
    case PAGE_CONTROLS:
    case PAGE_BINDS: return SPR_MENU_CONTROLS;
    case PAGE_ACH: return SPR_MENU_ACH;
    case PAGE_GRAFFITI: return SPR_PICT_SPRAY;
    case PAGE_QUIT: return SPR_MENU_QUIT;
    default: return SPR_MENU_REPORT; /* and Debug's pages */
    }
}

static void menu_main(const Item *items, int n, int sel, float L, float R, float slide)
{
    const float o = g_fade, wide = R - L, all = 2334, small_z = 170, big_z = 270, cy = 615;
    const float gap = fminf(88, (all - big_z - small_z * (float)(n - 1)) / (float)(n - 1));
    float x = 1280 - (big_z + (small_z + gap) * (float)(n - 1)) / 2, chosen = 1280, lh = TB(128), h, w, px;
    char name[48], build[96];
    int v0, s0;
    if (g_logo_px)
        logo(TX(L + 150) - TB(300) * slide, TB(236), lh, C_WHITE);
    else
        text(FONT_TITLE, TX(L + 150) - TB(300) * slide, TB(236), 0, C_INK, "ReJet");
    snprintf(build, sizeof build, "ReJet %s  -  %s disc", REJET_BUILD, disc_current()->name); /* in screenshots, for bug reports */
    text(FONT_SMALL, TX(R - 64), canvas_top() + TB(50), 2, 0xFF6E4A06u, build);

    v0 = g_nv, s0 = g_nsv;
    garage_strip(470, 760);
    for (int i = 0; i < n; i++) { /* the tiles make room as the choice glides along */
        const float near_ = 1 - clamp01(fabsf((float)i - g_sel_pos)), z = small_z + (big_z - small_z) * near_;
        const float rp = ease_back(progress(g_t_head + 22.0 * i, 200)), pop = z * (0.6f + 0.4f * rp);
        if (i == sel)
            chosen = x + z / 2;
        menu_tile(TX(x + (z - pop) / 2), TB(cy - pop / 2), TB(pop), page_icon(items[i].target), i == sel, 1, 0);
        x += z + gap;
    }
    upper(name, sizeof name, tile_label(&items[sel]));
    h = letters_height(name, TB(wide - 260), TB(130)), w = letters_wide(name) * h * 1.5f;
    px = chosen - 175;
    px = fmaxf(L + 80, fminf(px, R - 170 - w));
    g_fade = o * ease_out(progress(g_t_sel, 140));
    soft_box(TX(px), TB(830), TX(px + w + 90), TB(1010), C_INK);
    letters(name, TX(px + 45), TB(920), TB(wide - 260), h, C_FIELD);
    g_fade = o;
    garage_lean(v0, s0, 700, (wide + 400) * slide);
}

/* The footer: the chosen row's help, scrolling when it's long, and what the buttons do here. */
static void menu_footer(const char *help, const Item *it, float o)
{
    const float h = TB(96), line = TB(8), y = canvas_bottom() + line - (h + line) * o, cy = y + h / 2, x = canvas_left() + TB(140), k = 1.12f;
    const int pad = pad_connected(), change = it->type == IT_CHOICE || it->type == IT_TOGGLE || it->type == IT_SLIDER;
    float right = canvas_right() - TB(64), room;
    box(canvas_left() - 4, y, canvas_right() + 4, y + h + 4, 0, C_INK);
    box(canvas_left() - 4, y - line, canvas_right() + 4, y, 0, C_FIELD);
    for (int i = 0; i < 3; i++)
        box(canvas_left() + TB(64 + 17 * (float)i), cy - TB(20), canvas_left() + TB(72 + 17 * (float)i), cy + TB(20), 0, C_WHITE);
    if (g_text_focus) {
        right = title_hint(-1, "Esc", "Back", right, cy);
        right = title_hint(-1, "Enter", "Next", right, cy);
    }
    else {
        if (g_page != PAGE_MAIN)
            right = title_hint(pad ? BTN_START : -1, "F1", "Resume", right, cy);
        right = title_hint(pad ? BTN_B : -1, "Esc", "Back", right, cy);
        if (g_page == PAGE_MAIN || (g_page != PAGE_ACH && !item_disabled(it) && (it->type == IT_ACTION || it->type == IT_BIND)))
            right = title_hint(pad ? BTN_A : -1, "Enter", "Select", right, cy);
        if (g_page == PAGE_MAIN || (change && !item_disabled(it)))
            right = title_hint(pad ? BTN_DPAD : -1, "< >", g_page == PAGE_MAIN ? "Choose" : "Change", right, cy);
        if (g_page == PAGE_ACH || g_page == PAGE_GRAFFITI) {
            right = title_hint(pad ? BTN_RB : -1, "Page Up / Down", g_page == PAGE_ACH ? "Groups" : "Size", right, cy);
            if (pad) {
                right += 30 - 8 - button_width(BTN_LB, 32);
                button_icon(BTN_LB, right, cy - 16, 32);
                right -= 30;
            }
        }
    }
    if (!help)
        return;
    room = right - x;
    g_fade = o * ease_out(progress(g_t_sel, 140));
    g_tscale = k;
    {
        const float w = text_width(FONT_SMALL, help), shift = hudkit_marquee(w, room, 70, now_ms() - g_t_sel);
        if (w > room) {
            g_clip_x0 = X(x);
            g_clip_x1 = X(x + room);
        }
        text(FONT_SMALL, x - shift, cy - g_font_px[FONT_SMALL] * k / g_scale / 2, 0, C_WHITE, help);
        g_clip_x0 = g_clip_x1 = 0;
    }
    g_tscale = 1;
    g_fade = o;
}

/* What the footer says for a row. */
static const char *row_help(const Item *it)
{
    static char with_note[300];
    if (it->type == IT_BIND && it->target < ACT_GAME_COUNT && pad_connected() && !g_settings.binds.pad[it->target])
        return "Nothing on your controller does this now. Select it, then press the button you want.";
    if (it->type == IT_BIND && it->target != ACT_MAP && it->target != ACT_SCREENSHOT && it->target != ACT_PHOTO && !pad_connected() &&
        !g_settings.binds.key[it->target])
        return "No key does this now. Select it, then press the key you want.";
    if (g_page == PAGE_ACH) /* its card says it */
        return "What each one needs, and how far along you are.";
    if (!it->help || (it->type == IT_INFO && !it->info))
        return NULL;
    if (it->restart) { /* what the row's star means */
        hudkit_help_line(with_note, sizeof with_note, it->help, 1);
        return with_note;
    }
    return it->help;
}

static void draw_menu(void)
{
    int n;
    const Item *items = page_items(g_page, &n);
    const int sel = g_sel[g_page] < n ? g_sel[g_page] : 0;
    const double t = now_ms();
    const float o = openness(), slide = 1 - o, saved = g_fade, L = board_left(), R = board_right(), in = ease_out(progress(g_t_head, 240));
    const int picture = g_page != PAGE_MAIN && g_page != PAGE_ACH;
    int v0, s0;
    g_sel_pos += ((float)sel - g_sel_pos) * (1 - (float)exp(-(1000.0 / 60.0) / 40.0)); /* the main page's choice glides */
    if (fabsf((float)sel - g_sel_pos) < 0.002f)
        g_sel_pos = (float)sel;
    if (!picture)
        g_picture.on = 0;
    g_fade = o;
    if (g_page == PAGE_MAIN)
        garage_back(t, 1);
    else
        screen_back(C_FIELD, C_ORANGE, TB(1040), C_ORANGE, t);
    g_fade = o;
    if (g_page == PAGE_MAIN)
        menu_main(items, n, sel, L, R, slide);
    else {
        page_heading(page_title(g_page), page_icon(g_page), fminf(in, o));
        if (g_page == PAGE_ACH)
            menu_achievements(sel, L, R, slide);
        else if (g_page == PAGE_GRAFFITI)
            menu_graffiti(items, n, sel, L, R, slide);
        else {
            menu_rows(items, n, sel, L + 128, R - 784, 354, 8, slide);
            v0 = g_nv, s0 = g_nsv;
            picture_frame(R - 396, 687, 560, 593, 0, slide);
            turn_drawn(v0, s0, TITLE_TILT, TX(g_picture.cx), TB(g_picture.cy));
        }
    }
    menu_footer(row_help(&items[sel]), &items[sel], o);
    g_fade = saved;
}
