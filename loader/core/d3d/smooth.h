/* High frame rate mode (Graphics, off by default; docs/HIGH_FRAME_RATE.md): a picture halfway between two of the game's
 * frames, drawn by going over the last frame's Direct3D calls again with every position between its two. */
#pragma once
#include <d3d9.h>

/* Starts or stops writing the device's calls down. Only for a new device, or one just reset with the state blocks made
 * before let go of: it has to know all that the device has. */
void smooth_set(IDirect3DDevice9Ex *dev, int on);
int smooth_is_set(void);
void smooth_lost(void);        /* before a reset */
void smooth_frame_begin(void); /* from here on, what's drawn is a frame */
void smooth_drop(void);        /* this frame isn't for going over (the menu opened) */
/* The frame is finished, in `bb`. Returns 1 with the halfway picture in it, and the frame itself put by. `late`: there's
 * no time for one, but the next can go by this frame. */
int smooth_halfway(IDirect3DSurface9 *bb, int late);
void smooth_whole(IDirect3DSurface9 *bb); /* puts the frame itself back */
