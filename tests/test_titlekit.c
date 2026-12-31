/* The ReJet title menu's timing and order (loader/core/ui/titlekit.c). */
#include <string.h>

#include "test.h"
#include "ui/titlekit.h"

void test_titlekit(void)
{
    TitleAnim a;
    memset(&a, 0, sizeof a);
    /* nothing while the logo flies in, nor in the wait after it */
    CHECK(!titlekit_step(&a, 0, 0, 1, 1000));
    CHECK(!titlekit_step(&a, 1, 0, 1, 1100));
    CHECK(!titlekit_step(&a, 2, 0, 1, 1200));
    CHECK(titlekit_in(&a, 1200) == 0);
    /* Press Start: the band slides in once, and stays for the menu */
    CHECK(titlekit_step(&a, TITLE_STATE_START, 0, 1, 2000));
    CHECK(titlekit_in(&a, 2000) == 0);
    CHECK(titlekit_in(&a, 2100) > 0.5f);
    CHECK(titlekit_in(&a, 2000 + TITLE_IN_MS) == 1);
    CHECK(titlekit_step(&a, TITLE_STATE_MENU, 0, 1, 5000));
    CHECK(titlekit_in(&a, 5000) == 1);
    CHECK(a.t_state == 5000);
    CHECK_EQ(a.dir, 0);
    CHECK_EQ(a.was, TITLE_STATE_START);
    { /* B, on any controller, only from the menu; A and Start are the game's */
        const unsigned char none[4] = {0}, a_start[4] = {5, 0, 0, 5}, b[4] = {0, 0, 8, 0};
        CHECK(!titlekit_back(TITLE_STATE_MENU, none));
        CHECK(!titlekit_back(TITLE_STATE_MENU, a_start));
        CHECK(titlekit_back(TITLE_STATE_MENU, b));
        CHECK(!titlekit_back(TITLE_STATE_START, b));
        CHECK(!titlekit_back(TITLE_STATE_CHOSEN, b));
    }
    /* down, down, down: round to the top again */
    for (int i = 1; i <= 3; i++) {
        titlekit_step(&a, TITLE_STATE_MENU, i % 3, 1, 5000 + i * 300);
        CHECK_EQ(a.sel, i % 3);
        CHECK_EQ(a.dir, 1);
        CHECK(a.t_sel == 5000 + i * 300);
    }
    titlekit_step(&a, TITLE_STATE_MENU, 2, 1, 6500); /* up from the top */
    CHECK_EQ(a.dir, -1);
    titlekit_step(&a, TITLE_STATE_MENU, 1, 1, 6800);
    CHECK_EQ(a.dir, -1);
    /* nobody plays: the game shows the city, and the band slides out */
    CHECK(!titlekit_leaving(&a, 6900));
    CHECK(titlekit_step(&a, 5, 1, 1, 7000));
    CHECK(titlekit_leaving(&a, 7000));
    CHECK_EQ(a.left, TITLE_STATE_MENU);
    CHECK(titlekit_in(&a, 7000) == 1);
    CHECK(titlekit_in(&a, 7100) < 0.5f);
    CHECK(!titlekit_step(&a, 5, 1, 1, 7000 + TITLE_OUT_MS));
    CHECK(titlekit_in(&a, 8000) == 0);
    /* chosen: it stays for the flash, then goes during the game's fade, and never comes back after it */
    titlekit_step(&a, TITLE_STATE_START, 1, 1, 9000);
    titlekit_step(&a, TITLE_STATE_MENU, 1, 1, 10000);
    CHECK(titlekit_step(&a, TITLE_STATE_CHOSEN, 1, 1, 11000));
    CHECK(titlekit_in(&a, 11000 + TITLE_CHOSEN_MS) == 1);
    CHECK(!titlekit_leaving(&a, 11000 + TITLE_CHOSEN_MS));
    CHECK(titlekit_leaving(&a, 11600));
    CHECK(titlekit_in(&a, 11000 + TITLE_CHOSEN_MS + TITLE_OUT_MS) == 0);
    titlekit_step(&a, 9, 1, 1, 12000);
    CHECK(titlekit_in(&a, 12000) == 0);
    /* back at the title: in again from nothing; a row beyond the game's three is the first */
    CHECK(titlekit_step(&a, TITLE_STATE_START, 7, 1, 20000));
    CHECK_EQ(a.sel, 0);
    CHECK(titlekit_in(&a, 20000) == 0);
    /* no saves: the game goes straight from New Game to VS Mode */
    titlekit_step(&a, TITLE_STATE_MENU, 0, 0, 21000);
    titlekit_step(&a, TITLE_STATE_MENU, 2, 0, 21300);
    CHECK_EQ(a.dir, 1);
    CHECK(!titlekit_can_pick(TITLE_ROW_LOAD, 0));
    CHECK(titlekit_can_pick(TITLE_ROW_LOAD, 1));
    CHECK(titlekit_can_pick(TITLE_ROW_VS, 0));
    /* the two rows under each choice, in the game's order */
    CHECK_EQ(titlekit_below(0, 0), 1);
    CHECK_EQ(titlekit_below(0, 1), 2);
    CHECK_EQ(titlekit_below(2, 0), 0);
    CHECK_EQ(titlekit_below(2, 1), 1);
    /* full size from 16:9 up, smaller on 16:10 and 4:3 */
    CHECK(titlekit_fit(2560) == 1);
    CHECK(titlekit_fit(3000) == 1);
    CHECK(titlekit_fit(2432) < 1);
    CHECK(titlekit_fit(2240) < titlekit_fit(2432));
    CHECK(titlekit_fit(2240) > 0.65f);
    CHECK(titlekit_rows_fit(2560) == 1);
    CHECK(2240 - 600 * titlekit_rows_fit(2240) > 1837); /* clear of the logo on 4:3 */
}
