/* Based on ReJet (https://github.com/Rossybergg/ReJet). HUD and menu designs by the ReJet project.
 * This code is GPL-3.0 with additional terms (LICENSE-ADDITIONAL-TERMS.md): keep this notice. ReJet's artwork,
 * and its designs recreated other than through this code, are not open source (ASSETS-LICENSE.md). */

#include "ui/btnkit.h"

#include <math.h>
#include <string.h>

/* The buttons on the sheet: where, and which (0-3 a face button in PadLook's order, 4 and 5 the triggers) */
static const struct {
    short x0, y0, x1, y1, button;
} TILES[] = {
    {4, 461, 34, 491, 0},  {34, 461, 64, 491, 1},                                              /* big A, B */
    {3, 312, 21, 330, 0},  {21, 312, 38, 330, 1}, {38, 312, 56, 330, 2}, {56, 312, 73, 330, 3}, /* small A, B, X, Y */
    {203, 240, 233, 270, 4}, {242, 240, 272, 270, 5},                                          /* L, R */
};
#define TILE_MAX (32 * BTNKIT_SCALE)

int btnkit_original(const PadLook *look)
{
    return look->kind == PADKIND_XBOX && look->face[0] == FACE_A && look->face[1] == FACE_B && look->face[2] == FACE_X &&
           look->face[3] == FACE_Y;
}

unsigned btnkit_id(const PadLook *look)
{
    unsigned id = (unsigned)look->kind + 1;
    if (btnkit_original(look))
        return 0;
    for (int i = 0; i < 4; i++)
        id = id * 8 + (look->face[i] & 7u);
    return id;
}

static float box(float px, float py, float hx, float hy, float r)
{
    float dx = fabsf(px) - hx + r, dy = fabsf(py) - hy + r;
    float ox = dx > 0 ? dx : 0, oy = dy > 0 ? dy : 0, in = dx > dy ? dx : dy;
    return sqrtf(ox * ox + oy * oy) + (in < 0 ? in : 0) - r;
}

float btnkit_symbol(int face, float px, float py, float h)
{
    float r = h * 0.21f, line = h * 0.045f, d;
    if (face == FACE_CROSS) { /* two thin bars, turned 45 degrees */
        float a = (px + py) * 0.70711f, b = (px - py) * 0.70711f, arm = h * 0.27f;
        return fminf(box(a, b, arm, line, line * 0.5f), box(a, b, line, arm, line * 0.5f));
    }
    if (face == FACE_CIRCLE) /* outlines: the distance to the edge, less half the line */
        d = sqrtf(px * px + py * py) - r * 1.08f;
    else if (face == FACE_SQUARE)
        d = box(px, py, r * 0.95f, r * 0.95f, 0);
    else { /* a triangle, its middle a little above the button's so it looks centred */
        float ty = py + r * 0.05f;
        d = fmaxf(fabsf(px) * 0.86603f - ty * 0.5f - r * 0.62f, ty - r * 0.62f);
    }
    return fabsf(d) - line;
}

static uint32_t mix(uint32_t a, uint32_t b, unsigned t) /* opaque: a to b by t of 255 */
{
    uint32_t c = 0xFF000000u;
    for (int s = 0; s < 24; s += 8)
        c |= ((((a >> s) & 255) * (255 - t) + ((b >> s) & 255) * t + 127) / 255) << s;
    return c;
}

/* Twice the size, each new pixel a quarter of the way between its neighbours (as a texture filter would). */
static void enlarge(const uint32_t *src, uint32_t *dst, int pitch)
{
    for (int y = 0; y < BTNKIT_OUT; y++) {
        int sy = y / BTNKIT_SCALE, ny = sy + (y & 1 ? 1 : -1);
        const uint32_t *a = src + sy * BTNKIT_SIZE, *b;
        ny = ny < 0 ? 0 : ny >= BTNKIT_SIZE ? BTNKIT_SIZE - 1 : ny;
        b = src + ny * BTNKIT_SIZE;
        for (int x = 0; x < BTNKIT_OUT; x++) {
            int sx = x / BTNKIT_SCALE, nx = sx + (x & 1 ? 1 : -1);
            uint32_t p, q, r, s, rb, ag;
            nx = nx < 0 ? 0 : nx >= BTNKIT_SIZE ? BTNKIT_SIZE - 1 : nx;
            p = a[sx], q = a[nx], r = b[sx], s = b[nx];
            rb = (p & 0xFF00FFu) * 9 + ((q & 0xFF00FFu) + (r & 0xFF00FFu)) * 3 + (s & 0xFF00FFu) + 0x80008u;
            ag = ((p >> 8) & 0xFF00FFu) * 9 + (((q >> 8) & 0xFF00FFu) + ((r >> 8) & 0xFF00FFu)) * 3 +
                 ((s >> 8) & 0xFF00FFu) + 0x80008u;
            dst[y * pitch + x] = ((rb >> 4) & 0xFF00FFu) | (((ag >> 4) & 0xFF00FFu) << 8);
        }
    }
}

void btnkit_build(const uint32_t *src, uint32_t *dst, int dst_pitch_px, const PadLook *look, BtnText text)
{
    /* the ReJet menu's button colours (ui/menu.c) */
    static const uint32_t letter_bg[4] = {0xFF5DBB3Fu, 0xFFE0453Cu, 0xFF3D8FE0u, 0xFFF2C12Eu};
    static const uint32_t symbol[4] = {0xFF8FB4F0u, 0xFFF0716Cu, 0xFFE79CCBu, 0xFF52CDAEu};
    static const char *const letter[4] = {"A", "B", "X", "Y"};
    int plain = look->kind == PADKIND_NINTENDO || look->kind == PADKIND_DECK;

    enlarge(src, dst, dst_pitch_px);
    if (btnkit_original(look))
        return;
    for (unsigned i = 0; i < sizeof TILES / sizeof *TILES; i++) {
        int w = (TILES[i].x1 - TILES[i].x0) * BTNKIT_SCALE, h = (TILES[i].y1 - TILES[i].y0) * BTNKIT_SCALE;
        int b = TILES[i].button, f = b < 4 ? look->face[b] & 7 : 0;
        uint32_t *out = dst + TILES[i].y0 * BTNKIT_SCALE * dst_pitch_px + TILES[i].x0 * BTNKIT_SCALE, bg, ink;
        unsigned char cover[TILE_MAX * TILE_MAX];
        memset(cover, 0, sizeof cover);
        if (b >= 4) { /* the original's own colours */
            bg = 0xFF3A3D3Au;
            ink = 0xFF000000u;
            text(padmap_shoulder(look->kind, b - 2), cover, w, h);
        }
        else if (f >= FACE_CROSS) {
            bg = 0xFF242B2Cu;
            ink = symbol[f - FACE_CROSS];
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++) {
                    float d = 0.5f - btnkit_symbol(f, (float)x + 0.5f - (float)w * 0.5f, (float)y + 0.5f - (float)h * 0.5f,
                                                   (float)h * 1.1f);
                    cover[y * w + x] = (unsigned char)(d <= 0 ? 0 : d >= 1 ? 255 : d * 255.0f);
                }
        }
        else {
            bg = plain ? 0xFF3A4446u : letter_bg[f];
            ink = f == FACE_Y && !plain ? 0xFF1A1A1Au : 0xFFFFFFFFu;
            text(letter[f], cover, w, h);
        }
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
                out[y * dst_pitch_px + x] = mix(bg, ink, cover[y * w + x]);
    }
}
