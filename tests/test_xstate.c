/* Xbox texture-stage state mapped for Direct3D 9 (loader/core/d3d/xstate.c). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d9.h>

#include "test.h"
#include "d3d/xstate.h"

void test_xstate(void)
{
    CHECK(xbox_top(4) == D3DTOP_MODULATE);
    CHECK(xbox_top(13) == D3DTOP_BLENDCURRENTALPHA); /* where the numbering parts from PC's */
    CHECK(xbox_top(99) == D3DTOP_DISABLE);
    CHECK(xbox_address(5) == D3DTADDRESS_CLAMP);
    CHECK(xbox_address(1) == D3DTADDRESS_WRAP);
    CHECK(xbox_filter(5) == D3DTEXF_LINEAR);
    /* The graffiti editor's stamp preview picks its stamp from a sheet with a texture matrix in a
     * fixed-function draw: always the first stamp while transforms were off for every draw (2026-12-13). */
    CHECK(xbox_texture_transform(D3DTTFF_COUNT2, 0) == D3DTTFF_COUNT2);
    CHECK(xbox_texture_transform(D3DTTFF_COUNT2, 1) == D3DTTFF_DISABLE);
}
