/* Based on ReJet (https://github.com/Rossybergg/ReJet). GPL-3.0 with additional terms
 * (LICENSE-ADDITIONAL-TERMS.md): keep this notice. */

/* Traces the pictures on the game's menu tiles (pickit.h). A tile is layers of flat triangles, the furthest first: a
 * black plate (its border), the fill, then the picture in black, with details cut out of it in the fill's colour. */
#include "ui/pickit.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define FINE 4 /* samples each way in a pixel */
#define MOST_CORNERS 4096
#define MOST_TRIANGLES 4096

typedef struct Corner { float x, y, z; } Corner;
typedef struct Triangle {
    Corner c[3];
    float z; /* its furthest corner */
    int black, order;
} Triangle;
typedef struct File { const unsigned char *at; size_t bytes; } File;

static unsigned u32(File f, size_t at, int *ok)
{
    unsigned v = 0;
    if (at > f.bytes || f.bytes - at < 4)
        *ok = 0;
    else
        memcpy(&v, f.at + at, 4);
    return v;
}

/* Where item `index` of the list at `at` starts, or 0. */
static size_t item(File f, size_t at, int index)
{
    int ok = 1;
    size_t entry = at + 16;
    if (index < 0 || (unsigned)index >= u32(f, at + 4, &ok))
        return 0;
    for (int i = 0; ok; i++) { /* data, next entry, size */
        const size_t data = at + u32(f, entry, &ok), next = at + u32(f, entry + 4, &ok);
        const unsigned size = u32(f, entry + 8, &ok);
        if (i == index)
            return ok && size ? data : 0;
        if (next <= entry)
            return 0;
        entry = next;
    }
    return 0;
}

static int by_depth(const void *a, const void *b) /* furthest first; the same depth in the file's order */
{
    const Triangle *p = a, *q = b;
    return p->z > q->z ? -1 : p->z < q->z ? 1 : p->order - q->order;
}

static int read_model(File f, size_t at, Triangle *t)
{
    int ok = 1, n = 0;
    const size_t base = at + 0x10;
    size_t mesh, corners, places, parts;
    unsigned count, stride, indices, nparts;
    if (!at || u32(f, at, &ok) != 0x424C444Du) /* "MDLB" */
        return 0;
    mesh = base + u32(f, at + 0x10, &ok);
    corners = base + u32(f, mesh, &ok);
    count = u32(f, mesh + 4, &ok);
    stride = u32(f, mesh + 12, &ok);
    places = base + u32(f, mesh + 16, &ok);
    indices = u32(f, mesh + 20, &ok);
    parts = base + u32(f, at + 0x80, &ok);
    nparts = u32(f, at + 0x84, &ok);
    if (!ok || !count || count > MOST_CORNERS || stride < 12 || stride > 256 || nparts > 8 || corners > f.bytes ||
        f.bytes - corners < (size_t)count * stride || places > f.bytes || f.bytes - places < (size_t)indices * 2)
        return 0;
    for (unsigned p = 0; p < nparts; p++) {
        const unsigned triangles = u32(f, parts + 32 * p, &ok), first = u32(f, parts + 32 * p + 4, &ok);
        if (!ok || first > indices || triangles > (indices - first) / 3 || triangles > (unsigned)(MOST_TRIANGLES - n))
            return 0;
        for (unsigned i = 0; i < triangles; i++, n++) {
            for (int k = 0; k < 3; k++) {
                unsigned short place;
                memcpy(&place, f.at + places + 2 * (first + 3 * i + (unsigned)k), 2);
                if (place >= count)
                    return 0;
                memcpy(&t[n].c[k], f.at + corners + (size_t)place * stride, sizeof(Corner));
                if (!isfinite(t[n].c[k].x) || !isfinite(t[n].c[k].y) || !isfinite(t[n].c[k].z))
                    return 0;
                if (!k || t[n].c[k].z > t[n].z)
                    t[n].z = t[n].c[k].z;
            }
            t[n].black = p == 0;
            t[n].order = n;
        }
    }
    return n;
}

