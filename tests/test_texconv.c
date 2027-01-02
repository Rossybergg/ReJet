/* Texture conversion (loader/core/d3d/texconv.c). */
#include <stdlib.h>
#include <string.h>

#include "d3d/texconv.h"
#include "test.h"
#include "xbox/xbox_d3d.h"

/* Uploads unswizzle with one table per axis (offset = x part | y part); that is only right
 * if the swizzle really is separable like that, and a bijection, for every shape the game uses,
 * square or not. A mistake here scrambles every swizzled texture. */
static void swizzle_tables(void)
{
    static const unsigned sizes[][2] = {{1, 1}, {4, 4}, {64, 64}, {256, 64}, {8, 512}, {512, 512}, {1024, 16}};
    for (size_t s = 0; s < sizeof sizes / sizeof sizes[0]; s++) {
        unsigned w = sizes[s][0], h = sizes[s][1], bad = 0;
        unsigned char *hit = (unsigned char *)calloc((size_t)w * h, 1);
        for (unsigned y = 0; y < h; y++)
            for (unsigned x = 0; x < w; x++) {
                unsigned o = swizzle(x, y, w, h);
                if (o != (swizzle(x, 0, w, h) | swizzle(0, y, w, h)) || o >= w * h || hit[o]++)
                    bad++;
            }
        CHECK_EQ(bad, 0);
        free(hit);
    }
    /* the Xbox order: x bit first, then y, while both have bits left */
    CHECK_EQ(swizzle(1, 0, 4, 4), 1);
    CHECK_EQ(swizzle(0, 1, 4, 4), 2);
    CHECK_EQ(swizzle(2, 0, 4, 4), 4);
    CHECK_EQ(swizzle(3, 3, 4, 4), 15);
    CHECK_EQ(swizzle(5, 0, 8, 2), 1 | 8); /* y runs out after one bit: x continues alone */
}

/* dxt_decode and bleed_colour as first written (to 0.12.0): the fast ones must give the same texels. */
static DWORD rgb565(unsigned c)
{
    unsigned r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
    return (DWORD)((r * 255 + 15) / 31) << 16 | (DWORD)((g * 255 + 31) / 63) << 8 | (DWORD)((b * 255 + 15) / 31);
}

static DWORD mix(DWORD a, DWORD b, unsigned wa, unsigned wb, unsigned div)
{
    DWORD out = 0;
    for (int k = 0; k < 24; k += 8)
        out |= (((((a >> k) & 0xFF) * wa + ((b >> k) & 0xFF) * wb) / div) & 0xFF) << k;
    return out;
}

/* The colour part of a block (8 bytes) into 16 texels; DXT1 three-colour blocks give alpha 0 for
 * index 3 (alpha_from_colour), DXT3/5 always use four colours. */
static void dxt_colour_block(const unsigned char *b, DWORD out[16], int dxt1)
{
    unsigned c0 = b[0] | b[1] << 8, c1 = b[2] | b[3] << 8;
    DWORD p[4];
    unsigned idx = b[4] | b[5] << 8 | b[6] << 16 | (unsigned)b[7] << 24;
    p[0] = rgb565(c0) | 0xFF000000u;
    p[1] = rgb565(c1) | 0xFF000000u;
    if (!dxt1 || c0 > c1) {
        p[2] = mix(p[0], p[1], 2, 1, 3) | 0xFF000000u;
        p[3] = mix(p[0], p[1], 1, 2, 3) | 0xFF000000u;
    }
    else {
        p[2] = mix(p[0], p[1], 1, 1, 2) | 0xFF000000u;
        p[3] = 0; /* transparent black */
    }
    for (int i = 0; i < 16; i++)
        out[i] = p[(idx >> (2 * i)) & 3];
}

