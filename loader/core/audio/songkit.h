/* The radio's pure parts: which of the game's songs the player's own replace, song names, tags, WAV files, and
 * resampling (tests/test_songkit.c). The player itself is radio.c. */
#pragma once
#include <stddef.h>

#define SONG_TEXT 96 /* a title's or artist's bytes, Latin-1: what ReJet's font has */

typedef struct SongName {
    char title[SONG_TEXT], artist[SONG_TEXT]; /* "" when not known */
} SongName;

/* Does a file the game starts (its Xbox path) give way to the player's songs? The songs and the areas' long sets do; the
 * title, jingles, the DJ, the ending and everything that isn't music stay. */
int songkit_replaced(const char *path);
/* What one of the game's recordings is, by its folder, for the volumes in the menu: its music, the sound of a place
 * (an effect), or speech (anything else: the DJ, calls and scenes). */
typedef enum SoundKind { SOUND_SPEECH, SOUND_MUSIC, SOUND_EFFECT } SoundKind;
SoundKind songkit_kind(const char *path);

/* Can this be one of the player's songs, by its ending? */
int songkit_is_audio(const wchar_t *file);

/* From a file's name: "Artist - Title.mp3", or only a title; a track number in front is dropped. */
void songkit_name_from_file(const wchar_t *file, SongName *out);

/* From its tags (ID3v2, FLAC's, a WAV's INFO), given the file's first bytes. Fills in only what it finds; returns 1 if
 * there was a title. */
int songkit_name_from_tags(const unsigned char *p, size_t n, SongName *out);

/* The game's own names have "$n" for a new line and are in capitals: "GRACE & GLORY $n(B.B.Rights Mix)". */
void songkit_game_text(const char *in, char *out, size_t cap);

/* The song playing `seconds` into one of the game's files, as its position in the game's list of songs (0 to 29,
 * SONGS_IN_GAME), or -1. *start: when it began, in seconds. Long sets loop: the time is from the set's start. */
#define SONGS_IN_GAME 30
int songkit_playing(const char *path, double seconds, double *start);

typedef struct SongWav {
    unsigned channels, rate, bits, align;
    int is_float;
    unsigned data; /* where the sound starts */
    unsigned long long bytes;
} SongWav;
/* A WAV's header, from the file's first bytes. 0: not one ReJet plays (PCM of 8 to 32 bits, or 32-bit float). */
int songkit_wav(const unsigned char *p, size_t n, unsigned long long file_size, SongWav *out);

/* `frames` of a format's samples as stereo floats: mono on both sides; more than two channels, the first two. */
void songkit_to_stereo(const SongWav *w, const unsigned char *in, unsigned frames, float *out);

/* To another rate, a block at a time (cubic). Zero it to start. */
typedef struct SongResample {
    double pos;
    float h[4][2];
} SongResample;
/* The most frames `n` can become. */
unsigned songkit_resample_max(unsigned n, unsigned from, unsigned to);
unsigned songkit_resample(SongResample *s, const float *in, unsigned n, unsigned from, unsigned to, float *out);

/* How much louder to play a song so that it's as loud as the game's own (measured over all of them: about -11 dB), from
 * the mean squares of a few stretches of it and the highest peak in them. Quiet stretches (an intro, a gap) don't count,
 * and a song with high peaks is only raised as far as the game's mix has room for. 1 when nothing was heard. */
float songkit_gain(const float *mean_square, int n, float peak);

/* A new running order of n songs; the one played last isn't first again. `seed` is kept between calls. */
void songkit_shuffle(int *order, int n, int last, unsigned *seed);
