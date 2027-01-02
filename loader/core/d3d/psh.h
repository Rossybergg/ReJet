/* Xbox register-combiner pixel shaders -> HLSL (see psh.c). */
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d9.h>

/* `bound`: 2 bits per texture stage describing what is bound there (variants are compiled per value). */
#define PSH_BOUND_2D 0u
#define PSH_BOUND_CUBE 1u
#define PSH_BOUND_DEPTH 2u
#define PSH_BOUND_VOLUME 3u
#define PSH_CONSTANTS 19 /* the 18 live constants, then the bump matrix (PSH_C_BUMP) */
#define PSH_C_BUMP 18    /* stage 1's BUMPENVMAT 00, 01, 10, 11 */
/* Stage k's coordinates come from the fixed-function vertex stages with no projection asked for: they have no q to
 * divide by (Direct3D 9 doesn't fill it in, and dividing by it read the water's picture at its smallest level). */
#define PSH_NO_Q(k) (0x20000u << (k))
#define PSH_DEBUG 0x100u /* apply REJET_PSOUT */
int psh_to_hlsl(const DWORD *def, unsigned bound, char *hlsl, size_t cap);
/* Whether psh_to_hlsl translates a stage's texture mode; one it doesn't is read as black. */
int psh_mode_known(unsigned mode, unsigned stage);
/* The bump matrix as the shader takes it, from a stage's Xbox texture states (22 on: 00, 01, 11, 10). */
void psh_bump_matrix(const DWORD state[32], float out[4]);
IDirect3DPixelShader9 *psh_compile(IDirect3DDevice9 *dev, const DWORD *def, unsigned bound, unsigned index);
void psh_constants(const DWORD *def, const float user[16][4], float out[18][4]);
/* As on the Xbox: SetPixelShader loads the definition's own constants (psh_constants with
 * user NULL), then SetPixelShaderConstant(reg) overwrites only the stages whose C0/C1 (or
 * final combiner) mapping names reg. */
void psh_set_constant(const DWORD *def, unsigned reg, const float value[4], float live[18][4]);
