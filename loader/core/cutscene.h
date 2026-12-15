/* Hold Start to skip an area's fly-over (cutscene.c). */
#pragma once

/* Wraps the fly-over's update (once, at start-up); returns 1 when it's wrapped. */
int cutscene_install(void);

/* While a fly-over is on: how far the hold has got, 0 to 1 (for the prompt); -1 otherwise. */
float cutscene_skip_prompt(void);
