/* Texture data conversion (see texconv.h). */
#include <stdlib.h>
#include <string.h>

#include "env.h"
#include "tex.h"
#include "texconv.h"


/* ---- DXT decoding, for textures with transparent texels.
 * DXT1's transparent texels are black (and DXT3/5 art usually is too): drawn larger than
 * the texture (any resolution above 640x480), bilinear filtering blends that black into the
 * edges and outlines 2D art (text boxes, "Press Start") with a dark seam. Decoded textures get
 * the colour of their opaque neighbours in the transparent texels; alpha is unchanged. */

static DWORD rgb565(unsigned c)
{
    unsigned r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
    return (DWORD)((r * 255 + 15) / 31) << 16 | (DWORD)((g * 255 + 31) / 63) << 8 | (DWORD)((b * 255 + 15) / 31);
}

#define CH(c, shift) (((c) >> (shift)) & 0xFF)

/* (2a + b) / 3 in each channel */
static DWORD third(DWORD a, DWORD b)
{
    return (CH(a, 16) * 2 + CH(b, 16)) / 3 << 16 | (CH(a, 8) * 2 + CH(b, 8)) / 3 << 8 | (CH(a, 0) * 2 + CH(b, 0)) / 3;
}

/* The four colours of a block's colour part (8 bytes); in DXT1's three-colour blocks the last is transparent
 * black, DXT3/5 always have four colours. */
static void dxt_palette(const unsigned char *b, DWORD p[4], int dxt1)
{
    unsigned c0 = b[0] | b[1] << 8, c1 = b[2] | b[3] << 8;
    p[0] = rgb565(c0) | 0xFF000000u;
    p[1] = rgb565(c1) | 0xFF000000u;
    if (!dxt1 || c0 > c1) {
        p[2] = third(p[0], p[1]) | 0xFF000000u;
        p[3] = third(p[1], p[0]) | 0xFF000000u;
    }
    else {
        p[2] = (CH(p[0], 16) + CH(p[1], 16)) / 2 << 16 | (CH(p[0], 8) + CH(p[1], 8)) / 2 << 8 |
               (CH(p[0], 0) + CH(p[1], 0)) / 2 | 0xFF000000u;
        p[3] = 0;
    }
}

/* The eight alphas of a DXT5 block, in the top byte. */
static void dxt5_alphas(unsigned a0, unsigned a1, DWORD av[8])
{
    av[0] = a0;
    av[1] = a1;
    if (a0 == a1) /* mostly all clear or all solid: no need to divide */
        for (int i = 2; i < 6; i++)
            av[i] = a0;
    else if (a0 > a1)
        for (unsigned i = 2; i < 8; i++)
            av[i] = ((8 - i) * a0 + (i - 1) * a1) / 7;
    else
        for (unsigned i = 2; i < 6; i++)
            av[i] = ((6 - i) * a0 + (i - 1) * a1) / 5;
    if (a0 <= a1) {
        av[6] = 0;
        av[7] = 255;
    }
    for (int i = 0; i < 8; i++)
        av[i] <<= 24;
}

/* Areas decode dozens of textures the moment they appear, so this and bleed_colour are written for speed;
 * tests/test_texconv.c holds the plain versions, which they must match exactly. */
