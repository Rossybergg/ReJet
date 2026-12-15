/* Right-stick camera (camera.c). */
#pragma once

/* Wraps the camera's per-frame finish (once, at start-up); returns 1 when it's wrapped. */
int camera_install(void);
