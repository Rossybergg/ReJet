/* What the renderer (d3d.c) offers the rest of the loader. */
#pragma once
#include <stdio.h>

struct IDirect3DDevice9Ex;

unsigned long d3d_frame(void);
struct IDirect3DDevice9Ex *d3d_device(void); /* NULL before the device exists */
/* The game is drawing its boost composite: a boost is on. */
int d3d_boosting(void);
/* 1 while the game draws split screen (a viewport narrower than the screen in the last frames). */
int d3d_split_screen(void);
/* End of a bug capture: the render targets into dir, the device's summary into info (may be NULL). */
void d3d_capture_details(const char *dir, FILE *info);
