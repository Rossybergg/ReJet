/* What Direct3D was last told (see statecache.h). */
#include <string.h>

#include "env.h"
#include "statecache.h"

#define UNITS 8
#define RENDER_STATES 256
#define SAMPLER_STATES 16
#define STAGE_STATES 36
#define VS_CONSTANTS 256
#define PS_CONSTANTS 32

/* A value counts only if its mark is the current one, so forgetting everything is one step. */
typedef struct Dword { DWORD v; unsigned mark; } Dword;
typedef struct Pointer { const void *p; unsigned mark; } Pointer;
typedef struct Constant { float v[4]; unsigned mark; } Constant;

static unsigned g_mark = 1;
static Dword g_render[RENDER_STATES], g_sampler[UNITS][SAMPLER_STATES], g_stage[UNITS][STAGE_STATES], g_fvf;
static Pointer g_texture[UNITS], g_vs, g_ps, g_decl;
static Constant g_vsc[VS_CONSTANTS], g_psc[PS_CONSTANTS];

void st_forget(void)
{
    if (!++g_mark)
        g_mark = 1;
}

/* REJET_ALLSTATES=1: send everything, as before 0.13 (for comparing). */
static int send_all(void)
{
    static int all = -1;
    if (all < 0)
        all = env_flag("REJET_ALLSTATES");
    return all;
}

/* Nonzero if it is already so; if not, it is now. */
static int same(Dword *d, DWORD v)
{
    if (d->v == v && d->mark == g_mark && !send_all())
        return 1;
    d->v = v;
    d->mark = g_mark;
    return 0;
}

static int same_pointer(Pointer *d, const void *p)
{
    if (d->p == p && d->mark == g_mark && !send_all())
        return 1;
    d->p = p;
    d->mark = g_mark;
    return 0;
}

void st_render(IDirect3DDevice9Ex *dev, D3DRENDERSTATETYPE s, DWORD v)
{
    if ((unsigned)s >= RENDER_STATES || !same(&g_render[s], v))
        IDirect3DDevice9Ex_SetRenderState(dev, s, v);
}

void st_sampler(IDirect3DDevice9Ex *dev, DWORD unit, D3DSAMPLERSTATETYPE s, DWORD v)
{
    if (unit >= UNITS || (unsigned)s >= SAMPLER_STATES || !same(&g_sampler[unit][s], v))
        IDirect3DDevice9Ex_SetSamplerState(dev, unit, s, v);
}

void st_stage(IDirect3DDevice9Ex *dev, DWORD stage, D3DTEXTURESTAGESTATETYPE s, DWORD v)
{
    if (stage >= UNITS || (unsigned)s >= STAGE_STATES || !same(&g_stage[stage][s], v))
        IDirect3DDevice9Ex_SetTextureStageState(dev, stage, s, v);
}

void st_texture(IDirect3DDevice9Ex *dev, DWORD unit, IDirect3DBaseTexture9 *t)
{
    if (unit >= UNITS || !same_pointer(&g_texture[unit], t))
        IDirect3DDevice9Ex_SetTexture(dev, unit, t);
}

void st_vertex_shader(IDirect3DDevice9Ex *dev, IDirect3DVertexShader9 *vs)
{
    if (!same_pointer(&g_vs, vs))
        IDirect3DDevice9Ex_SetVertexShader(dev, vs);
}

void st_pixel_shader(IDirect3DDevice9Ex *dev, IDirect3DPixelShader9 *ps)
{
    if (!same_pointer(&g_ps, ps))
        IDirect3DDevice9Ex_SetPixelShader(dev, ps);
}

void st_declaration(IDirect3DDevice9Ex *dev, IDirect3DVertexDeclaration9 *decl)
{
    if (same_pointer(&g_decl, decl))
        return;
    g_fvf.mark = g_mark - 1;
    IDirect3DDevice9Ex_SetVertexDeclaration(dev, decl);
}

void st_fvf(IDirect3DDevice9Ex *dev, DWORD fvf)
{
    if (same(&g_fvf, fvf))
        return;
    g_decl.mark = g_mark - 1;
    IDirect3DDevice9Ex_SetFVF(dev, fvf);
}

/* Takes note of the new values; returns how many to send from *from on. */
static UINT changed(Constant *c, const float *v, UINT count, UINT *from)
{
    UINT first = count, last = 0;
    for (UINT i = 0; i < count; i++)
        if (c[i].mark != g_mark || memcmp(c[i].v, v + i * 4, sizeof c[i].v)) {
            memcpy(c[i].v, v + i * 4, sizeof c[i].v);
            c[i].mark = g_mark;
            first = i < first ? i : first;
            last = i;
        }
    if (send_all())
        first = 0, last = count - 1;
    *from = first;
    return first < count ? last - first + 1 : 0;
}

void st_vertex_constants(IDirect3DDevice9Ex *dev, UINT first, const float *v, UINT count)
{
    UINT from = 0, n = count;
    if (first + count <= VS_CONSTANTS)
        n = changed(g_vsc + first, v, count, &from);
    if (n)
        IDirect3DDevice9Ex_SetVertexShaderConstantF(dev, first + from, v + from * 4, n);
}

void st_pixel_constants(IDirect3DDevice9Ex *dev, UINT first, const float *v, UINT count)
{
    UINT from = 0, n = count;
    if (first + count <= PS_CONSTANTS)
        n = changed(g_psc + first, v, count, &from);
    if (n)
        IDirect3DDevice9Ex_SetPixelShaderConstantF(dev, first + from, v + from * 4, n);
}