void dxt_decode(const FormatInfo *fi, const unsigned char *src, unsigned w, unsigned h, DWORD *dst)
{
    const unsigned block = fi->bpp * 2;
    for (unsigned y0 = 0; y0 < h; y0 += 4) {
        const unsigned rows = h - y0 < 4 ? h - y0 : 4;
        for (unsigned x0 = 0; x0 < w; x0 += 4, src += block) {
            const unsigned cols = w - x0 < 4 ? w - x0 : 4;
            const unsigned char *colour = block == 8 ? src : src + 8;
            unsigned idx = colour[4] | colour[5] << 8 | colour[6] << 16 | (unsigned)colour[7] << 24;
            DWORD *d = dst + (size_t)y0 * w + x0;
            DWORD p[4];
            dxt_palette(colour, p, block == 8);
            if (block == 8)
                for (unsigned y = 0; y < rows; y++, d += w, idx >>= 8)
                    for (unsigned x = 0; x < cols; x++)
                        d[x] = p[(idx >> (2 * x)) & 3];
            else if (fi->host_dxt == D3DFMT_DXT3)
                for (unsigned y = 0; y < rows; y++, d += w, idx >>= 8) {
                    const unsigned a = src[y * 2] | src[y * 2 + 1] << 8;
                    for (unsigned x = 0; x < cols; x++)
                        d[x] = (p[(idx >> (2 * x)) & 3] & 0x00FFFFFFu) | (DWORD)(((a >> (4 * x)) & 15) * 17) << 24;
                }
            else { /* DXT5: two alphas to blend, and 3-bit indices: two rows in each 3 bytes */
                DWORD av[8];
                dxt5_alphas(src[0], src[1], av);
                for (unsigned y = 0; y < rows; y++, d += w, idx >>= 8) {
                    const unsigned char *b = src + 2 + (y / 2) * 3;
                    const unsigned a = (b[0] | b[1] << 8 | b[2] << 16) >> (y & 1 ? 12 : 0);
                    for (unsigned x = 0; x < cols; x++)
                        d[x] = (p[(idx >> (2 * x)) & 3] & 0x00FFFFFFu) | av[(a >> (3 * x)) & 7];
                }
            }
        }
    }
}

enum { CLEAR, KNOWN, QUEUED }; /* bleed_colour: a texel with no colour yet, with one, or about to get one */

/* The texels around texel i, wrapping as textures do; itself is the fifth. */
static void around(unsigned i, unsigned w, unsigned h, unsigned out[9])
{
    const unsigned x = i % w, y = i / w;
    const unsigned rows[3] = {(y ? y - 1 : h - 1) * w, y * w, (y + 1 < h ? y + 1 : 0) * w};
    const unsigned cols[3] = {x ? x - 1 : w - 1, x, x + 1 < w ? x + 1 : 0};
    for (int k = 0; k < 9; k++)
        out[k] = rows[k / 3] + cols[k % 3];
}

static unsigned four(const unsigned char *p)
{
    unsigned v;
    memcpy(&v, p, 4);
    return v;
}

/* Fill fully transparent texels with the average colour of their non-transparent neighbours,
 * a few texels deep (enough for bilinear filtering at any scale and the smaller mip levels).
 * Only the texels along the edges are visited: first those beside a texel with colour, then those beside them. */
void bleed_colour(DWORD *px, unsigned w, unsigned h)
{
    const unsigned total = w * h;
    unsigned char *state = (unsigned char *)malloc(total);
    unsigned *queue = (unsigned *)malloc((size_t)total * sizeof *queue);
    unsigned first = 0, end = 0, known = 0, n[9];
    if (!state || !queue)
        goto done;
    for (unsigned i = 0; i < total; i++)
        known += state[i] = (px[i] >> 24) != 0;
    if (!known || known == total)
        goto done;
    for (unsigned y = 0; y < h; y++) {
        const unsigned char *s = state + (size_t)y * w;
        const int inside = y > 0 && y + 1 < h;
        for (unsigned x = 0; x < w; x++) {
            if (x >= 4 && !(x & 3) && x + 4 < w) { /* four at once: all with colour, or nothing but clear around */
                const unsigned char *l = s + x - 1, *r = s + x + 1;
                if (four(s + x) == 0x01010101u * KNOWN ||
                    (inside && !(four(l - w) | four(r - w) | four(l) | four(r) | four(l + w) | four(r + w)))) {
                    x += 3;
                    continue;
                }
            }
            if (s[x] != CLEAR)
                continue;
            around(y * w + x, w, h, n);
            for (int k = 0; k < 9; k++)
                if (state[n[k]] == KNOWN) {
                    queue[end++] = y * w + x;
                    break;
                }
        }
    }
    for (int pass = 0; pass < 4 && first < end; pass++) {
        const unsigned start = first;
        for (first = start; first < end; first++) {
            unsigned r = 0, g = 0, b = 0, count = 0;
            around(queue[first], w, h, n);
            for (int k = 0; k < 9; k++)
                if (state[n[k]] == KNOWN) {
                    const DWORD p = px[n[k]];
                    r += CH(p, 16);
                    g += CH(p, 8);
                    b += CH(p, 0);
                    count++;
                }
            px[queue[first]] = (r / count) << 16 | (g / count) << 8 | (b / count); /* alpha is 0, and stays it */
        }
        for (unsigned i = start; i < first; i++) /* only now: a pass doesn't build on itself */
            state[queue[i]] = KNOWN;
        for (unsigned i = start; i < first && pass < 3; i++) {
            around(queue[i], w, h, n);
            for (int k = 0; k < 9; k++)
                if (state[n[k]] == CLEAR) {
                    state[n[k]] = QUEUED;
                    queue[end++] = n[k];
                }
        }
    }
done:
    free(state);
    free(queue);
}

