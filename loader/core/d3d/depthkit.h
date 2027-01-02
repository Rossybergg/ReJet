/* Depth counted from far to near (docs/SHIMMER.md): a distant point's depth, near 1 the usual way, is near 0 here, where
 * floats are finest. Windows and signs lying on a wall then keep the same place in front of it, at any distance,
 * instead of rounding to the wall's own depth and flickering. Everything that writes or tests depth goes through these. */
#ifndef REJET_DEPTHKIT_H
#define REJET_DEPTHKIT_H

#include <windows.h>

int depth_reversed(void);           /* REJET_REVERSEDEPTH=0: the usual way round (for comparing) */
DWORD depth_func(DWORD func);       /* the D3DCMP to send for the game's */
float depth_value(float z);         /* a depth, or a clear value */
float depth_bias(float bias);
void depth_projection(float m[16]); /* a projection matrix, rows first */

#endif
