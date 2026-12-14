/* The game's sound banks (Media\Sounds\SE\*.dat): a 32-byte header ("NORM", the entry count),
 * then RIFF WAVE files one after another. ReJet plays some of them itself (the achievement
 * sound), read from the player's own game. Pure: tested in tests/test_sfxbank.c. */
#pragma once
#include <stddef.h>

typedef struct SfxWave {
    unsigned short tag, channels, align, bits; /* tag 1 = PCM, 0x69 = Xbox ADPCM */
    unsigned rate;
    const unsigned char *data; /* inside the bank */
    unsigned bytes;
} SfxWave;

/* The bank's `index`-th sound (counting from 0), or 0 when it has no such sound or the bank is malformed. */
int sfxbank_find(const unsigned char *bank, size_t len, unsigned index, SfxWave *out);