/* Does this DXT texture have transparent texels? DXT1: a three-colour block that uses index 3;
 * DXT3/5: any alpha below opaque (checked on level 0). */
int dxt_has_transparency(const FormatInfo *fi, const unsigned char *src, unsigned w, unsigned h)
{
    unsigned blocks = ((w + 3) / 4) * ((h + 3) / 4);
    for (unsigned i = 0; i < blocks; i++) {
        const unsigned char *b = src + i * fi->bpp * 2;
        if (fi->bpp == 4) {
            unsigned c0 = b[0] | b[1] << 8, c1 = b[2] | b[3] << 8;
            unsigned idx = b[4] | b[5] << 8 | b[6] << 16 | (unsigned)b[7] << 24;
            if (c0 <= c1)
                for (int k = 0; k < 16; k++)
                    if (((idx >> (2 * k)) & 3) == 3)
                        return 1;
        }
        else if (fi->host_dxt == D3DFMT_DXT3) {
            for (int k = 0; k < 8; k++)
                if (b[k] != 0xFF)
                    return 1;
        }
        else if (b[0] != 0xFF || b[1] != 0xFF)
            return 1;
    }
    return 0;
}

DWORD expand_texel(D3DFORMAT f, unsigned v)
{
    unsigned a = 255, r, g, b;
    switch (f) {
    case D3DFMT_A1R5G5B5: a = v & 0x8000 ? 255 : 0; /* fall through */
    case D3DFMT_X1R5G5B5: r = (v >> 10 & 31) * 255 / 31; g = (v >> 5 & 31) * 255 / 31; b = (v & 31) * 255 / 31; break;
    case D3DFMT_R5G6B5: r = (v >> 11 & 31) * 255 / 31; g = (v >> 5 & 63) * 255 / 63; b = (v & 31) * 255 / 31; break;
    case D3DFMT_A4R4G4B4: a = (v >> 12 & 15) * 17; r = (v >> 8 & 15) * 17; g = (v >> 4 & 15) * 17; b = (v & 15) * 17; break;
    case D3DFMT_A8: a = v; r = g = b = 255; break;
    case D3DFMT_A8L8: a = v >> 8; r = g = b = v & 255; break;
    default: r = g = b = v & 255; break; /* L8 */
    }
    return (DWORD)a << 24 | r << 16 | g << 8 | b;
}

