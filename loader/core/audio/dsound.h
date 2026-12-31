/* ReJet's own sounds, mixed with the game's (the achievement sound). */
#pragma once
#include "sfxbank.h"

/* Play `w` once over the game's sound, at the master volume; a second call restarts it. The
 * sound's bytes must stay valid while it plays. Never touches the game's buffers or CRI ADX. */
void dsound_play_ui(const SfxWave *w);

/* How long the longest-neglected CRI ADX buffer has played without new sound written to it, in ms (0: none
 * playing). They hold about 0.4 s, so past that the same bit of music repeats. */
unsigned dsound_music_unfed_ms(void);

/* CRI ADX's players and their files (adx_lock.c): the buffers made on this thread between begin and end are `player`'s,
 * and `path` is what it starts. The mixer leaves the game's songs out while ReJet Radio is on the air (radio.c). */
void dsound_adx_begin(void);
void dsound_adx_end(void *player);
void dsound_adx_start(void *player, const char *path);

/* The game's song being heard, or standing in for one of the player's (*replaced). 0: none. */
int dsound_song_now(char *path, unsigned cap, double *seconds, int *replaced);