static void fill(unsigned char *fine, int size, const float x[3], const float y[3], unsigned char v)
{
    const float top = fminf(y[0], fminf(y[1], y[2])), low = fmaxf(y[0], fmaxf(y[1], y[2]));
    int from = (int)ceilf(top - 0.5f), to = (int)ceilf(low - 0.5f);
    from = from < 0 ? 0 : from;
    to = to > size ? size : to;
    for (int r = from; r < to; r++) {
        const float at = (float)r + 0.5f;
        float l = 1e9f, right = -1e9f;
        int a, b;
        for (int i = 0; i < 3; i++) {
            const int j = (i + 1) % 3;
            if ((y[i] <= at) != (y[j] <= at)) {
                const float cross = x[i] + (x[j] - x[i]) * (at - y[i]) / (y[j] - y[i]);
                l = fminf(l, cross);
                right = fmaxf(right, cross);
            }
        }
        if (right <= l)
            continue;
        a = (int)ceilf(l - 0.5f);
        b = (int)ceilf(right - 0.5f);
        a = a < 0 ? 0 : a;
        b = b > size ? size : b;
        if (b > a)
            memset(fine + (size_t)r * (size_t)size + a, v, (size_t)(b - a));
    }
}

int pickit_trace(const unsigned char *file, size_t bytes, int list, int index, unsigned char *out, int size)
{
    const File f = {file, bytes};
    const size_t at = list < 0 ? 0 : item(f, 0, list);
    Triangle *t = malloc(MOST_TRIANGLES * sizeof *t);
    const int full = size * FINE;
    unsigned char *fine = calloc((size_t)full, (size_t)full);
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f, wide, scale_x, scale_y, plate;
    int n = 0, ok = 0;
    if (t && fine && (list < 0 || at))
        n = read_model(f, item(f, at, index), t);
    if (n) {
        for (int i = 0; i < n; i++)
            for (int k = 0; k < 3; k++) {
                x0 = fminf(x0, t[i].c[k].x), x1 = fmaxf(x1, t[i].c[k].x);
                y0 = fminf(y0, t[i].c[k].y), y1 = fmaxf(y1, t[i].c[k].y);
            }
        ok = x1 > x0 && y1 > y0;
    }
    if (ok) {
        int fills = 0;
        qsort(t, (size_t)n, sizeof *t, by_depth);
        for (int i = 0; i < n; i++)
            fills += !t[i].black;
        plate = t[0].z;
        wide = fmaxf(x1 - x0, y1 - y0);
        scale_x = (float)full / (fills ? x1 - x0 : wide); /* a tile is a square, near enough */
        scale_y = (float)full / (fills ? y1 - y0 : wide);
        for (int i = 0; i < n; i++) {
            float x[3], y[3];
            if (fills && t[i].z > plate - 0.001f)
                continue; /* the tile's own plate */
            for (int k = 0; k < 3; k++) {
                x[k] = (float)full / 2 + (t[i].c[k].x - (x0 + x1) / 2) * scale_x;
                y[k] = (float)full / 2 - (t[i].c[k].y - (y0 + y1) / 2) * scale_y;
            }
            fill(fine, full, x, y, t[i].black ? 255 : 0);
        }
        for (int y = 0; y < size; y++)
            for (int x = 0; x < size; x++) {
                unsigned sum = 0;
                for (int j = 0; j < FINE; j++)
                    for (int i = 0; i < FINE; i++)
                        sum += fine[(size_t)(y * FINE + j) * (size_t)full + (size_t)(x * FINE + i)];
                out[y * size + x] = (unsigned char)(sum / (FINE * FINE));
            }
    }
    free(fine);
    free(t);
    return ok;
}

const unsigned char *pickit_list(const unsigned char *file, size_t bytes, int list, size_t *size)
{
    const File f = {file, bytes};
    int ok = 1;
    const unsigned count = u32(f, 4, &ok);
    size_t entry = 16;
    for (int i = 0; ok && i < (int)count; i++) {
        const size_t data = u32(f, entry, &ok), next = u32(f, entry + 4, &ok);
        const unsigned n = u32(f, entry + 8, &ok);
        if (!ok)
            return NULL;
        if (i == list) {
            if (n < 16 || data > bytes || bytes - data < n)
                return NULL;
            *size = n;
            return file + data;
        }
        if (next <= entry)
            return NULL;
        entry = next;
    }
    return NULL;
}

