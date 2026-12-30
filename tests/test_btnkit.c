/* The game's button pictures for each controller (loader/core/ui/btnkit.c). */
#include <stdlib.h>
#include <string.h>

#include "test.h"
#include "ui/btnkit.h"

static char g_said[64]; /* the names asked for, in order */

static void say(const char *s, unsigned char *cover, int w, int h)
{
    strcat(g_said, s);
    strcat(g_said, " ");
    cover[h / 2 * w + w / 2] = 255;
}

static uint32_t at(const uint32_t *p, int x, int y) /* the middle of original pixel (x, y) */
{
    return p[(y * BTNKIT_SCALE + 1) * BTNKIT_OUT + x * BTNKIT_SCALE + 1];
}

void test_btnkit(void)
{
    uint32_t *src = malloc(BTNKIT_SIZE * BTNKIT_SIZE * 4), *out = malloc(BTNKIT_OUT * BTNKIT_OUT * 4);
    PadLook xbox = padmap_look(PADKIND_XBOX), ps = padmap_look(PADKIND_PLAYSTATION), nin = padmap_look(PADKIND_NINTENDO),
            deck = padmap_look(PADKIND_DECK), swapped = xbox;
    CHECK(src && out);
    if (!src || !out)
        return;
    for (int i = 0; i < BTNKIT_SIZE * BTNKIT_SIZE; i++)
        src[i] = 0x80402010u;

    /* an Xbox controller keeps the original; every other look is its own picture */
    CHECK_EQ(btnkit_id(&xbox), 0);
    swapped.face[0] = FACE_B, swapped.face[1] = FACE_A;
    {
        unsigned id[4] = {btnkit_id(&ps), btnkit_id(&nin), btnkit_id(&deck), btnkit_id(&swapped)};
        for (int i = 0; i < 4; i++) {
            CHECK(id[i] != 0);
            for (int j = 0; j < i; j++)
                CHECK(id[i] != id[j]);
        }
    }
    btnkit_build(src, out, BTNKIT_OUT, &xbox, say);
    CHECK(!g_said[0]);
    CHECK_EQ(out[0], 0x80402010u); /* enlarging keeps a flat colour, see-through too */
    CHECK_EQ(at(out, 19, 476), 0x80402010u);

    /* PlayStation: symbols, and L2 and R2; nothing beside the buttons changes */
    btnkit_build(src, out, BTNKIT_OUT, &ps, say);
    CHECK(!strcmp(g_said, "L2 R2 "));
    CHECK_EQ(at(out, 18, 475), 0xFF8FB4F0u); /* the cross's middle */
    CHECK_EQ(at(out, 5, 462), 0xFF242B2Cu);  /* its corner */
    CHECK_EQ(at(out, 48, 475), 0xFF242B2Cu); /* the circle's middle is empty */
    CHECK_EQ(at(out, 3, 475), 0x80402010u);
    CHECK_EQ(at(out, 64, 475), 0x80402010u);
    CHECK_EQ(at(out, 218, 239), 0x80402010u);
    CHECK_EQ(at(out, 218, 270), 0x80402010u);

    /* Nintendo's letters by position: the big A is its B */
    g_said[0] = 0;
    btnkit_build(src, out, BTNKIT_OUT, &nin, say);
    CHECK(!strcmp(g_said, "B A B A Y X ZL ZR "));
    CHECK_EQ(at(out, 5, 462), 0xFF3A4446u);
    g_said[0] = 0;
    btnkit_build(src, out, BTNKIT_OUT, &deck, say);
    CHECK(!strcmp(g_said, "A B A B X Y L2 R2 "));

    /* the symbols: inside below 0, outside above */
    CHECK(btnkit_symbol(FACE_CROSS, 0, 0, 100) < 0 && btnkit_symbol(FACE_CROSS, 20, 0, 100) > 0);
    CHECK(btnkit_symbol(FACE_CIRCLE, 0, 0, 100) > 0 && btnkit_symbol(FACE_CIRCLE, 22.7f, 0, 100) < 0);
    CHECK(btnkit_symbol(FACE_SQUARE, 0, 0, 100) > 0 && btnkit_symbol(FACE_SQUARE, 20, 0, 100) < 0);
    CHECK(btnkit_symbol(FACE_TRIANGLE, 0, 0, 100) > 0 && btnkit_symbol(FACE_TRIANGLE, 0, 12, 100) < 0);
    free(src);
    free(out);
}
