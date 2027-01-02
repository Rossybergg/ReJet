/* Depth counted from far to near (loader/core/d3d/depthkit.c). */
#include <math.h>

#include "test.h"
#include "d3d/depthkit.h"

static float at(const float m[16], float d) /* the depth of a point d in front of the camera */
{
    const float z = d * m[10] + m[14], w = d * m[11] + m[15];
    return z / w;
}

static int passes(DWORD func, float a, float b)
{
    return func == 1 ? 0 : func == 2 ? a < b : func == 3 ? a == b : func == 4 ? a <= b : func == 5 ? a > b
         : func == 6 ? a != b : func == 7 ? a >= b : 1;
}

void test_depthkit(void)
{
    /* the game's projection: near 1, far 5000 */
    const float f = 5000.0f / 4999.0f;
    float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, f, 1, 0, 0, -f, 0}, usual[16], flat[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0.5f, 0, 0, 0, 0.25f, 1};
    for (int i = 0; i < 16; i++)
        usual[i] = m[i];
    CHECK(depth_reversed());
    depth_projection(m);
    CHECK(fabsf(at(m, 1) - 1) < 1e-6f);
    CHECK(fabsf(at(m, 5000)) < 1e-6f);
    for (float d = 1; d < 5000; d *= 1.7f)
        CHECK(fabsf(at(m, d) - (1 - at(usual, d))) < 1e-6f);
    /* a sign a hand's width in front of a wall 1,000 away: lost the usual way, kept this way */
    CHECK(at(usual, 1000) - at(usual, 999.97f) < 1.0f / 16777216);
    CHECK(at(m, 999.97f) > at(m, 1000));
    /* a flat projection (w = 1) too */
    depth_projection(flat);
    CHECK(fabsf(at(flat, 1) - 0.25f) < 1e-6f);
    /* each test gives the game's answer on the turned depths */
    for (DWORD c = 1; c <= 8; c++)
        for (int a = 0; a <= 4; a++)
            for (int b = 0; b <= 4; b++)
                CHECK_EQ(passes(c, a / 4.0f, b / 4.0f), passes(depth_func(c), depth_value(a / 4.0f), depth_value(b / 4.0f)));
    CHECK_EQ(depth_func(0), 0);
    CHECK(depth_value(1) == 0 && depth_value(0) == 1);
    CHECK(depth_bias(-0.5f) == 0.5f); /* nearer is still nearer */
}