void pickit_enlarge_picture(const unsigned *in, int pitch, int w, int h, int k, unsigned *out)
{
    float weight[16][4];
    for (int i = 0; i < k && i < 16; i++) { /* Catmull-Rom */
        const float d = ((float)i + 0.5f) / (float)k - 0.5f, t = d < 0 ? d + 1 : d;
        weight[i][0] = ((-0.5f * t + 1) * t - 0.5f) * t;
        weight[i][1] = (1.5f * t - 2.5f) * t * t + 1;
        weight[i][2] = ((-1.5f * t + 2) * t + 0.5f) * t;
        weight[i][3] = (0.5f * t - 0.5f) * t * t;
    }
    for (int y = 0; k <= 16 && y < h * k; y++)
        for (int x = 0; x < w * k; x++) {
            const int ix = x / k - (2 * (x % k) + 1 < k), iy = y / k - (2 * (y % k) + 1 < k);
            float sum[4] = {0};
            unsigned p = 0;
            for (int j = 0; j < 4; j++)
                for (int i = 0; i < 4; i++) {
                    const int a = ix + i - 1, b = iy + j - 1;
                    const unsigned c = in[(b < 0 ? 0 : b >= h ? h - 1 : b) * pitch + (a < 0 ? 0 : a >= w ? w - 1 : a)];
                    const float s = weight[x % k][i] * weight[y % k][j];
                    for (int n = 0; n < 4; n++)
                        sum[n] += (float)(c >> 8 * n & 255) * s;
                }
            for (int n = 0; n < 4; n++)
                p |= (unsigned)(sum[n] <= 0 ? 0 : sum[n] >= 255 ? 255 : sum[n] + 0.5f) << 8 * n;
            out[y * w * k + x] = p;
        }
}

const unsigned char *pickit_texture(const unsigned char *file, size_t bytes, unsigned id, int *width, int *dxt3)
{
    const File f = {file, bytes};
    int ok = 1;
    const unsigned count = u32(f, 4, &ok);
    size_t entry = 16;
    for (unsigned i = 0; ok && i < count; i++) { /* data and the next entry, from the start of the file */
        const size_t data = u32(f, entry, &ok), next = u32(f, entry + 4, &ok);
        if (ok && u32(f, data, &ok) == id && ok) {
            const unsigned w = u32(f, data + 0x14, &ok), format = u32(f, data + 0x18, &ok) & 0xFF;
            const size_t need = (size_t)w * w / (format == 5 ? 2 : 1);
            if (!ok || w < 4 || w > 4096 || (w & 3) || (format != 5 && format != 6) || bytes - data < 32 || bytes - data - 32 < need)
                return NULL;
            *width = (int)w;
            *dxt3 = format == 6;
            return file + data + 32;
        }
        if (next <= entry)
            return NULL;
        entry = next;
    }
    return NULL;
}

void pickit_enlarge(const unsigned char *in, int pitch, int w, int h, int k, unsigned char *out)
{
    for (int y = 0; y < h * k; y++)
        for (int x = 0; x < w * k; x++) {
            const float u = ((float)x + 0.5f) / (float)k - 0.5f, v = ((float)y + 0.5f) / (float)k - 0.5f;
            const int ix = (int)floorf(u), iy = (int)floorf(v);
            float sum = 0;
            for (int j = 0; j < 2; j++)
                for (int i = 0; i < 2; i++) {
                    const int a = ix + i < 0 ? 0 : ix + i >= w ? w - 1 : ix + i, b = iy + j < 0 ? 0 : iy + j >= h ? h - 1 : iy + j;
                    const float fx = u - (float)ix, fy = v - (float)iy;
                    sum += (float)in[b * pitch + a] * (i ? fx : 1 - fx) * (j ? fy : 1 - fy);
                }
            sum = (sum / 255 - 0.5f) * (float)k * 0.75f + 0.5f; /* blended edges back to about a pixel wide */
            out[y * w * k + x] = (unsigned char)(sum <= 0 ? 0 : sum >= 1 ? 255 : sum * 255 + 0.5f);
        }
}
