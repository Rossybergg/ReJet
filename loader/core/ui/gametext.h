/* The game's 2D text, logged as it is printed (REJET_TEXTLOG, docs/TESTING.md). */
#pragma once
#include "hle.h"

extern const HlePatch g_text_patches[];
extern const unsigned g_text_patch_count;
int gametext_wanted(void);
