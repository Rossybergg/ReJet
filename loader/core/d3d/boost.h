/* Boost trails off (d3d.c): the boost's small render target is drawn through its big one. */
#pragma once

/* Only while a boost is on: other 128x128 targets, such as the graffiti editor's canvas at sizes
 * below L, are the game's own and drawn as it asks. */
int boost_small_target(int boost_trails, int boosting, unsigned w, unsigned h);
