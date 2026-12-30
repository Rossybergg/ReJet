/* Based on ReJet (https://github.com/Rossybergg/ReJet). HUD and menu designs by the ReJet project.
 * This code is GPL-3.0 with additional terms (LICENSE-ADDITIONAL-TERMS.md): keep this notice. ReJet's artwork,
 * and its designs recreated other than through this code, are not open source (ASSETS-LICENSE.md). */

/* See softdraw.h. A pixel's share of a shape is worked out on four lines through it, exactly along each. */
#include "ui/softdraw.h"

#include <math.h>

#define LINES 4
#define MAX_POINTS 64

static void blend(unsigned long *px, unsigned long rgb, float a)
{
    unsigned long out = 0xFF000000ul;
    for (int s = 0; s < 24; s += 8) {
        const float was = (float)(*px >> s & 0xFF), to = (float)(rgb >> s & 0xFF);
        out |= (unsigned long)(was + (to - was) * a + 0.5f) << s;
    }
    *px = out;
}

static float least(float a, float b) { return a < b ? a : b; }
static float most(float a, float b) { return a > b ? a : b; }

void softdraw_shape(const SoftCanvas *to, const float *p, int n, unsigned long rgb)
{
    float top = 1e9f, bottom = -1e9f, left = 1e9f, right = -1e9f;
    int x_first, x_last;
    if (n < 3 || n > MAX_POINTS)
        return;
    for (int i = 0; i < n; i++) {
        left = least(left, p[2 * i]), right = most(right, p[2 * i]);
        top = least(top, p[2 * i + 1]), bottom = most(bottom, p[2 * i + 1]);
    }
    if (right <= 0 || bottom <= 0 || left >= (float)to->w || top >= (float)to->h)
        return;
    x_first = (int)most(left, 0), x_last = (int)least(ceilf(right), (float)to->w) - 1;
    for (int y = (int)most(top, 0); y < to->h && (float)y < bottom; y++) {
        float cross[LINES][MAX_POINTS];
        int count[LINES] = {0};
        for (int k = 0; k < LINES; k++) {
            const float at = (float)y + ((float)k + 0.5f) / LINES;
            for (int i = 0; i < n; i++) {
                const float *a = p + 2 * i, *b = p + 2 * ((i + 1) % n);
                float x;
                int j;
                if ((a[1] <= at) == (b[1] <= at))
                    continue;
                x = a[0] + (at - a[1]) * (b[0] - a[0]) / (b[1] - a[1]);
                for (j = count[k]++; j > 0 && cross[k][j - 1] > x; j--)
                    cross[k][j] = cross[k][j - 1];
                cross[k][j] = x;
            }
        }
        for (int x = x_first; x <= x_last; x++) {
            float a = 0;
            for (int k = 0; k < LINES; k++)
                for (int i = 0; i + 1 < count[k]; i += 2)
                    a += most(0, least(cross[k][i + 1], (float)x + 1) - most(cross[k][i], (float)x)) / LINES;
            if (a > 0.002f)
                blend(to->px + (long)y * to->w + x, rgb, least(a, 1));
        }
    }
}

void softdraw_box(const SoftCanvas *to, float x0, float y0, float x1, float y1, unsigned long rgb)
{
    const int l = (int)most(ceilf(x0), 0), t = (int)most(ceilf(y0), 0), r = (int)least(floorf(x1), (float)to->w), b = (int)least(floorf(y1), (float)to->h);
    if (r - l < 8 || b - t < 8) {
        const float p[8] = {x0, y0, x1, y0, x1, y1, x0, y1};
        softdraw_shape(to, p, 4, rgb);
        return;
    }
    for (int y = t; y < b; y++) /* its whole pixels at once, then its edges */
        for (int x = l; x < r; x++)
            to->px[(long)y * to->w + x] = 0xFF000000ul | rgb;
    {
        const float up[8] = {x0, y0, x1, y0, x1, (float)t, x0, (float)t}, down[8] = {x0, (float)b, x1, (float)b, x1, y1, x0, y1};
        const float before[8] = {x0, (float)t, (float)l, (float)t, (float)l, (float)b, x0, (float)b};
        const float after[8] = {(float)r, (float)t, x1, (float)t, x1, (float)b, (float)r, (float)b};
        softdraw_shape(to, up, 4, rgb), softdraw_shape(to, down, 4, rgb);
        softdraw_shape(to, before, 4, rgb), softdraw_shape(to, after, 4, rgb);
    }
}

void softdraw_disc(const SoftCanvas *to, float x, float y, float r, unsigned long rgb)
{
    float p[2 * 48];
    for (int i = 0; i < 48; i++) {
        p[2 * i] = x + r * cosf(6.2831853f * (float)i / 48);
        p[2 * i + 1] = y + r * sinf(6.2831853f * (float)i / 48);
    }
    softdraw_shape(to, p, 48, rgb);
}

void softdraw_line(const SoftCanvas *to, float x0, float y0, float x1, float y1, float w, unsigned long rgb)
{
    const float d = sqrtf((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0)) + 1e-6f;
    const float nx = (y1 - y0) / d * w / 2, ny = (x0 - x1) / d * w / 2;
    const float p[8] = {x0 + nx, y0 + ny, x1 + nx, y1 + ny, x1 - nx, y1 - ny, x0 - nx, y0 - ny};
    softdraw_shape(to, p, 4, rgb);
}

void softdraw_turn(float *p, int n, float degrees, float cx, float cy)
{
    const float a = degrees * 3.14159265f / 180, co = cosf(a), si = sinf(a);
    for (int i = 0; i < n; i++) {
        const float dx = p[2 * i] - cx, dy = p[2 * i + 1] - cy;
        p[2 * i] = cx + dx * co + dy * si;
        p[2 * i + 1] = cy - dx * si + dy * co;
    }
}

void softdraw_picture(const SoftCanvas *to, const unsigned long *src, int sw, int sh, float u0, float u1, float x, float y,
                      float w, float h, float degrees, float cx, float cy, unsigned long rgb)
{
    enum { N = 5 }; /* points across a pixel */
    const float a = degrees * 3.14159265f / 180, co = cosf(a), si = sinf(a);
    float corner[8] = {x, y, x + w, y, x + w, y + h, x, y + h};
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    if (!src || w <= 0 || h <= 0)
        return;
    softdraw_turn(corner, 4, degrees, cx, cy);
    for (int i = 0; i < 4; i++) {
        x0 = least(x0, corner[2 * i]), x1 = most(x1, corner[2 * i]);
        y0 = least(y0, corner[2 * i + 1]), y1 = most(y1, corner[2 * i + 1]);
    }
    for (int j = (int)most(floorf(y0), 0); j < to->h && (float)j < y1; j++)
        for (int i = (int)most(floorf(x0), 0); i < to->w && (float)i < x1; i++) {
            unsigned sum = 0;
            for (int s = 0; s < N * N; s++) { /* back to where each point is in the picture */
                const float dx = (float)i + ((float)(s % N) + 0.5f) / N - cx, dy = (float)j + ((float)(s / N) + 0.5f) / N - cy;
                const float u = (cx + dx * co - dy * si - x) / w, v = (cy + dx * si + dy * co - y) / h;
                int px, py;
                if (u < 0 || v < 0 || u >= 1 || v >= 1)
                    continue;
                px = (int)((u0 + u * (u1 - u0)) * (float)sw), py = (int)(v * (float)sh);
                if (px < sw && py < sh)
                    sum += src[(long)py * sw + px] >> 24;
            }
            if (sum)
                blend(to->px + (long)j * to->w + i, rgb, (float)sum / (255.0f * N * N));
        }
}
