/* Readings of the display's refresh rate (loader/core/d3d/pacekit.c). */
#include <string.h>

#include "test.h"
#include "d3d/pacekit.h"

void test_pacekit(void)
{
    /* what a 240 Hz G-Sync display read during play (2027-01-02) */
    static const double wander[] = {185.154, 205.791, 186.282, 226.547, 193.222, 187.154, 199.744, 235.0, 196.371, 179.462, 184.863, 238.231};
    PaceReadings p;
    memset(&p, 0, sizeof p);
    CHECK(pace_reading(&p, 240.004, 240));
    for (unsigned i = 0; i < sizeof wander / sizeof *wander; i++)
        CHECK(!pace_reading(&p, wander[i], 240));
    CHECK(pace_reading(&p, 240.004, 240));
    /* 59.94 Hz, whichever whole number its mode says */
    CHECK(pace_reading(&p, 59.94, 59));
    CHECK(pace_reading(&p, 59.94, 60));
    /* a mode that isn't known, or isn't what the display does: a rate that stays put is believed after 2 s */
    memset(&p, 0, sizeof p);
    for (int i = 0; i < 4; i++)
        CHECK(!pace_reading(&p, 120.0, 0));
    CHECK(pace_reading(&p, 120.0, 0));
    CHECK(pace_reading(&p, 120.01, 240));
    CHECK(!pace_reading(&p, 131.0, 240));
    CHECK(!pace_reading(&p, 0, 240));
    CHECK_EQ(pace_refreshes(240.004), 4);
    CHECK_EQ(pace_refreshes(59.94), 1);
    CHECK_EQ(pace_refreshes(119.88), 2);
    CHECK_EQ(pace_refreshes(144), 0);
    CHECK_EQ(pace_doubles(119), 1);
    CHECK_EQ(pace_doubles(144), 1);
    CHECK_EQ(pace_doubles(100), 0);
    CHECK_EQ(pace_doubles(0), 0); /* not known */
    CHECK_EQ(pace_refreshes(165), 0);
    CHECK_EQ(pace_refreshes(30), 0);
}
