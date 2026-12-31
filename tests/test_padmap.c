/* Controller kinds, button names and players (loader/core/input/padmap.c). */
#include "test.h"
#include "input/padmap.h"

static int is(const unsigned *p, unsigned a, unsigned b, unsigned c, unsigned d)
{
    return p[0] == a && p[1] == b && p[2] == c && p[3] == d;
}

void test_padmap(void)
{
    static const int unknown[4] = {0, 0, 0, 0}, symbols[4] = {5, 6, 7, 8}, letters[4] = {1, 2, 3, 4}, swapped[4] = {2, 1, 4, 3};
    /* PlayStation 3 to 5 */
    for (int t = 4; t <= 6; t++) {
        PadLook k = padmap_look_sdl(t, symbols);
        CHECK_EQ(k.kind, PADKIND_PLAYSTATION);
        CHECK(k.face[0] == FACE_CROSS && k.face[1] == FACE_CIRCLE && k.face[2] == FACE_SQUARE && k.face[3] == FACE_TRIANGLE);
        k = padmap_look_sdl(t, unknown); /* SDL not saying makes no difference */
        CHECK(k.face[0] == FACE_CROSS && k.face[3] == FACE_TRIANGLE);
    }
    /* Nintendo's letters are the other way round: the bottom button, the Xbox's A, is B */
    for (int t = 7; t <= 11; t++) {
        PadLook k = padmap_look_sdl(t, unknown);
        CHECK_EQ(k.kind, PADKIND_NINTENDO);
        CHECK(k.face[0] == FACE_B && k.face[1] == FACE_A && k.face[2] == FACE_Y && k.face[3] == FACE_X);
    }
    /* Xbox and unknown controllers, and types SDL adds later */
    CHECK_EQ(padmap_look_sdl(3, letters).kind, PADKIND_XBOX);
    CHECK_EQ(padmap_look_sdl(0, unknown).kind, PADKIND_XBOX);
    CHECK_EQ(padmap_look_sdl(12, unknown).kind, PADKIND_DECK); /* Valve's own */
    CHECK_EQ(padmap_look_sdl(99, unknown).kind, PADKIND_XBOX);
    {
        PadLook k = padmap_look_sdl(0, unknown);
        CHECK_EQ(k.face[0], FACE_A);
    }
    /* a pad of no known make with its letters laid out like Nintendo's says so */
    CHECK_EQ(padmap_look_sdl(1, swapped).kind, PADKIND_XBOX);
    {
        PadLook k = padmap_look_sdl(1, swapped);
        CHECK_EQ(k.face[0], FACE_B);
        CHECK_EQ(k.face[3], FACE_X);
    }
    CHECK_EQ(padmap_look((PadKind)7).kind, PADKIND_XBOX);
    CHECK(padmap_shoulder(PADKIND_PLAYSTATION, 2)[0] == 'L' && padmap_shoulder(PADKIND_PLAYSTATION, 2)[1] == '2');
    CHECK(padmap_shoulder(PADKIND_NINTENDO, 3)[0] == 'Z');
    CHECK(padmap_shoulder(PADKIND_DECK, 0)[0] == 'L' && padmap_shoulder(PADKIND_DECK, 0)[1] == '1');
    CHECK(padmap_face_name(FACE_CROSS)[1] == 'r');

    /* players: XInput pads keep XInput's own numbers, as they always had */
    {
        unsigned port[4] = {0, 0, 0, 0}, x02[2] = {PADSRC_XINPUT(0), PADSRC_XINPUT(2)}, sdl = PADSRC_SDL(7), more[5];
        padmap_assign(port, x02, 2);
        CHECK(is(port, 1, 0, 3, 0));
        /* another make takes the first free player, and keeps it when an Xbox pad is unplugged */
        more[0] = x02[0], more[1] = x02[1], more[2] = sdl;
        padmap_assign(port, more, 3);
        CHECK(is(port, 1, sdl, 3, 0));
        more[0] = sdl;
        padmap_assign(port, more, 1);
        CHECK(is(port, 0, sdl, 0, 0));
        padmap_assign(port, more, 0);
        CHECK(is(port, 0, 0, 0, 0));
        /* a PlayStation pad already player 1: XInput's first pad joins as player 2 */
        padmap_assign(port, more, 1);
        CHECK(is(port, sdl, 0, 0, 0));
        more[1] = PADSRC_XINPUT(0);
        padmap_assign(port, more, 2);
        CHECK(is(port, sdl, 1, 0, 0));
        /* five controllers: the fifth waits for a place, nobody is moved */
        for (int i = 0; i < 5; i++)
            more[i] = PADSRC_SDL(20 + i);
        padmap_assign(port, more, 5);
        CHECK(is(port, more[0], more[1], more[2], more[3]));
        padmap_assign(port, more + 1, 4);
        CHECK(is(port, more[4], more[1], more[2], more[3]));
        CHECK_EQ(PADSRC_SDL_ID(PADSRC_SDL(7)), 7);
        CHECK(!PADSRC_IS_XINPUT(PADSRC_SDL(0)));
    }
}
