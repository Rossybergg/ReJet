/* The game's own menu pictures, traced from the player's disc files (docs/SUBSYSTEMS.md, "Menu pictures"). Pure: no
 * Windows or Direct3D, so tests/ covers it. */
#pragma once
#include <stddef.h>

/* The flat model at place `index` of list `list` (-1: the file is one list) in one of the game's packed files, as
 * `size` x `size` coverage (0 to 255). Its tile's border and fill are left out and the tile fills the square; a model
 * without a tile is fitted into it. Returns 0 if it isn't there or isn't such a model. */
int pickit_trace(const unsigned char *file, size_t bytes, int list, int index, unsigned char *out, int size);

/* The square texture numbered `id` in a packed file of them: returns its DXT data (level 0, whole), its width in *width and
 * whether it's DXT3 (else DXT1) in *dxt3. NULL if it isn't there. */
const unsigned char *pickit_texture(const unsigned char *file, size_t bytes, unsigned id, int *width, int *dxt3);

/* List `list` of a packed file of lists, as a packed file of its own of *size bytes; NULL if it isn't there. */
const unsigned char *pickit_list(const unsigned char *file, size_t bytes, int list, size_t *size);

/* A w x h piece of a picture (32-bit, `pitch` pixels a row) made `k` times larger into `out`, smoothly. */
void pickit_enlarge_picture(const unsigned *in, int pitch, int w, int h, int k, unsigned *out);

/* A w x h piece of coverage (`pitch` bytes a row) made `k` times larger into `out`, with its edges kept sharp. */
void pickit_enlarge(const unsigned char *in, int pitch, int w, int h, int k, unsigned char *out);
