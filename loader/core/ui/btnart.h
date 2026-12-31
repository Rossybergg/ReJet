/* The game's own button pictures for the controller in use: see ui/btnart.c. Render thread only. */
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d9.h>

/* Which buttons the picture called `name` should show now: 0 = its own (any other picture, an Xbox controller, or
 * switched off). A new number means a new picture. */
unsigned btnart_want(unsigned long long name);
/* The redrawn picture, from the original's 512x512 A8R8G8B8 pixels; the caller releases it. NULL if it can't. */
IDirect3DTexture9 *btnart_texture(IDirect3DDevice9 *dev, const DWORD *original);
