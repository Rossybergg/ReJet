/* ReJet's own sounds, mixed with the game's (the achievement sound). */
#pragma once
#include "sfxbank.h"

/* Play `w` once over the game's sound, at the master volume; a second call restarts it. The
 * sound's bytes must stay valid while it plays. Never touches the game's buffers or CRI ADX. */
void dsound_play_ui(const SfxWave *w);
