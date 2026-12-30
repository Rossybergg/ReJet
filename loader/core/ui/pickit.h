/* The game's own menu pictures, traced from the player's disc files (docs/SUBSYSTEMS.md, "Menu pictures"). Pure: no
 * Windows or Direct3D, so tests/ covers it. */
#pragma once
#include <stddef.h>

/* The flat model at place `index` of list `list` (-1: the file is one list) in one of the game's packed files, as
 * `size` x `size` coverage (0 to 255). Its tile's border and fill are left out and the tile fills the square; a model
 * without a tile is fitted into it. Returns 0 if it isn't there or isn't such a model. */
int pickit_trace(const unsigned char *file, size_t bytes, int list, int index, unsigned char *out, int size);
