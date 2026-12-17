/* Decals on walls (d3d.c), kept free of the game so it can be tested. JSRF draws a building in several passes, one
 * per texture (and some details as models of their own), and some passes are windows, signs and panels lying on a
 * wall: on its plane exactly (some wound the other way), or a fraction of a unit in front (bug captures, 2026-12-16).
 * With the game's 24-bit depth the two surfaces tie, and as the camera moves rounding picks one or the other: distant
 * windows shimmer. This finds such passes so ReJet can pull the one on top a hair towards the camera (behind Display >
 * Graphics > Steady wall details).
 *
 * A pass is a draw of one vertex buffer with one index range. When a pass is learned, its triangles (in world space)
 * are compared with those of the passes already learned: two passes are partners when a triangle of one lies on a
 * triangle of the other (the same plane either way round, within DECAL_GAP, overlapping). */
#pragma once

#define DECAL_GAP 0.5f    /* model units: the furthest a decal sits in front of its wall (0.2 seen) */
#define DECAL_MAX_LAYER 4 /* layers counted: a sign on a window on a wall is 2 */

typedef struct DecalKit DecalKit;

DecalKit *decal_new(void);
void decal_free(DecalKit *k);

/* The layer of this draw in this frame: 0 = leave it, n = pull it forward n steps. A pass lying exactly on a partner
 * is over it when the partner was drawn earlier this frame (the depth test's tie rule); one a little in front or
 * behind is over it when it is the nearer to the camera, whatever the order (pulling the farther one forward would
 * make them tie). prim is the Xbox's: 5 triangle list, 6 strip, 8 quad list (others give 0). idx may be NULL
 * (vertices in order). Positions are the first three floats of each vertex; world is the draw's world matrix (16
 * floats, D3D's row-vector layout; NULL = none) and camera the camera's world position (NULL: order only). A pass is
 * learned the second frame it is drawn, and one that moves is never pulled. frame must change each frame. */
int decal_layer(DecalKit *k, unsigned frame, const float *world, const float *camera, const unsigned char *verts,
                unsigned stride, const unsigned short *idx, unsigned count, unsigned prim);

/* Learns the passes waiting (new ones are learned a little at a time, so entering an area doesn't stutter), up to
 * about budget triangle comparisons. Call once a frame; until a pass is learned its layer is 0. */
void decal_learn(DecalKit *k, unsigned budget);

/* Statistics for the log: passes and triangles known, and partner pairs found. */
void decal_stats(const DecalKit *k, unsigned *passes, unsigned *tris, unsigned *pairs);
