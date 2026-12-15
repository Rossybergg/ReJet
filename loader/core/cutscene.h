/* Hold Start to skip a cutscene (cutscene.c). */
#pragma once

/* Wraps the cutscene player's update (once, at start-up); returns 1 when it's wrapped. */
int cutscene_install(void);

/* While a cutscene plays: how far the hold has got, 0 to 1 (for the prompt); -1 otherwise. */
float cutscene_skip_prompt(void);
