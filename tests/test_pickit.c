/* The game's menu pictures (loader/core/ui/pickit.c), with a made-up packed file: no game data. */
#include <stdlib.h>
#include <string.h>

#include "test.h"
#include "ui/pickit.h"

#define SIZE 32

static void put(unsigned char *b, size_t at, unsigned v) { memcpy(b + at, &v, 4); }

static void corner(unsigned char *b, size_t at, float x, float y, float z)
{
    const float p[3] = {x, y, z};
    memcpy(b + at, p, sizeof p);
}

/* A tile: a black plate, a fill over it, and a black square in the middle quarter. Returns its size. */
static size_t model(unsigned char *b)
{
    static const float SQUARE[3][2] = {{2, 0.2f}, {1.8f, 0.1f}, {1, 0}}; /* half its width, its depth */
    const size_t base = 0x10, parts = 0x100, mesh = 0x80 + 0x40;
    memcpy(b, "MDLB", 4);
    put(b, 0x10, (unsigned)(mesh));
    put(b, base + mesh, 0x200), put(b, base + mesh + 4, 12), put(b, base + mesh + 8, 0x12), put(b, base + mesh + 12, 16);
    put(b, base + mesh + 16, 0x400), put(b, base + mesh + 20, 18);
    put(b, 0x80, (unsigned)parts), put(b, 0x84, 2);
    put(b, base + parts, 4), put(b, base + parts + 4, 0);       /* black: the plate and the picture */
    put(b, base + parts + 32, 2), put(b, base + parts + 36, 12); /* the fill */
    for (int s = 0; s < 3; s++) {
        const float r = SQUARE[s][0], z = SQUARE[s][1];
        const int order[3] = {0, 2, 1}; /* the plate, then the picture, then the fill */
        for (int i = 0; i < 4; i++)
            corner(b, base + 0x200 + (size_t)(4 * s + i) * 16, i & 1 ? r : -r, i & 2 ? r : -r, z);
        for (int i = 0; i < 6; i++) {
            static const unsigned short Q[6] = {0, 1, 2, 2, 1, 3};
            const unsigned short v = (unsigned short)(4 * order[s] + Q[i]);
            memcpy(b + base + 0x400 + (size_t)(6 * s + i) * 2, &v, 2);
        }
    }
    return base + 0x400 + 36;
}

/* A list of one empty item, then the model. */
static size_t list(unsigned char *b)
{
    size_t n;
    memcpy(b, "NORM", 4);
    put(b, 4, 2);
    put(b, 16, 0), put(b, 20, 32), put(b, 24, 0);
    n = model(b + 64);
    put(b, 32, 64), put(b, 36, 0), put(b, 40, (unsigned)n);
    return 64 + n;
}

/* A file of two textures, 8 pixels wide: DXT1 then DXT3. */
static void textures(void)
{
    unsigned char b[512] = {0}, in[4] = {0, 255, 0, 255}, big[8 * 8];
    int width = 0, dxt3 = -1;
    memcpy(b, "NORM", 4);
    put(b, 4, 2);
    put(b, 16, 64), put(b, 20, 32), put(b, 24, 64);
    put(b, 32, 160), put(b, 36, 0), put(b, 40, 96);
    put(b, 64, 0x1234), put(b, 64 + 0x14, 8), put(b, 64 + 0x18, 0x105);
    put(b, 160, 0x5678), put(b, 160 + 0x14, 8), put(b, 160 + 0x18, 0x506);
    CHECK(pickit_texture(b, sizeof b, 0x1234, &width, &dxt3) == b + 96 && width == 8 && !dxt3);
    CHECK(pickit_texture(b, sizeof b, 0x5678, &width, &dxt3) == b + 192 && width == 8 && dxt3 == 1);
    CHECK(!pickit_texture(b, sizeof b, 0x9999, &width, &dxt3));
    CHECK(pickit_texture(b, 256, 0x5678, &width, &dxt3) != NULL);
    CHECK(!pickit_texture(b, 255, 0x5678, &width, &dxt3)); /* cut short */
    CHECK(!pickit_texture(b, 0, 0x1234, &width, &dxt3));
    put(b, 160 + 0x18, 0x107);
    CHECK(!pickit_texture(b, sizeof b, 0x5678, &width, &dxt3)); /* another format */

    pickit_enlarge(in, 2, 2, 2, 4, big); /* left half clear, right half covered, the edge between them sharp */
    CHECK(big[0] == 0 && big[2] == 0 && big[5] == 255 && big[7] == 255 && big[63] == 255);
}

void test_pickit(void)
{
    unsigned char *b = calloc(1, 4096), *whole = calloc(1, 8192), out[SIZE * SIZE];
    const size_t n = list(b);
    int black = 0;
    CHECK(pickit_trace(b, n, -1, 1, out, SIZE));
    CHECK(out[SIZE / 2 * SIZE + SIZE / 2] == 255); /* the picture */
    CHECK(out[0] == 0 && out[2 * SIZE + 2] == 0);  /* not the border or the fill */
    for (int i = 0; i < SIZE * SIZE; i++)
        black += out[i];
    CHECK(black == 255 * (SIZE / 2) * (SIZE / 2)); /* a quarter of the tile */

    CHECK(!pickit_trace(b, n, -1, 0, out, SIZE)); /* empty */
    CHECK(!pickit_trace(b, n, -1, 2, out, SIZE));
    CHECK(!pickit_trace(b, n, 0, 1, out, SIZE));

    memcpy(whole, "MULT", 4); /* the same list inside another */
    put(whole, 4, 1), put(whole, 16, 32), put(whole, 20, 0), put(whole, 24, (unsigned)n);
    memcpy(whole + 32, b, n);
    CHECK(pickit_trace(whole, 32 + n, 0, 1, out, SIZE));
    CHECK(out[SIZE / 2 * SIZE + SIZE / 2] == 255);

    for (size_t cut = 0; cut < n; cut += 3) { /* cut short anywhere, it's refused or read, never overrun */
        unsigned char *part = malloc(cut ? cut : 1);
        memcpy(part, b, cut);
        CHECK(!pickit_trace(part, cut, -1, 1, out, SIZE));
        free(part);
    }
    put(b, 64 + 0x10, 0xFFFFFFF0u); /* nonsense inside */
    CHECK(!pickit_trace(b, n, -1, 1, out, SIZE));
    free(b);
    free(whole);
    textures();
}
