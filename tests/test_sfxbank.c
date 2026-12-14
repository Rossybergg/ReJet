/* The game's sound banks (loader/core/audio/sfxbank.c). Invented banks, not the game's. */
#include "test.h"
#include "../loader/core/audio/sfxbank.h"
#include <string.h>

static size_t put32(unsigned char *p, unsigned v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24); return 4; }
static size_t put16(unsigned char *p, unsigned v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); return 2; }

/* A WAVE of `n` data bytes, each byte = fill. */
static size_t wave(unsigned char *p, unsigned short tag, unsigned short ch, unsigned rate, unsigned n, unsigned char fill)
{
    size_t o = 0;
    memcpy(p, "RIFF", 4); o += 4;
    o += put32(p + o, 4 + 8 + 16 + 8 + n);
    memcpy(p + o, "WAVEfmt ", 8); o += 8;
    o += put32(p + o, 16);
    o += put16(p + o, tag);
    o += put16(p + o, ch);
    o += put32(p + o, rate);
    o += put32(p + o, rate * 2 * ch);
    o += put16(p + o, tag == 1 ? 2 * ch : 36 * ch);
    o += put16(p + o, tag == 1 ? 16 : 4);
    memcpy(p + o, "data", 4); o += 4;
    o += put32(p + o, n);
    memset(p + o, fill, n);
    return o + n;
}

void test_sfxbank(void)
{
    static unsigned char bank[4096];
    SfxWave w;
    size_t len = 32;
    memset(bank, 0, sizeof bank);
    memcpy(bank, "NORM", 4);
    len += wave(bank + len, 1, 1, 22050, 100, 0x11);
    len += wave(bank + len, 0x69, 2, 22050, 72, 0x22);
    len += 6; /* padding */
    len += wave(bank + len, 1, 2, 44100, 40, 0x33);

    CHECK(sfxbank_find(bank, len, 0, &w));
    CHECK(w.tag == 1 && w.channels == 1 && w.rate == 22050 && w.bits == 16 && w.align == 2);
    CHECK(w.bytes == 100 && w.data[0] == 0x11 && w.data[99] == 0x11);
    CHECK(sfxbank_find(bank, len, 1, &w));
    CHECK(w.tag == 0x69 && w.channels == 2 && w.align == 72 && w.bytes == 72 && w.data[0] == 0x22);
    CHECK(sfxbank_find(bank, len, 2, &w)); /* found past the padding */
    CHECK(w.rate == 44100 && w.bytes == 40 && w.data[39] == 0x33);
    CHECK(!sfxbank_find(bank, len, 3, &w)); /* no fourth sound */

    /* malformed banks give nothing, not a read past the end */
    CHECK(!sfxbank_find(bank, 16, 0, &w));
    CHECK(!sfxbank_find(bank, len - 10, 2, &w)); /* the last file cut short */
    CHECK(!sfxbank_find(NULL, 0, 0, &w));
    bank[0] = 'X';
    CHECK(!sfxbank_find(bank, len, 0, &w)); /* not a bank */
}
