/* Xbox texture-stage state values as Direct3D 9 takes them. */
#pragma once

unsigned long xbox_top(unsigned long op);
unsigned long xbox_address(unsigned long mode);
unsigned long xbox_filter(unsigned long filter);
/* D3DTSS_TEXTURETRANSFORMFLAGS: the game's for fixed-function draws; vertex programs transform
 * their own texture coordinates. */
unsigned long xbox_texture_transform(unsigned long flags, int vertex_program);
