/* The state cache (loader/core/d3d/statecache.c): a device told only what changed must end up, before every draw, just
 * like one told everything; and it must be told little. */
#include <stdlib.h>
#include <string.h>

#include "test.h"
#include "d3d/statecache.h"

typedef struct State {
    DWORD render[256], sampler[8][16], stage[8][36], fvf;
    const void *texture[8], *vs, *ps, *decl;
    float vsc[256][4], psc[32][4];
} State;
static State g_host, g_want;
static unsigned g_calls;

static HRESULT STDMETHODCALLTYPE render(IDirect3DDevice9Ex *d, D3DRENDERSTATETYPE s, DWORD v)
{
    (void)d;
    g_calls++;
    g_host.render[s] = v;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE sampler(IDirect3DDevice9Ex *d, DWORD u, D3DSAMPLERSTATETYPE s, DWORD v)
{
    (void)d;
    g_calls++;
    g_host.sampler[u][s] = v;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE stage(IDirect3DDevice9Ex *d, DWORD u, D3DTEXTURESTAGESTATETYPE s, DWORD v)
{
    (void)d;
    g_calls++;
    g_host.stage[u][s] = v;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE texture(IDirect3DDevice9Ex *d, DWORD u, IDirect3DBaseTexture9 *t)
{
    (void)d;
    g_calls++;
    g_host.texture[u] = t;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE vertex_shader(IDirect3DDevice9Ex *d, IDirect3DVertexShader9 *s)
{
    (void)d;
    g_calls++;
    g_host.vs = s;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE pixel_shader(IDirect3DDevice9Ex *d, IDirect3DPixelShader9 *s)
{
    (void)d;
    g_calls++;
    g_host.ps = s;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE declaration(IDirect3DDevice9Ex *d, IDirect3DVertexDeclaration9 *v)
{
    (void)d;
    g_calls++;
    g_host.decl = v;
    g_host.fvf = 0;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE fvf(IDirect3DDevice9Ex *d, DWORD v)
{
    (void)d;
    g_calls++;
    g_host.fvf = v;
    g_host.decl = NULL;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE vertex_constants(IDirect3DDevice9Ex *d, UINT first, const float *v, UINT n)
{
    (void)d;
    g_calls++;
    memcpy(g_host.vsc[first], v, (size_t)n * 16);
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE pixel_constants(IDirect3DDevice9Ex *d, UINT first, const float *v, UINT n)
{
    (void)d;
    g_calls++;
    memcpy(g_host.psc[first], v, (size_t)n * 16);
    return S_OK;
}

static unsigned g_seed = 7;
static unsigned rnd(unsigned n)
{
    g_seed = g_seed * 1664525u + 1013904223u;
    return (g_seed >> 16) % n;
}

#define FAKE(type, n) ((type *)(size_t)((n) * 64)) /* never followed; 0 is none */

static void one_setting(IDirect3DDevice9Ex *dev)
{
    float c[8][4];
    const unsigned u = rnd(8), v = rnd(3), n = 1 + rnd(8);
    unsigned s;
    switch (rnd(10)) {
    case 0: s = rnd(256); g_want.render[s] = v; st_render(dev, (D3DRENDERSTATETYPE)s, v); break;
    case 1: s = rnd(16); g_want.sampler[u][s] = v; st_sampler(dev, u, (D3DSAMPLERSTATETYPE)s, v); break;
    case 2: s = rnd(36); g_want.stage[u][s] = v; st_stage(dev, u, (D3DTEXTURESTAGESTATETYPE)s, v); break;
    case 3: g_want.texture[u] = FAKE(void, v); st_texture(dev, u, FAKE(IDirect3DBaseTexture9, v)); break;
    case 4: g_want.vs = FAKE(void, v); st_vertex_shader(dev, FAKE(IDirect3DVertexShader9, v)); break;
    case 5: g_want.ps = FAKE(void, v); st_pixel_shader(dev, FAKE(IDirect3DPixelShader9, v)); break;
    case 6: g_want.decl = FAKE(void, v + 1); g_want.fvf = 0; st_declaration(dev, FAKE(IDirect3DVertexDeclaration9, v + 1)); break;
    case 7: g_want.fvf = v + 1; g_want.decl = NULL; st_fvf(dev, v + 1); break;
    default:
        for (unsigned i = 0; i < 32; i++)
            c[i / 4][i % 4] = (float)rnd(2);
        if (rnd(2)) {
            s = rnd(256 - n);
            memcpy(g_want.vsc[s], c, n * 16);
            st_vertex_constants(dev, s, c[0], n);
        }
        else {
            s = rnd(32 - n);
            memcpy(g_want.psc[s], c, n * 16);
            st_pixel_constants(dev, s, c[0], n);
        }
    }
}

void test_statecache(void)
{
    static IDirect3DDevice9ExVtbl vt;
    static float all[198][4];
    IDirect3DDevice9Ex dev = {&vt};
    int wrong = 0;
    vt.SetRenderState = render, vt.SetSamplerState = sampler, vt.SetTextureStageState = stage;
    vt.SetTexture = texture, vt.SetVertexShader = vertex_shader, vt.SetPixelShader = pixel_shader;
    vt.SetVertexDeclaration = declaration, vt.SetFVF = fvf;
    vt.SetVertexShaderConstantF = vertex_constants, vt.SetPixelShaderConstantF = pixel_constants;
    for (int i = 0; i < 200000; i++) {
        one_setting(&dev);
        if (rnd(5000) == 0) { /* something else draws and leaves its own state; each setting is then sent afresh */
            memset(&g_host, 0x5A, sizeof g_host);
            g_want = g_host;
            st_forget();
        }
        wrong += i % 16 == 0 && memcmp(&g_host, &g_want, sizeof g_host) != 0;
    }
    CHECK_EQ(wrong, 0);

    /* The same again costs nothing; one changed constant of many costs one call. */
    st_forget();
    st_vertex_constants(&dev, 0, all[0], 198);
    st_render(&dev, D3DRS_ZENABLE, 1);
    st_fvf(&dev, 0x112);
    g_calls = 0;
    st_vertex_constants(&dev, 0, all[0], 198);
    st_render(&dev, D3DRS_ZENABLE, 1);
    st_fvf(&dev, 0x112);
    CHECK_EQ(g_calls, 0);
    all[77][2] = 1;
    st_vertex_constants(&dev, 0, all[0], 198);
    CHECK_EQ(g_calls, 1);
    CHECK(g_host.vsc[77][2] == 1);
    st_forget();
    st_render(&dev, D3DRS_ZENABLE, 1);
    CHECK_EQ(g_calls, 2);
}
