/* What Direct3D was last told, so that a draw only sends what changed. The game sets up each of its 500 to 800 draws a
 * frame from scratch, about 90 settings each, nearly all as they already were, and Direct3D takes a lock for every
 * call: over a third of a frame's work (2027-01-02). Render thread only.
 *
 * Every setting below must go through here, or be followed by st_forget. A texture or shader that is set can't be
 * replaced by another at the same address: the device holds a reference to it. */
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d9.h>

void st_render(IDirect3DDevice9Ex *dev, D3DRENDERSTATETYPE s, DWORD v);
void st_sampler(IDirect3DDevice9Ex *dev, DWORD unit, D3DSAMPLERSTATETYPE s, DWORD v);
void st_stage(IDirect3DDevice9Ex *dev, DWORD stage, D3DTEXTURESTAGESTATETYPE s, DWORD v);
void st_texture(IDirect3DDevice9Ex *dev, DWORD unit, IDirect3DBaseTexture9 *t);
void st_vertex_shader(IDirect3DDevice9Ex *dev, IDirect3DVertexShader9 *vs);
void st_pixel_shader(IDirect3DDevice9Ex *dev, IDirect3DPixelShader9 *ps);
/* A declaration and an FVF replace each other. */
void st_declaration(IDirect3DDevice9Ex *dev, IDirect3DVertexDeclaration9 *decl);
void st_fvf(IDirect3DDevice9Ex *dev, DWORD fvf);
/* Shader constants: only from the first that changed to the last. */
void st_vertex_constants(IDirect3DDevice9Ex *dev, UINT first, const float *v, UINT count);
void st_pixel_constants(IDirect3DDevice9Ex *dev, UINT first, const float *v, UINT count);

/* Something else may have changed the device's state (ReJet's own drawing, a reset): send everything once more. */
void st_forget(void);
