/* The setup window's shapes and pictures (loader/core/ui/softdraw.c). */
#include <string.h>

#include "test.h"
#include "ui/softdraw.h"

enum { W = 40, H = 30 };
static unsigned long g_px[W * H];
static const SoftCanvas TO = {g_px, W, H};

static int white(int x, int y) { return (int)(g_px[y * W + x] & 0xFF); }

/* How much of the canvas is covered, in pixels. */
static double covered(void)
{
    double sum = 0;
    for (int i = 0; i < W * H; i++)
        sum += (double)(g_px[i] & 0xFF) / 255;
    return sum;
}

static int near_to(double a, double b, double by) { return a - b < by && b - a < by; }

void test_softdraw(void)
{
    static unsigned long pic[8 * 4]; /* its left half solid */
    float lean[8] = {10, 10, 30, 10, 30, 20, 10, 20};
    memset(g_px, 0, sizeof g_px);
    softdraw_box(&TO, 4.5f, 3, 24.5f, 15.25f, 0xFFFFFF); /* parts of pixels at its edges */
    CHECK(white(10, 5) == 255 && white(3, 5) == 0 && white(25, 5) == 0);
    CHECK(near_to(white(4, 5), 128, 2) && near_to(white(24, 5), 128, 2) && near_to(white(10, 15), 64, 2));
    CHECK(near_to(covered(), 20 * 12.25, 0.5));

    memset(g_px, 0, sizeof g_px);
    softdraw_box(&TO, -50, -50, 500, 500, 0xFFFFFF); /* past every edge */
    softdraw_disc(&TO, -100, 5, 3, 0);
    CHECK(near_to(covered(), W * H, 0.01));

    memset(g_px, 0, sizeof g_px);
    softdraw_turn(lean, 4, 7, 20, 15);
    CHECK(lean[3] < lean[1]); /* the right side up */
    softdraw_shape(&TO, lean, 4, 0xFFFFFF); /* turning keeps its size */
    CHECK(near_to(covered(), 200, 1.5));

    memset(g_px, 0, sizeof g_px);
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++)
            pic[y * 8 + x] = 0xFF000000ul;
    softdraw_picture(&TO, pic, 8, 4, 0, 1, 4, 4, 16, 8, 0, 0, 0, 0xFFFFFF);
    CHECK(white(5, 5) == 255 && white(13, 5) == 0 && near_to(covered(), 64, 0.5));
    memset(g_px, 0, sizeof g_px);
    softdraw_picture(&TO, pic, 8, 4, 0.5f, 1, 4, 4, 16, 8, 0, 0, 0, 0xFFFFFF); /* only the empty half */
    CHECK(covered() == 0);
}
