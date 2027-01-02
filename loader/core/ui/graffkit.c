/* Custom graffiti: a design save's layout and turning a picture into a design (graffkit.h). */
#include "graffkit.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "d3d/texconv.h"

static const unsigned EDITOR_BYTES[5] = {2048, 2048, 3072, 4096, 8192};
static const unsigned CANVAS_W[5] = {128, 128, 512, 512, 1024}, CANVAS_H[5] = {128, 128, 256, 256, 256};
static const unsigned DESIGN_W[5] = {128, 128, 384, 512, 1024}; /* M: the thumbnail is 3:2, and drawings stay left of 384 */
static const unsigned THUMB_W[5] = {32, 32, 48, 64, 128}; /* 32 high; the thumbnail part's length / 64 */
static const char *const SIZE_NAME[5] = {"SS", "S", "M", "L", "XL"};

const char *graffkit_size_name(int size)
{
    return size >= 0 && size < 5 ? SIZE_NAME[size] : "";
}

void graffkit_canvas_size(int size, unsigned *w, unsigned *h)
{
    *w = size >= 0 && size < 5 ? CANVAS_W[size] : 0;
    *h = size >= 0 && size < 5 ? CANVAS_H[size] : 0;
}

void graffkit_design_size(int size, unsigned *w, unsigned *h)
{
    *w = size >= 0 && size < 5 ? DESIGN_W[size] : 0;
    *h = size >= 0 && size < 5 ? CANVAS_H[size] : 0;
}

void graffkit_thumb_size(int size, unsigned *w, unsigned *h)
{
    *w = size >= 0 && size < 5 ? THUMB_W[size] : 0;
    *h = size >= 0 && size < 5 ? 32 : 0;
}

void graffkit_thumbnail(const unsigned char *bgra, unsigned w, unsigned dw, unsigned dh, uint16_t *thumb,
                        unsigned tw, unsigned th)
{
    for (unsigned ty = 0; ty < th; ty++)
        for (unsigned tx = 0; tx < tw; tx++) {
            unsigned x0 = tx * dw / tw, x1 = (tx + 1) * dw / tw, y0 = ty * dh / th, y1 = (ty + 1) * dh / th;
            double sum[3] = {0, 0, 0}, a_sum = 0, n = (double)(x1 - x0) * (y1 - y0);
            unsigned c[3];
            for (unsigned y = y0; y < y1; y++)
                for (unsigned x = x0; x < x1; x++) {
                    const unsigned char *p = bgra + ((size_t)y * w + x) * 4;
                    for (int k = 0; k < 3; k++) /* over the paper's grey, 192, as the editor's canvas */
                        sum[k] += (p[2 - k] * p[3] + 192.0 * (255 - p[3])) / 255.0;
                    a_sum += p[3];
                }
            if (a_sum == 0) {
                thumb[ty * tw + tx] = GRAFF_PAPER;
                continue;
            }
            for (int k = 0; k < 3; k++)
                c[k] = (unsigned)(sum[k] / n + 0.5);
            thumb[ty * tw + tx] = (uint16_t)(((c[0] >> 3) << 11) | ((c[1] >> 2) << 5) | (c[2] >> 3));
        }
}

void graffkit_write_design(const unsigned char *bgra, const GraffLayout *l, unsigned char *file)
{
    unsigned dw, dh, tw, th;
    unsigned char *used;
    graffkit_design_size(l->size, &dw, &dh);
    graffkit_thumb_size(l->size, &tw, &th);
    memcpy(file + l->off[GRAFF_PICTURE], bgra, l->len[GRAFF_PICTURE]);
    if ((size_t)tw * th * 2 == l->len[GRAFF_THUMB])
        graffkit_thumbnail(bgra, l->w, dw, dh, (uint16_t *)(file + l->off[GRAFF_THUMB]), tw, th);
    if (!(used = (unsigned char *)malloc((size_t)dw * dh * 4)))
        return;
    for (unsigned y = 0; y < dh; y++)
        memcpy(used + (size_t)y * dw * 4, bgra + (size_t)y * l->w * 4, (size_t)dw * 4);
    memset(file + l->off[GRAFF_CANVAS], 0, l->len[GRAFF_CANVAS]);
    memset(file + l->off[GRAFF_WALL], 0, l->len[GRAFF_WALL]);
    graffkit_canvas(used, dw, dh, (uint16_t *)(file + l->off[GRAFF_CANVAS]));
    graffkit_dxt3(used, dw, dh, file + l->off[GRAFF_WALL]);
    free(used);
}

