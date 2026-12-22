/* The ReJet menu's controller button (loader/core/input/padkit.c). */
#include "test.h"
#include "input/padkit.h"

void test_padkit(void)
{
    /* Back alone opens it, once per press: Back + Start was a Steam Input chord that brought up Steam's keyboard on a
     * PC (2026-12-14), and Start alone is the game's map and pause. */
    CHECK(padkit_menu_pressed(0, PADKIT_BACK));
    CHECK(!padkit_menu_pressed(PADKIT_BACK, PADKIT_BACK));             /* held: not again every frame */
    CHECK(!padkit_menu_pressed(0, PADKIT_START));                      /* Start stays the game's */
    CHECK(padkit_menu_pressed(PADKIT_START, PADKIT_START | PADKIT_BACK)); /* Back with anything else held */
    CHECK(!padkit_menu_pressed(PADKIT_BACK, 0));
    /* the game never sees Back, and everything else is left alone */
    CHECK_EQ(padkit_game_buttons(PADKIT_BACK), 0);
    CHECK_EQ(padkit_game_buttons(0xFF), 0xDF);
    CHECK_EQ(padkit_game_buttons(PADKIT_START), PADKIT_START); /* up to 0.7, Start was hidden while Back was held */
    /* Rumble: off, a share of what the game asks, or all of it */
    CHECK_EQ(padkit_rumble(40000, 0), 0);
    CHECK_EQ(padkit_rumble(40000, -5), 0);
    CHECK_EQ(padkit_rumble(40000, 50), 20000);
    CHECK_EQ(padkit_rumble(65535, 100), 65535);
    CHECK_EQ(padkit_rumble(65535, 75), 49151); /* no overflow at the top speed */
    CHECK_EQ(padkit_rumble(1000, 150), 1000);  /* never more than asked */
    /* Hold Start to skip: counted while held, from 0 again when let go, and it stops at the skip */
    {
        int f = 0;
        for (int i = 0; i < PADKIT_SKIP_FRAMES - 1; i++)
            f = padkit_hold(f, 1);
        CHECK(f < PADKIT_SKIP_FRAMES); /* a moment short of the hold: no skip */
        CHECK_EQ(padkit_hold(f, 0), 0); /* let go: start again */
        f = padkit_hold(f, 1);
        CHECK_EQ(f, PADKIT_SKIP_FRAMES);
        CHECK_EQ(padkit_hold(f, 1), PADKIT_SKIP_FRAMES); /* held on: stays there */
        CHECK_EQ(padkit_hold(0, 1), 1);
    }
    /* One hold skips one cutscene, even when the next follows at once (the review, 2026-12-15) */
    {
        PadSkip s = {0, 0};
        int skipped = 0;
        for (int i = 0; i < PADKIT_SKIP_FRAMES; i++)
            skipped = padkit_skip(&s, i == 0, 1);
        CHECK_EQ(skipped, 1);
        CHECK_EQ(padkit_skip(&s, 0, 1), 1); /* the same cutscene: still skipping until it ends */
        for (int i = 0; i < 100; i++)
            CHECK_EQ(padkit_skip(&s, i == 0, 1), 0); /* the next one, Start still held: not skipped */
        CHECK_EQ(padkit_skip(&s, 0, 0), 0);  /* let go */
        for (int i = 0; i < PADKIT_SKIP_FRAMES - 1; i++)
            CHECK_EQ(padkit_skip(&s, 0, 1), 0);
        CHECK_EQ(padkit_skip(&s, 0, 1), 1); /* a new hold skips it */
        /* a hold that didn't finish in one cutscene starts again in the next */
        s.frames = s.spent = 0;
        for (int i = 0; i < 20; i++)
            padkit_skip(&s, 0, 1);
        CHECK_EQ(padkit_skip(&s, 1, 1), 0);
        CHECK_EQ(s.frames, 1);
        CHECK_EQ(s.spent, 0);
    }

    /* Skipping the graffiti warning: only a press while it shows starts it, the skipped frames aren't shown, and once
     * it's gone it's done for good (issue 9: shown frames wait for the screen in the Deck's Game Mode) */
    {
        int state = 0;
        CHECK_EQ(padkit_warning(&state, 0, 1), 0); /* a press before the warning: nothing */
        CHECK_EQ(state, 0);
        CHECK_EQ(padkit_warning(&state, 1, 0), 0); /* showing, no press: the game's own pace */
        CHECK_EQ(padkit_warning(&state, 1, 1), 1); /* the press: skipping, and this frame isn't shown */
        CHECK_EQ(padkit_warning(&state, 1, 0), 1); /* let go: still skipping until it's gone */
        CHECK_EQ(padkit_warning(&state, 0, 0), 0); /* gone: shown again */
        CHECK_EQ(state, 2);
        CHECK_EQ(padkit_warning(&state, 1, 1), 0); /* done for good */
    }
}
