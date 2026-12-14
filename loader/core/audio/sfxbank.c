/* The game's sound banks: see sfxbank.h. */
#include "sfxbank.h"
#include <string.h>

static unsigned le32(const unsigned char *p) { return p[0] | p[1] << 8 | p[2] << 16 | (unsigned)p[3] << 24; }
static unsigned short le16(const unsigned char *p) { return (unsigned short)(p[0] | p[1] << 8); }

/* One RIFF WAVE at bank[o], `size` bytes after its 8-byte header: its format and data. */
static int parse_wave(const unsigned char *w, unsigned size, SfxWave *out)
{
    unsigned o = 12, have_fmt = 0;
    memset(out, 0, sizeof *out);
    while (o + 8 <= size + 8) {
        unsigned len = le32(w + o + 4);
        if (len > size + 8 - o - 8)
            return 0;
        if (!memcmp(w + o, "fmt ", 4) && len >= 16) {
            out->tag = le16(w + o + 8);
            out->channels = le16(w + o + 10);
            out->rate = le32(w + o + 12);
            out->align = le16(w + o + 20);
            out->bits = le16(w + o + 22);
            have_fmt = 1;
        }
        else if (!memcmp(w + o, "data", 4)) {
            out->data = w + o + 8;
            out->bytes = len;
            return have_fmt && out->channels && out->rate && out->align && (out->tag == 1 || out->tag == 0x69);
        }
        o += 8 + len + (len & 1);
    }
    return 0;
}

int sfxbank_find(const unsigned char *bank, size_t len, unsigned index, SfxWave *out)
{
    size_t o = 32;
    unsigned n = 0;
    if (!bank || len < 32 || memcmp(bank, "NORM", 4))
        return 0;
    while (o + 12 <= len) {
        unsigned size;
        if (memcmp(bank + o, "RIFF", 4) || memcmp(bank + o + 8, "WAVE", 4)) {
            o++; /* padding between files */
            continue;
        }
        size = le32(bank + o + 4);
        if (size < 4 || size > len - o - 8)
            return 0;
        if (n++ == index)
            return parse_wave(bank + o, size, out);
        o += 8 + (size_t)size;
    }
    return 0;
}
