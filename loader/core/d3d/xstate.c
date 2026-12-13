#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d9.h>

#include "xstate.h"

/* Xbox D3DTOP numbering differs from PC from 13 on. */
unsigned long xbox_top(unsigned long op)
{
    static const BYTE map[27] = {
        0, D3DTOP_DISABLE, D3DTOP_SELECTARG1, D3DTOP_SELECTARG2, D3DTOP_MODULATE, D3DTOP_MODULATE2X,
        D3DTOP_MODULATE4X, D3DTOP_ADD, D3DTOP_ADDSIGNED, D3DTOP_ADDSIGNED2X, D3DTOP_SUBTRACT, D3DTOP_ADDSMOOTH,
        D3DTOP_BLENDDIFFUSEALPHA, D3DTOP_BLENDCURRENTALPHA, D3DTOP_BLENDTEXTUREALPHA, D3DTOP_BLENDFACTORALPHA,
        D3DTOP_BLENDTEXTUREALPHAPM, D3DTOP_PREMODULATE, D3DTOP_MODULATEALPHA_ADDCOLOR,
        D3DTOP_MODULATECOLOR_ADDALPHA, D3DTOP_MODULATEINVALPHA_ADDCOLOR, D3DTOP_MODULATEINVCOLOR_ADDALPHA,
        D3DTOP_DOTPRODUCT3, D3DTOP_MULTIPLYADD, D3DTOP_LERP, D3DTOP_BUMPENVMAP, D3DTOP_BUMPENVMAPLUMINANCE};
    return op < 27 && map[op] ? map[op] : D3DTOP_DISABLE;
}

unsigned long xbox_address(unsigned long mode)
{
    return mode == 5 ? D3DTADDRESS_CLAMP /* CLAMPTOEDGE */ : (mode >= 1 && mode <= 4) ? mode : D3DTADDRESS_WRAP;
}

unsigned long xbox_filter(unsigned long filter)
{
    return filter <= 3 ? filter : D3DTEXF_LINEAR; /* quincunx / gaussian cubic -> linear */
}

unsigned long xbox_texture_transform(unsigned long flags, int vertex_program)
{
    return vertex_program ? D3DTTFF_DISABLE : flags;
}