void graffkit_fit_design(const unsigned char *rgba, unsigned sw, unsigned sh, unsigned char *bgra, int size, int mode)
{
    unsigned w, h, dw, dh;
    unsigned char *part;
    graffkit_canvas_size(size, &w, &h);
    graffkit_design_size(size, &dw, &dh);
    memset(bgra, 0, (size_t)w * h * 4);
    if (!w || !(part = (unsigned char *)malloc((size_t)dw * dh * 4)))
        return;
    graffkit_fit(rgba, sw, sh, part, dw, dh, mode);
    for (unsigned y = 0; y < dh; y++)
        memcpy(bgra + (size_t)y * w * 4, part + (size_t)y * dw * 4, (size_t)dw * 4);
    free(part);
}

void graffkit_preview(const unsigned char *bgra, unsigned w, unsigned h, unsigned char *out)
{
    for (unsigned y = 0; y < h; y++)
        for (unsigned x = 0; x < w; x++) {
            size_t i = ((size_t)y * w + x) * 4;
            unsigned wall = ((x / 16) ^ (y / 16)) & 1 ? 150u : 128u, a = bgra ? bgra[i + 3] : 0;
            for (int k = 0; k < 3; k++)
                out[i + k] = (unsigned char)((bgra ? bgra[i + k] * a : 0) / 255u + wall * (255u - a) / 255u);
            out[i + 3] = 255;
        }
}

void graffkit_save_name(int slot, wchar_t name[12])
{
    static const wchar_t PREFIX[] = L"GRAFFITI";
    memcpy(name, PREFIX, 8 * sizeof(wchar_t));
    name[8] = (wchar_t)(L'0' + slot / 100 % 10);
    name[9] = (wchar_t)(L'0' + slot / 10 % 10);
    name[10] = (wchar_t)(L'0' + slot % 10);
    name[11] = 0;
}

void graffkit_folder_name(const wchar_t *save_name, char out[13])
{
    unsigned long long h = 0;
    for (; *save_name; save_name++)
        h = (h * 0x10000ull + (unsigned short)*save_name) % 0xFFFFFFFFFFC5ull;
    for (int i = 11; i >= 0; i--, h >>= 4)
        out[i] = "0123456789ABCDEF"[h & 15];
    out[12] = 0;
}

size_t graffkit_file_size(int size)
{
    if (size < 0 || size > 4)
        return 0;
    return 0x9C + EDITOR_BYTES[size] + (size_t)CANVAS_W[size] * CANVAS_H[size] * 7 + 720 + 16;
}

void graffkit_new_design(int size, unsigned char *file)
{
    /* each size's stamp grid, as the editor resets it (positions at 0x22C650, scales at 0x22C8A8; 0x122D80): x step, y step, the scale three times */
    static const float GRID[5][5] = {
        {1.1f, 1.6f, 0.7f, 0.7f, 0.7f}, {1.1f, 1.6f, 0.7f, 0.7f, 0.7f}, {1.2f, 1.2f, 0.6f, 0.6f, 0.6f},
        {1.0f, 1.0f, 0.5f, 0.5f, 0.5f}, {0.7f, 0.5f, 0.3f, 0.3f, 0.3f}};
    size_t len = graffkit_file_size(size), at;
    if (!len)
        return;
    memset(file, 0, len);
    file[0] = (unsigned char)size;
    memcpy(file + 4, "JSRF", 4);
    at = len - 16 - 720;
    for (int i = 0; i < 15; i++) { /* 48 bytes each: no stamp, then x, y, 10, three zeros, the scale */
        float rec[12] = {0};
        unsigned none = 0xFFFFFFFFu;
        rec[3] = GRID[size][0] * (float)(i % 5 - 2);
        rec[4] = GRID[size][1] * (float)(1 - i / 5);
        rec[5] = 10.0f;
        rec[9] = GRID[size][2], rec[10] = GRID[size][3], rec[11] = GRID[size][4];
        memcpy(rec, &none, 4);
        memcpy(file + at + (size_t)i * 48, rec, 48);
    }
    file[len - 4] = 3; /* the editor's own last value: 3 in designs without stamps */
    {
        GraffLayout l;
        unsigned w, h;
        if (graffkit_layout(file, len, &l)) { /* an empty canvas: all paper, nothing on walls */
            graffkit_design_size(size, &w, &h);
            for (size_t i = 0; i < (size_t)w * h; i++)
                ((uint16_t *)(file + l.off[GRAFF_CANVAS]))[i] = GRAFF_PAPER;
            for (size_t i = 0; i < l.len[GRAFF_THUMB] / 2; i++)
                ((uint16_t *)(file + l.off[GRAFF_THUMB]))[i] = GRAFF_PAPER;
        }
    }
}

