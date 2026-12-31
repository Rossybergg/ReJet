/* ReJet Radio: the player's own songs in place of the game's, and what is playing for the "now playing" pop-up.
 *
 * The game's own song keeps running, unheard, and the player's is mixed at its volume: so the game still fades it, turns
 * it down under the DJ and stops it as it always has. The station carries on from one area to the next, and holds its
 * place while the game plays no music. The songs are in ReJet's `music` folder (subfolders too). */
#pragma once

/* Is the radio on, with a song ready to be heard? Then the mixer leaves out the game's (dsound.c). */
int radio_on_air(void);
/* Mix `frames` of 48 kHz stereo into `out`, from one level to the other. The mixer's thread only; never waits. */
void radio_mix(float *out, unsigned frames, float from, float to);

typedef struct RadioNow {
    unsigned long seq; /* another number for every song that starts; 0: nothing has yet */
    int own;           /* 1: one of the player's, 0: the game's */
    char title[96], artist[96];
} RadioNow;
/* What is playing. Once a frame, on the game's thread. */
void radio_now(RadioNow *out);

void radio_changed(void); /* the settings did: starts the player the first time it's on */
void radio_next(void);
int radio_songs(void); /* how many songs it found, -1 before it has looked */
const char *radio_folder_label(void);
int radio_open_folder(void);
