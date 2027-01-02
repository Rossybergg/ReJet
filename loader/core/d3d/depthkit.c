/* Depth counted from far to near (see depthkit.h). */
#include "depthkit.h"

#include "env.h"

int depth_reversed(void)
{
    static int on = -1;
    if (on < 0)
        on = env_char("REJET_REVERSEDEPTH") != '0';
    return on;
}

DWORD depth_func(DWORD func)
{
    /* D3DCMP: 1 never, 2 less, 3 equal, 4 less or equal, 5 greater, 6 not equal, 7 greater or equal, 8 always */
    static const DWORD turned[9] = {0, 1, 5, 3, 7, 2, 6, 4, 8};
    return depth_reversed() && func < 9 ? turned[func] : func;
}

float depth_value(float z) { return depth_reversed() ? 1.0f - z : z; }

float depth_bias(float bias) { return depth_reversed() ? -bias : bias; }

/* z' = w - z. In a perspective projection the distance from the camera then only reaches z' through the constant row, so
 * nothing is lost to a subtraction of two nearly equal numbers at each corner. */
void depth_projection(float m[16])
{
    if (depth_reversed())
        for (int r = 0; r < 4; r++)
            m[r * 4 + 2] = m[r * 4 + 3] - m[r * 4 + 2];
}
