/* NV2A vertex program translation (loader/core/d3d/vsh.c). The programs here are built from
 * their fields, not taken from the game. */
#include <string.h>

#include "test.h"
#include "d3d/vsh.h"

/* One 128-bit instruction (dword 0 unused). Sources: mux 1 = temporary (12 = oPos), 2 = input,
 * 3 = constant; swizzle 0x1B = xyzw. */
typedef struct Src {
    unsigned mux, reg;
} Src;

static void put(DWORD w[4], unsigned mac, Src a, Src b, Src c, unsigned cidx, unsigned v, unsigned out_mask,
                int final)
{
    unsigned creg = c.reg;
    w[0] = 0;
    w[1] = (mac << 21) | (cidx << 13) | (v << 9) | 0x1Bu;
    w[2] = (a.reg << 28) | (a.mux << 26) | (0x1Bu << 17) | (b.reg << 13) | (b.mux << 11) | (0x1Bu << 2) | (creg >> 2);
    w[3] = ((creg & 3u) << 30) | (c.mux << 28) | (out_mask << 12) | (1u << 11) /* output register */ |
           (0u << 3) /* oPos */ | (final ? 1u : 0u);
}

static int translate(int with_epilogue, char *hlsl, size_t cap)
{
    static const Src NONE = {0, 0}, OPOS = {1, 12}, V0 = {2, 0}, CREG = {3, 0}, R1 = {1, 1};
    DWORD prog[1 + 4 * 3];
    unsigned n = with_epilogue ? 3 : 1;
    prog[0] = n << 16;
    put(prog + 1, 1, V0, NONE, NONE, 0, 0, 0xF, !with_epilogue);                 /* mov oPos, v0 */
    if (with_epilogue) {
        put(prog + 5, 2, OPOS, CREG, NONE, 96 - 38, 0, 0xE, 0);                 /* mul oPos.xyz, oPos, c-38 */
        put(prog + 9, 4, OPOS, R1, CREG, 96 - 37, 0, 0xE, 1);              /* mad oPos.xyz, oPos, r1, c-37 */
    }
    {
        static const DWORD decl[] = {0x20000000, 0x40320000, 0xFFFFFFFF}; /* v0: float3 */
        return vsh_to_hlsl(prog, decl, hlsl, cap);
    }
}

/* Issue 3: the Garage icons' picture is under 2 depth steps in front of its tile. Programs with
 * the XDK screen-space epilogue now hand D3D9 the clip-space depth (one divide, by the GPU)
 * instead of dividing in the shader and multiplying back, which rounded twice and flipped
 * whole icons. Programs without the epilogue (2D, screen pixels) keep their depth as given. */
static void xdk_depth_one_divide(void)
{
    static char hlsl[16 * 1024];
    CHECK(translate(1, hlsl, sizeof hlsl));
    CHECK(strstr(hlsl, "clip = opos;") != NULL);
    CHECK(strstr(hlsl, "clip.z * c[58].z + c[59].z * w") != NULL);
    CHECK(strstr(hlsl, "opos.z * w") == NULL);
    CHECK(translate(0, hlsl, sizeof hlsl));
    CHECK(strstr(hlsl, "clip = opos;") == NULL);
    CHECK(strstr(hlsl, "opos.z * w") != NULL);
}

/* The characters' shadow volumes (vertex program 31) write position only and draw with the alpha test on.
 * NV2A leaves unwritten colours at (0, 0, 0, 1); with alpha 0 every pixel failed the alpha test, the
 * volumes never reached the stencil, and the player had no ground shadow. */
static void unwritten_colours_have_alpha_1(void)
{
    static char hlsl[16 * 1024];
    CHECK(translate(1, hlsl, sizeof hlsl));
    CHECK(strstr(hlsl, "od0 = float4(0, 0, 0, 1)") != NULL);
    CHECK(strstr(hlsl, "od1 = float4(0, 0, 0, 1)") != NULL);
    CHECK(strstr(hlsl, "od0 = 0") == NULL);
}

void test_vsh(void)
{
    xdk_depth_one_divide();
    unwritten_colours_have_alpha_1();
}