static void plain_decode(const FormatInfo *fi, const unsigned char *src, unsigned w, unsigned h, DWORD *dst)
{
    unsigned block = fi->bpp * 2, bw = (w + 3) / 4, bh = (h + 3) / 4;
    for (unsigned by = 0; by < bh; by++)
        for (unsigned bx = 0; bx < bw; bx++) {
            const unsigned char *b = src + (by * bw + bx) * block;
            DWORD t[16];
            if (block == 8)
                dxt_colour_block(b, t, 1);
            else {
                dxt_colour_block(b + 8, t, 0);
                if (fi->host_dxt == D3DFMT_DXT3) {
                    for (int i = 0; i < 16; i++) {
                        unsigned a = (b[i / 2] >> (4 * (i & 1))) & 15;
                        t[i] = (t[i] & 0x00FFFFFFu) | (DWORD)(a * 17) << 24;
                    }
                }
                else { /* DXT5: two endpoints, 3-bit indices */
                    unsigned a0 = b[0], a1 = b[1], av[8];
                    unsigned long long bits = 0;
                    for (int i = 0; i < 6; i++)
                        bits |= (unsigned long long)b[2 + i] << (8 * i);
                    av[0] = a0;
                    av[1] = a1;
                    for (int i = 2; i < 8; i++)
                        av[i] = a0 > a1 ? ((8 - i) * a0 + (i - 1) * a1) / 7
                                        : i < 6 ? ((6 - i) * a0 + (i - 1) * a1) / 5 : (i == 6 ? 0 : 255);
                    for (int i = 0; i < 16; i++)
                        t[i] = (t[i] & 0x00FFFFFFu) | (DWORD)av[(bits >> (3 * i)) & 7] << 24;
                }
            }
            for (unsigned y = 0; y < 4; y++)
                for (unsigned x = 0; x < 4; x++)
                    if (by * 4 + y < h && bx * 4 + x < w)
                        dst[(by * 4 + y) * w + bx * 4 + x] = t[y * 4 + x];
        }
}

/* Fill fully transparent texels with the average colour of their non-transparent neighbours,
 * a few texels deep (enough for bilinear filtering at any scale and the smaller mip levels). */
static void plain_bleed(DWORD *px, unsigned w, unsigned h)
{
    unsigned char *known = (unsigned char *)malloc((size_t)w * h);
    if (!known)
        return;
    for (unsigned i = 0; i < w * h; i++)
        known[i] = (px[i] >> 24) != 0;
    for (int pass = 0; pass < 4; pass++) {
        int changed = 0;
        for (unsigned y = 0; y < h; y++) {
            const unsigned rows[3] = {(y + h - 1) % h * w, y * w, (y + 1) % h * w}; /* textures wrap */
            for (unsigned x = 0; x < w; x++) {
                const unsigned cols[3] = {x ? x - 1 : w - 1, x, x + 1 < w ? x + 1 : 0};
                unsigned r = 0, g = 0, b = 0, n = 0;
                if (known[y * w + x])
                    continue;
                for (int dy = 0; dy < 3; dy++)
                    for (int dx = 0; dx < 3; dx++) {
                        const unsigned i = rows[dy] + cols[dx];
                        DWORD p;
                        if (known[i] != 1)
                            continue;
                        p = px[i];
                        r += (p >> 16) & 0xFF;
                        g += (p >> 8) & 0xFF;
                        b += p & 0xFF;
                        n++;
                    }
                if (n) {
                    px[y * w + x] = (px[y * w + x] & 0xFF000000u) | (r / n) << 16 | (g / n) << 8 | (b / n);
                    known[y * w + x] = 2; /* filled this pass */
                    changed = 1;
                }
            }
        }
        if (!changed)
            break;
        for (unsigned i = 0; i < w * h; i++)
            if (known[i] == 2)
                known[i] = 1;
    }
    free(known);
}

static unsigned g_seed;
static unsigned rnd(void)
{
    g_seed = g_seed * 1664525u + 1013904223u;
    return g_seed >> 16;
}

/* Blocks like the game's see-through art: clear and solid areas with edges between, and now and then anything. */
static void random_blocks(unsigned char *d, unsigned blocks, unsigned block)
{
    for (unsigned i = 0; i < blocks; i++, d += block) {
        const unsigned kind = (i / 3 + rnd() % 2) % 4;
        for (unsigned k = 0; k < block; k++)
            d[k] = (unsigned char)rnd();
        if (kind < 3 && block == 16) { /* alpha clear, solid, or as it came */
            if (kind < 2)
                memset(d, kind ? 0xFF : 0, 8);
        }
        else if (kind < 2) { /* DXT1: three colours and all clear; or four colours */
            d[0] = d[1] = kind ? 0xFF : 0;
            d[2] = d[3] = kind ? 0x10 : 0x20;
            if (!kind)
                memset(d + 4, 0xFF, 4);
        }
    }
}

