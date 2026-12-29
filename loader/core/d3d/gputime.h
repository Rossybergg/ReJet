/* When the graphics card finishes each frame (gputime.c), for REJET_PERFLOG=1. */
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
struct IDirect3DDevice9Ex;

/* Around the present: `due` is when the frame was due and `period` and `vblank` the display's timing (QPC ticks;
 * period 0: not known). */
void gputime_before_present(struct IDirect3DDevice9Ex *dev, unsigned long frame, double due, double period,
                            double vblank);
void gputime_after_present(struct IDirect3DDevice9Ex *dev);