int format_info(uint32_t f, FormatInfo *fi)
{
    memset(fi, 0, sizeof *fi);
    switch (f) {
    case XD3DFMT_A8R8G8B8: fi->host = D3DFMT_A8R8G8B8; fi->bpp = 32; return 1;
    case XD3DFMT_X8R8G8B8: fi->host = D3DFMT_X8R8G8B8; fi->bpp = 32; return 1;
    case XD3DFMT_LIN_A8R8G8B8: fi->host = D3DFMT_A8R8G8B8; fi->bpp = 32; fi->linear = 1; return 1;
    case XD3DFMT_LIN_X8R8G8B8: fi->host = D3DFMT_X8R8G8B8; fi->bpp = 32; fi->linear = 1; return 1;
    case XD3DFMT_R5G6B5: fi->host = D3DFMT_R5G6B5; fi->bpp = 16; return 1;
    case XD3DFMT_LIN_R5G6B5: fi->host = D3DFMT_R5G6B5; fi->bpp = 16; fi->linear = 1; return 1;
    case XD3DFMT_A1R5G5B5: fi->host = D3DFMT_A1R5G5B5; fi->bpp = 16; return 1;
    case XD3DFMT_LIN_A1R5G5B5: fi->host = D3DFMT_A1R5G5B5; fi->bpp = 16; fi->linear = 1; return 1;
    /* The host's own X1R5G5B5 is optional, and some Intel graphics seem to lack it: with no texture the
     * grind sparks, the one thing seen using it, were solid white squares (issues 10 and 19). */
    case XD3DFMT_X1R5G5B5: fi->host = D3DFMT_X8R8G8B8; fi->widen = D3DFMT_X1R5G5B5; fi->bpp = 16; return 1;
    case XD3DFMT_LIN_X1R5G5B5:
        fi->host = D3DFMT_X8R8G8B8; fi->widen = D3DFMT_X1R5G5B5; fi->bpp = 16; fi->linear = 1; return 1;
    case XD3DFMT_A4R4G4B4: fi->host = D3DFMT_A4R4G4B4; fi->bpp = 16; return 1;
    case XD3DFMT_LIN_A4R4G4B4: fi->host = D3DFMT_A4R4G4B4; fi->bpp = 16; fi->linear = 1; return 1;
    case XD3DFMT_L8: fi->host = D3DFMT_L8; fi->bpp = 8; return 1;
    case XD3DFMT_LIN_L8: fi->host = D3DFMT_L8; fi->bpp = 8; fi->linear = 1; return 1;
    case XD3DFMT_A8: fi->host = D3DFMT_A8; fi->bpp = 8; return 1;
    case XD3DFMT_LIN_A8: fi->host = D3DFMT_A8; fi->bpp = 8; fi->linear = 1; return 1;
    case XD3DFMT_AL8: fi->host = D3DFMT_A8L8; fi->bpp = 8; fi->expand_al8 = 1; return 1;
    case XD3DFMT_LIN_AL8: fi->host = D3DFMT_A8L8; fi->bpp = 8; fi->expand_al8 = 1; fi->linear = 1; return 1;
    case XD3DFMT_A8L8: fi->host = D3DFMT_A8L8; fi->bpp = 16; return 1;
    case XD3DFMT_LIN_A8L8: fi->host = D3DFMT_A8L8; fi->bpp = 16; fi->linear = 1; return 1;
    case XD3DFMT_DXT1: fi->host = fi->host_dxt = D3DFMT_DXT1; fi->bpp = 4; fi->dxt = 1; return 1;
    case XD3DFMT_DXT2: fi->host = fi->host_dxt = D3DFMT_DXT3; fi->bpp = 8; fi->dxt = 1; return 1;
    case XD3DFMT_DXT4: fi->host = fi->host_dxt = D3DFMT_DXT5; fi->bpp = 8; fi->dxt = 1; return 1;
    default: return 0;
    }
}

/* Xbox swizzle: interleave x and y bits (x first) while both dimensions have bits left. */
unsigned swizzle(unsigned x, unsigned y, unsigned w, unsigned h)
{
    unsigned off = 0, bit = 0;
    for (unsigned m = 1; m < w || m < h; m <<= 1) {
        if (m < w) {
            if (x & m)
                off |= 1u << bit;
            bit++;
        }
        if (m < h) {
            if (y & m)
                off |= 1u << bit;
            bit++;
        }
    }
    return off;
}

unsigned long long sample_hash(const unsigned char *p, unsigned bytes)
{
    unsigned long long h = 1469598103934665603ull;
    unsigned step = bytes > 65536 ? 61 : 1; /* sparse for large textures */
    for (unsigned i = 0; i + 4 <= bytes; i += 4 * step) {
        h ^= *(const unsigned *)(p + i);
        h *= 1099511628211ull;
    }
    return h;
}

/* The per-frame change check: the same samples as sample_hash, but in 32-bit arithmetic. A
 * 64-bit multiply is a call (_allmul) in a 32-bit build, and sample_hash per texture per frame
 * was a third of each frame's CPU time. Two independent lanes, so a change that one lane misses
 * is still caught by the other. */