static void fast_as_plain(void)
{
    static const uint32_t formats[] = {XD3DFMT_DXT1, XD3DFMT_DXT2, XD3DFMT_DXT4};
    static const unsigned sizes[][2] = {{1, 1}, {2, 1}, {1, 4}, {2, 2}, {4, 4}, {8, 2}, {4, 16}, {8, 8},
                                        {16, 4}, {5, 7}, {13, 9}, {64, 32}, {128, 128}, {32, 256}};
    static unsigned char enc[256 * 256];
    static DWORD a[256 * 256 + 1], b[256 * 256 + 1];
    g_seed = 1;
    for (int f = 0; f < 3; f++)
        for (int s = 0; s < (int)(sizeof sizes / sizeof sizes[0]); s++)
            for (int round = 0; round < 12; round++) {
                const unsigned w = sizes[s][0], h = sizes[s][1];
                FormatInfo fi;
                CHECK(format_info(formats[f], &fi));
                random_blocks(enc, (w + 3) / 4 * ((h + 3) / 4), fi.bpp * 2);
                a[w * h] = b[w * h] = 0x12345678;
                plain_decode(&fi, enc, w, h, a);
                dxt_decode(&fi, enc, w, h, b);
                CHECK(!memcmp(a, b, ((size_t)w * h + 1) * 4));
                if (round % 3 == 0) /* mostly clear: single texels and wide gaps, down to none */
                    for (unsigned i = 0; i < w * h; i++)
                        if (rnd() % (round ? 40u * round : 100000u))
                            a[i] = b[i] = rnd() & 0xFFFFFF;
                plain_bleed(a, w, h);
                bleed_colour(b, w, h);
                CHECK(!memcmp(a, b, ((size_t)w * h + 1) * 4));
            }
}

/* Dark seams around 2D art at high resolution: transparent texels must take the colour of
 * their opaque neighbours (alpha stays 0), and opaque ones must not change. */
static void colour_bleed(void)
{
    DWORD px[4 * 4];
    for (int i = 0; i < 16; i++)
        px[i] = 0x00000000; /* transparent black */
    px[5] = 0xFFFF0000;     /* one opaque red texel */
    bleed_colour(px, 4, 4);
    CHECK_EQ(px[5], 0xFFFF0000);
    for (int i = 0; i < 16; i++)
        if (i != 5) {
            CHECK_EQ(px[i] >> 24, 0);           /* still transparent */
            CHECK_EQ(px[i] & 0xFFFFFF, 0xFF0000); /* but red, not black */
        }
}

/* DXT1 three-colour blocks (colour0 <= colour1) use index 3 for transparent black: those
 * textures are decoded and bled; four-colour blocks have no transparency. */
static void dxt1_transparency(void)
{
    FormatInfo fi;
    unsigned char block[8];
    DWORD out[16];
    CHECK(format_info(XD3DFMT_DXT1, &fi));
    /* three-colour: c0 = c1 = white, all indices 3 (transparent) */
    block[0] = block[2] = 0xFF;
    block[1] = block[3] = 0xFF;
    block[4] = block[5] = block[6] = block[7] = 0xFF;
    CHECK(dxt_has_transparency(&fi, block, 4, 4));
    dxt_decode(&fi, block, 4, 4, out);
    CHECK_EQ(out[0] >> 24, 0);
    /* four-colour: c0 (white) > c1 (black), all indices 0 (c0): opaque white */
    block[2] = block[3] = 0;
    memset(block + 4, 0, 4);
    CHECK(!dxt_has_transparency(&fi, block, 4, 4));
    dxt_decode(&fi, block, 4, 4, out);
    CHECK_EQ(out[15], 0xFFFFFFFF);
}

/* The grind sparks' format goes to the host as 32-bit: some Intel graphics have no X1R5G5B5 textures, and the sparks
 * were white squares there (issues 10 and 19). The data is still read, and measured, as 16-bit. */
static void x1r5g5b5_is_widened(void)
{
    static const uint32_t formats[] = {XD3DFMT_X1R5G5B5, XD3DFMT_LIN_X1R5G5B5};
    for (int i = 0; i < 2; i++) {
        FormatInfo fi;
        CHECK(format_info(formats[i], &fi));
        CHECK_EQ(fi.host, D3DFMT_X8R8G8B8);
        CHECK_EQ(fi.widen, D3DFMT_X1R5G5B5);
        CHECK_EQ(level_bytes(&fi, 256, 256), 256 * 256 * 2);
    }
    CHECK_EQ(expand_texel(D3DFMT_X1R5G5B5, 0x0000), 0xFF000000);
    CHECK_EQ(expand_texel(D3DFMT_X1R5G5B5, 0x7FFF), 0xFFFFFFFF);
    CHECK_EQ(expand_texel(D3DFMT_X1R5G5B5, 0xFC00), 0xFFFF0000); /* the top bit is not colour */
    CHECK_EQ(expand_texel(D3DFMT_X1R5G5B5, 0x03E0), 0xFF00FF00);
    CHECK_EQ(expand_texel(D3DFMT_X1R5G5B5, 0x001F), 0xFF0000FF);
}

/* sample_hash names textures for HD replacement packs (hdtex.c): if its value for the same
 * data ever changes, every existing pack and texture dump silently stops matching. Pinned for
 * a small (every word) and a large (sampled) texture, with the values of release 0.2.1. */