int graffkit_layout(const unsigned char *file, size_t len, GraffLayout *out)
{
    GraffLayout l;
    size_t at;
    if (!file || len < 0x9C || memcmp(file + 4, "JSRF", 4) || file[0] > 4)
        return 0;
    memset(&l, 0, sizeof l);
    l.size = file[0];
    l.w = CANVAS_W[l.size];
    l.h = CANVAS_H[l.size];
    l.len[GRAFF_HEADER] = 16;
    l.len[GRAFF_THUMB] = EDITOR_BYTES[l.size];
    l.len[GRAFF_CANVAS] = (size_t)l.w * l.h * 2;
    l.len[GRAFF_PICTURE] = (size_t)l.w * l.h * 4;
    l.len[GRAFF_WALL] = (size_t)l.w * l.h;
    l.len[GRAFF_SETTINGS] = 720;
    l.len[GRAFF_END] = 16;
    at = GRAFF_SIG_OFFSET + GRAFF_PARTS * GRAFF_SIG_BYTES; /* 0x9C */
    for (int i = GRAFF_THUMB; i < GRAFF_PARTS; i++) {
        l.off[i] = at;
        at += l.len[i];
    }
    l.total = at;
    if (len != l.total)
        return 0;
    *out = l;
    return 1;
}

/* ---- fitting a picture to the canvas */