unsigned long long quick_hash(const unsigned char *p, unsigned bytes)
{
    static int full = -1; /* REJET_TEXFULL=1: every word of every texture (testing missed changes) */
    unsigned a = 2166136261u, b = 0x9E3779B9u, step;
    if (full < 0)
        full = env_present("REJET_TEXFULL");
    step = bytes > 65536 && !full ? 61 : 1;
    for (unsigned i = 0; i + 4 <= bytes; i += 4 * step) {
        unsigned v = *(const unsigned *)(p + i);
        a = (a ^ v) * 16777619u;
        b = (b + v) * 0x85EBCA6Bu;
        b ^= b >> 13;
    }
    return (unsigned long long)a << 32 | b;
}

/* A glance: LIGHT_WORDS words spread over the texture (all of a tiny one). It sees art being replaced; a small edit can
 * slip past it until the next whole check. An odd step, so that it lands on every part of a DXT block. */
unsigned light_hash(const unsigned char *p, unsigned bytes)
{
    const unsigned words = bytes / 4, step = words > LIGHT_WORDS * 2 ? (words / LIGHT_WORDS - 1) | 1 : 1;
    unsigned a = 2166136261u;
    for (unsigned i = step / 2; i < words; i += step)
        a = (a ^ *(const unsigned *)(p + i * 4)) * 16777619u;
    return a;
}

/* Is the whole texture read this frame? The game's art doesn't change once loaded, and reading all of it every frame
 * was an eighth of a frame's work. `written`: the game writes this one as it plays (tex.c). `same`: whole checks in a row that
 * found no change; `slot` spreads the textures over the frames. */
int whole_check_due(unsigned long frame, unsigned slot, unsigned same, int written, int seen_last_frame)
{
    return written || !seen_last_frame || same < CHECKS_NEW || (frame + slot) % CHECK_EVERY == 0;
}

unsigned level_bytes(const FormatInfo *fi, unsigned w, unsigned h)
{
    if (fi->dxt)
        return ((w + 3) / 4) * ((h + 3) / 4) * (fi->bpp * 2); /* 8 or 16 bytes per block */
    return w * h * fi->bpp / 8;
}

/* Xbox 3D swizzle: interleave x, y and z bits (in that order) while each has bits left. */
unsigned swizzle3(unsigned x, unsigned y, unsigned z, unsigned w, unsigned h, unsigned d)
{
    unsigned off = 0, bit = 0;
    for (unsigned m = 1; m < w || m < h || m < d; m <<= 1) {
        if (m < w) {
            if (x & m)
                off |= 1u << bit;
            bit++;
        }
        if (m < h) {
            if (y & m)
                off |= 1u << bit;
            bit++;
        }
        if (m < d) {
            if (z & m)
                off |= 1u << bit;
            bit++;
        }
    }
    return off;
}


/* A render target read back for the CPU (d3d.c rt_read_back): host 32-bit rows written in the
 * game's linear format, with its pitch. 16-bit colour keeps the top bits, as the Xbox stores it:
 * the graffiti editor's save makes a canvas pixel transparent only if it is exactly 0xC618 (its
 * paper grey, 192,192,192, at 0x12EA0E), so rounding (0xBDF7) left a box round every design. */
int pack_rt_pixels(uint32_t f, const DWORD *src, unsigned src_pitch_px, unsigned w, unsigned h, unsigned char *dst,
                   unsigned dst_pitch)
{
    if (f != XD3DFMT_LIN_R5G6B5 && f != XD3DFMT_LIN_A8R8G8B8 && f != XD3DFMT_LIN_X8R8G8B8)
        return 0;
    for (unsigned y = 0; y < h; y++) {
        const DWORD *s = src + (size_t)y * src_pitch_px;
        unsigned char *d = dst + (size_t)y * dst_pitch;
        if (f != XD3DFMT_LIN_R5G6B5) {
            memcpy(d, s, (size_t)w * 4);
            continue;
        }
        for (unsigned x = 0; x < w; x++) {
            DWORD c = s[x];
            WORD p = (WORD)(((c >> 8) & 0xF800u) | ((c >> 5) & 0x07E0u) | ((c >> 3) & 0x001Fu));
            memcpy(d + x * 2, &p, 2);
        }
    }
    return 1;
}
