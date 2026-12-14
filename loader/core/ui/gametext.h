/* The game's 2D text, logged as it is printed (REJET_TEXTLOG, docs/TESTING.md). */
#pragma once
#include "hle.h"

extern const HlePatch g_text_patches[];
extern const unsigned g_text_patch_count;
int gametext_wanted(void);
/* Turns the text log on or off. The first time on, the game's two printers are replaced by ReJet's, which log and
 * then print: with `patch` at start (hle_apply), or live (NULL: hle_patch_live, from the menu). Returns the patches
 * made. */
int gametext_set_logging(int on, unsigned (*patch)(const HlePatch *, unsigned));
int gametext_logging(void);