static double clampd(double v, double lo, double hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

/* Add source pixel (x, y), weighted, to premultiplied sums; outside the picture is see-through. */
static void add_px(const unsigned char *rgba, unsigned sw, unsigned sh, long x, long y, double wt, double acc[4])
{
    const unsigned char *p;
    double a;
    if (x < 0 || y < 0 || x >= (long)sw || y >= (long)sh || wt <= 0)
        return;
    p = rgba + ((size_t)y * sw + (size_t)x) * 4;
    a = p[3] / 255.0;
    acc[0] += p[0] * a * wt;
    acc[1] += p[1] * a * wt;
    acc[2] += p[2] * a * wt;
    acc[3] += a * wt;
}

void graffkit_fit(const unsigned char *rgba, unsigned sw, unsigned sh, unsigned char *bgra, unsigned w,
                  unsigned h, int mode)
{
    double sx = (double)w / sw, sy = (double)h / sh;
    double s = mode == GRAFF_FILL ? (sx > sy ? sx : sy) : (sx < sy ? sx : sy);
    double ox = (w - sw * s) / 2, oy = (h - sh * s) / 2;
    for (unsigned y = 0; y < h; y++)
        for (unsigned x = 0; x < w; x++) {
            double acc[4] = {0, 0, 0, 0}, area;
            unsigned char *d = bgra + ((size_t)y * w + x) * 4;
            if (s < 1) { /* shrinking: the average over the pixel's footprint */
                double u0 = (x - ox) / s, u1 = (x + 1 - ox) / s, v0 = (y - oy) / s, v1 = (y + 1 - oy) / s;
                area = (u1 - u0) * (v1 - v0);
                for (long j = (long)floor(v0); j < (long)ceil(v1); j++) {
                    double wy = (j + 1 < v1 ? j + 1 : v1) - (j > v0 ? j : v0);
                    for (long i = (long)floor(u0); i < (long)ceil(u1); i++) {
                        double wx = (i + 1 < u1 ? i + 1 : u1) - (i > u0 ? i : u0);
                        add_px(rgba, sw, sh, i, j, wx * wy, acc);
                    }
                }
            }
            else { /* enlarging: bilinear inside the picture, its edge cut by how much of the pixel it covers */
                double u = (x + 0.5 - ox) / s - 0.5, v = (y + 0.5 - oy) / s - 0.5;
                double cx = clampd(x + 1, ox, ox + sw * s) - clampd(x, ox, ox + sw * s);
                double cy = clampd(y + 1, oy, oy + sh * s) - clampd(y, oy, oy + sh * s);
                long i, j;
                double fu, fv;
                u = clampd(u, 0, sw - 1);
                v = clampd(v, 0, sh - 1);
                i = (long)floor(u), j = (long)floor(v);
                fu = u - i, fv = v - j;
                area = 1 / (cx * cy > 0 ? cx * cy : 1e-9);
                if (cx * cy <= 0)
                    acc[3] = 0;
                else {
                    add_px(rgba, sw, sh, i, j, (1 - fu) * (1 - fv), acc);
                    add_px(rgba, sw, sh, i + 1, j, fu * (1 - fv), acc);
                    add_px(rgba, sw, sh, i, j + 1, (1 - fu) * fv, acc);
                    add_px(rgba, sw, sh, i + 1, j + 1, fu * fv, acc);
                }
            }
            if (acc[3] <= 0) {
                d[0] = d[1] = d[2] = d[3] = 0;
                continue;
            }
            d[2] = (unsigned char)(acc[0] / acc[3] + 0.5); /* R8G8B8A8 in, B8G8R8A8 out */
            d[1] = (unsigned char)(acc[1] / acc[3] + 0.5);
            d[0] = (unsigned char)(acc[2] / acc[3] + 0.5);
            d[3] = (unsigned char)(acc[3] / area * 255 + 0.5 > 255 ? 255 : acc[3] / area * 255 + 0.5);
        }
}

void graffkit_canvas(const unsigned char *bgra, unsigned w, unsigned h, uint16_t *canvas)
{
    for (size_t i = 0; i < (size_t)w * h; i++) {
        const unsigned char *p = bgra + i * 4;
        unsigned c[3];
        if (!p[3]) {
            canvas[i] = GRAFF_PAPER;
            continue;
        }
        for (int k = 0; k < 3; k++) /* over the paper's grey, 192 */
            c[k] = (p[2 - k] * p[3] + 192u * (255u - p[3]) + 127u) / 255u;
        canvas[i] = (uint16_t)(((c[0] >> 3) << 11) | ((c[1] >> 2) << 5) | (c[2] >> 3));
    }
}

/* ---- DXT3 */

static const double CHAN_W[3] = {0.299, 0.587, 0.114}; /* how much each channel's error shows (R, G, B) */

static void expand565(unsigned c, int out[3])
{
    unsigned r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
    out[0] = (int)((r << 3) | (r >> 2));
    out[1] = (int)((g << 2) | (g >> 4));
    out[2] = (int)((b << 3) | (b >> 2));
}

static unsigned quant565(const double c[3])
{
    int r = (int)(c[0] * 31 / 255 + 0.5), g = (int)(c[1] * 63 / 255 + 0.5), b = (int)(c[2] * 31 / 255 + 0.5);
    r = r < 0 ? 0 : r > 31 ? 31 : r;
    g = g < 0 ? 0 : g > 63 ? 63 : g;
    b = b < 0 ? 0 : b > 31 ? 31 : b;
    return (unsigned)((r << 11) | (g << 5) | b);
}

typedef struct Block {
    double px[16][3]; /* R, G, B */
    double wt[16];    /* how much each pixel counts: by alpha, a little for see-through ones */
} Block;

/* The best index for each pixel with endpoints c0, c1 (the four-colour palette); the error. */
static double block_fit(const Block *b, unsigned c0, unsigned c1, unsigned char idx[16])
{
    int p[4][3], e0[3], e1[3];
    double err = 0;
    expand565(c0, e0);
    expand565(c1, e1);
    for (int k = 0; k < 3; k++) {
        p[0][k] = e0[k];
        p[1][k] = e1[k];
        p[2][k] = (2 * e0[k] + e1[k]) / 3;
        p[3][k] = (e0[k] + 2 * e1[k]) / 3;
    }
    for (int i = 0; i < 16; i++) {
        double best = 1e30;
        for (int j = 0; j < 4; j++) {
            double d = 0;
            for (int k = 0; k < 3; k++) {
                double t = b->px[i][k] - p[j][k];
                d += CHAN_W[k] * t * t;
            }
            if (d < best) {
                best = d;
                idx[i] = (unsigned char)j;
            }
        }
        err += best * b->wt[i];
    }
    return err;
}

/* Endpoints by least squares for the given indices (each pixel a fixed mix of the two). */
static int least_squares(const Block *b, const unsigned char idx[16], double e0[3], double e1[3])
{
    static const double MIX[4] = {1, 0, 2.0 / 3, 1.0 / 3};
    double aa = 0, ab = 0, bb = 0, ax[3] = {0, 0, 0}, bx[3] = {0, 0, 0}, det;
    for (int i = 0; i < 16; i++) {
        double a = MIX[idx[i]], c = 1 - a, w = b->wt[i];
        aa += w * a * a;
        ab += w * a * c;
        bb += w * c * c;
        for (int k = 0; k < 3; k++) {
            ax[k] += w * a * b->px[i][k];
            bx[k] += w * c * b->px[i][k];
        }
    }
    det = aa * bb - ab * ab;
    if (fabs(det) < 1e-9)
        return 0;
    for (int k = 0; k < 3; k++) {
        e0[k] = (ax[k] * bb - bx[k] * ab) / det;
        e1[k] = (bx[k] * aa - ax[k] * ab) / det;
    }
    return 1;
}

static void encode_colour(const Block *b, unsigned char out[8])
{
    double mean[3] = {0, 0, 0}, sum = 0, cov[6] = {0, 0, 0, 0, 0, 0}, axis[3] = {1, 1, 1}, lo = 1e30, hi = -1e30;
    double e0[3], e1[3], err, best_err;
    unsigned c0, c1, best0, best1;
    unsigned char idx[16], best_idx[16];
    unsigned bits = 0;
    for (int i = 0; i < 16; i++) {
        sum += b->wt[i];
        for (int k = 0; k < 3; k++)
            mean[k] += b->wt[i] * b->px[i][k];
    }
    for (int k = 0; k < 3; k++)
        mean[k] /= sum;
    for (int i = 0; i < 16; i++) { /* the colours' main direction (power iteration on the covariance) */
        double d[3] = {b->px[i][0] - mean[0], b->px[i][1] - mean[1], b->px[i][2] - mean[2]};
        cov[0] += b->wt[i] * d[0] * d[0], cov[1] += b->wt[i] * d[0] * d[1], cov[2] += b->wt[i] * d[0] * d[2];
        cov[3] += b->wt[i] * d[1] * d[1], cov[4] += b->wt[i] * d[1] * d[2], cov[5] += b->wt[i] * d[2] * d[2];
    }
    for (int it = 0; it < 8; it++) {
        double n[3] = {cov[0] * axis[0] + cov[1] * axis[1] + cov[2] * axis[2],
                       cov[1] * axis[0] + cov[3] * axis[1] + cov[4] * axis[2],
                       cov[2] * axis[0] + cov[4] * axis[1] + cov[5] * axis[2]};
        double len = sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        if (len < 1e-9)
            break;
        for (int k = 0; k < 3; k++)
            axis[k] = n[k] / len;
    }
    for (int i = 0; i < 16; i++) {
        double t;
        if (b->wt[i] <= 0)
            continue;
        t = (b->px[i][0] - mean[0]) * axis[0] + (b->px[i][1] - mean[1]) * axis[1] + (b->px[i][2] - mean[2]) * axis[2];
        lo = t < lo ? t : lo;
        hi = t > hi ? t : hi;
    }
    for (int k = 0; k < 3; k++) {
        e0[k] = mean[k] + axis[k] * hi;
        e1[k] = mean[k] + axis[k] * lo;
    }
    best0 = quant565(e0);
    best1 = quant565(e1);
    best_err = block_fit(b, best0, best1, best_idx);
    c0 = c1 = quant565(mean); /* a flat block */
    if ((err = block_fit(b, c0, c1, idx)) < best_err)
        best_err = err, best0 = c0, best1 = c1, memcpy(best_idx, idx, 16);
    for (int i = 0; i < 16; i++) /* pairs of the block's own colours: edges where three colours meet */
        for (int j = i + 1; j < 16; j++) {
            if (b->wt[i] < 0.5 || b->wt[j] < 0.5)
                continue;
            c0 = quant565(b->px[i]);
            c1 = quant565(b->px[j]);
            if (c0 == c1)
                continue;
            if ((err = block_fit(b, c0, c1, idx)) < best_err)
                best_err = err, best0 = c0, best1 = c1, memcpy(best_idx, idx, 16);
        }
    for (int it = 0; it < 3; it++) { /* refine: endpoints for the indices, then indices for them */
        if (!least_squares(b, best_idx, e0, e1))
            break;
        c0 = quant565(e0);
        c1 = quant565(e1);
        if ((err = block_fit(b, c0, c1, idx)) >= best_err)
            break;
        best_err = err, best0 = c0, best1 = c1, memcpy(best_idx, idx, 16);
    }
    for (int round = 0; round < 4; round++) { /* one 565 step either way on each channel of each end */
        static const unsigned STEP[3] = {1u << 11, 1u << 5, 1u}, MAXV[3] = {31u << 11, 63u << 5, 31u};
        static const unsigned MASK[3] = {0xF800u, 0x07E0u, 0x001Fu};
        int better = 0;
        for (int e = 0; e < 2; e++)
            for (int k = 0; k < 3; k++)
                for (int dir = -1; dir <= 1; dir += 2) {
                    unsigned c = e ? best1 : best0, v = c & MASK[k];
                    if ((dir < 0 && v == 0) || (dir > 0 && v == MAXV[k]))
                        continue;
                    c = (c & ~MASK[k]) | (dir < 0 ? v - STEP[k] : v + STEP[k]);
                    c0 = e ? best0 : c;
                    c1 = e ? c : best1;
                    if ((err = block_fit(b, c0, c1, idx)) < best_err)
                        best_err = err, best0 = c0, best1 = c1, memcpy(best_idx, idx, 16), better = 1;
                }
        if (!better)
            break;
    }
    if (best0 < best1) { /* the first end the larger, as four-colour blocks are written */
        unsigned t = best0;
        static const unsigned char SWAP[4] = {1, 0, 3, 2};
        best0 = best1;
        best1 = t;
        for (int i = 0; i < 16; i++)
            best_idx[i] = SWAP[best_idx[i]];
    }
    if (best0 == best1)
        memset(best_idx, 0, 16);
    for (int i = 15; i >= 0; i--)
        bits = (bits << 2) | best_idx[i];
    out[0] = (unsigned char)best0, out[1] = (unsigned char)(best0 >> 8);
    out[2] = (unsigned char)best1, out[3] = (unsigned char)(best1 >> 8);
    for (int k = 0; k < 4; k++)
        out[4 + k] = (unsigned char)(bits >> (8 * k));
}

void graffkit_dxt3(const unsigned char *bgra, unsigned w, unsigned h, unsigned char *out)
{
    DWORD *px = (DWORD *)malloc((size_t)w * h * 4);
    if (!px)
        return;
    memcpy(px, bgra, (size_t)w * h * 4);
    bleed_colour(px, w, h); /* see-through pixels take their neighbours' colour: no dark fringes when filtered */
    for (unsigned by = 0; by < h / 4; by++)
        for (unsigned bx = 0; bx < w / 4; bx++) {
            unsigned char *o = out + ((size_t)by * (w / 4) + bx) * 16;
            Block b;
            for (int i = 0; i < 16; i++) {
                DWORD c = px[(size_t)(by * 4 + i / 4) * w + bx * 4 + (unsigned)(i % 4)];
                unsigned a = c >> 24;
                unsigned nib = (a * 15u + 127u) / 255u;
                b.px[i][0] = (c >> 16) & 0xFF;
                b.px[i][1] = (c >> 8) & 0xFF;
                b.px[i][2] = c & 0xFF;
                b.wt[i] = (a + 4) / 259.0;
                if (i & 1)
                    o[i / 2] |= (unsigned char)(nib << 4);
                else
                    o[i / 2] = (unsigned char)nib;
            }
            encode_colour(&b, o + 8);
        }
    free(px);
}

/* Where a size is in the first player's strip (the game's table at 0x1F4240), and how wide the sheet is, in bytes: a
 * row of 4 x 4 blocks is 4096. */
static unsigned char *sheet_at(unsigned char *sheet, int size)
{
    static const struct { unsigned x, y; } AT[GRAFF_SIZES] = {{896, 0}, {896, 128}, {512, 0}, {0, 0}, {0, 0}};
    return sheet + AT[size].y / 4 * 4096 + AT[size].x * 4;
}

int graffkit_sheet_put(unsigned char *sheet, int size, const unsigned char *wall, size_t len)
{
    unsigned w, h;
    graffkit_design_size(size, &w, &h);
    if (!w || len != w * h)
        return 0;
    for (unsigned y = 0; y < h / 4; y++)
        memcpy(sheet_at(sheet, size) + y * 4096, wall + y * w * 4, w * 4);
    return 1;
}

int graffkit_sheet_is(const unsigned char *sheet, int size, const unsigned char *wall, size_t len)
{
    unsigned w, h;
    graffkit_design_size(size, &w, &h);
    if (!w || len != w * h)
        return 0;
    for (unsigned y = 0; y < h / 4; y++)
        if (memcmp(sheet_at((unsigned char *)sheet, size) + y * 4096, wall + y * w * 4, w * 4))
            return 0;
    return 1;
}