static void hd_texture_names(void)
{
    unsigned char *p = (unsigned char *)malloc(128 * 1024);
    for (unsigned i = 0; i < 128 * 1024; i++)
        p[i] = (unsigned char)(i * 7 + (i >> 9));
    CHECK_EQ(sample_hash(p, 4096), 0x41F110ADD8F12C83ll);
    CHECK_EQ(sample_hash(p, 128 * 1024), 0x3401813203D456D5ll);
    free(p);
}

/* The per-frame change check must see a one-word change anywhere in a small texture (every
 * word is read up to 64 KB), or textures the game rewrites (movie frames) go stale. */
static void change_check(void)
{
    unsigned char *p = (unsigned char *)calloc(65536, 1);
    unsigned long long h0 = quick_hash(p, 65536);
    for (unsigned at = 0; at < 65536; at += 4096 + 4) {
        p[at] ^= 1;
        CHECK(quick_hash(p, 65536) != h0);
        p[at] ^= 1;
    }
    CHECK(quick_hash(p, 65536) == h0);
    free(p);
}

/* Between whole checks: a glance sees art replaced at once, and no texture goes unread for longer than CHECK_EVERY
 * frames; what is new, back in view or written by the game is read whole every time. */
static void change_check_between(void)
{
    enum { N = 43 * 1024 };
    unsigned char *p = (unsigned char *)malloc(N);
    for (unsigned bytes = 4; bytes <= N; bytes = bytes * 2 + 12) {
        unsigned h;
        for (unsigned i = 0; i < N; i++)
            p[i] = (unsigned char)(i * 7 + (i >> 9));
        h = light_hash(p, bytes);
        CHECK(light_hash(p, bytes) == h);
        for (unsigned i = 0; i < bytes; i++)
            p[i] ^= 0x55;
        CHECK(light_hash(p, bytes) != h);
    }
    free(p);
    for (unsigned slot = 0; slot < 100; slot++) {
        int due = 0;
        for (unsigned long f = 0xFFFFFFF0ul; f != 0xFFFFFFF0ul + CHECK_EVERY; f++)
            due += whole_check_due(f, slot, CHECKS_NEW, 0, 1);
        CHECK_EQ(due, 1);
        CHECK(whole_check_due(slot, 0, CHECKS_NEW - 1, 0, 1)); /* new */
        CHECK(whole_check_due(slot, 0, 9999, 1, 1));           /* the game writes it */
        CHECK(whole_check_due(slot, 0, 9999, 0, 0));           /* wasn't drawn last frame */
    }
}

/* A render target read back for the CPU (the graffiti sheet a stage builds from a custom
 * design): the host's 32-bit pixels in the game's format and pitch, padding left alone. */
static void render_target_read_back(void)
{
    const DWORD src[2 * 3] = {0xFFFFFFFFu, 0xFF000000u, 0x80FF0000u, 0xFF00FF00u, 0x000000FFu, 0xFFC0C0C0u};
    unsigned char dst[3 * 8];
    WORD p;
    memset(dst, 0xCD, sizeof dst);
    CHECK(pack_rt_pixels(XD3DFMT_LIN_R5G6B5, src, 2, 2, 3, dst, 8));
    memcpy(&p, dst, 2); CHECK_EQ(p, 0xFFFF);            /* white */
    memcpy(&p, dst + 2, 2); CHECK_EQ(p, 0x0000);        /* black */
    memcpy(&p, dst + 8, 2); CHECK_EQ(p, 0xF800);        /* red, alpha dropped */
    memcpy(&p, dst + 10, 2); CHECK_EQ(p, 0x07E0);       /* green */
    memcpy(&p, dst + 16, 2); CHECK_EQ(p, 0x001F);       /* blue */
    memcpy(&p, dst + 18, 2); CHECK_EQ(p, 0xC618);       /* the editor's paper grey: its save's see-through key */
    CHECK_EQ(dst[4], 0xCD);
    CHECK_EQ(dst[7], 0xCD);     /* the pitch's padding */
    memset(dst, 0xCD, sizeof dst);
    CHECK(pack_rt_pixels(XD3DFMT_LIN_A8R8G8B8, src, 2, 1, 3, dst, 8));
    CHECK(!memcmp(dst, &src[0], 4) && !memcmp(dst + 8, &src[2], 4) && !memcmp(dst + 16, &src[4], 4));
    CHECK_EQ(dst[4], 0xCD);
    CHECK(!pack_rt_pixels(XD3DFMT_R5G6B5, src, 2, 2, 3, dst, 8)); /* swizzled: not written */
}

void test_texconv(void)
{
    render_target_read_back();
    swizzle_tables();
    fast_as_plain();
    colour_bleed();
    dxt1_transparency();
    x1r5g5b5_is_widened();
    hd_texture_names();
    change_check();
    change_check_between();
}
