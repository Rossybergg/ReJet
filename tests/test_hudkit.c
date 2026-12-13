/* The Velocity HUD's pure parts (loader/core/ui/hudkit.c). Synthetic strings and values only. */
#include <string.h>

#include "test.h"
#include "ui/hudkit.h"

/* Trick names come from the game's string tables: ASCII with Shift-JIS full-width letters (one trick's name ends in a
 * full-width X). They must convert, and anything else (the Japanese tables) must be refused so the game draws its
 * own name rather than ReJet showing garbage (2026-12-13). */
static void trick_names(void)
{
    char out[64];
    static const unsigned char plain[] = "Back Slide";
    static const unsigned char wide_x[] = {'F', 'a', 'r', ' ', 0x82, 0x77, 0}; /* "Far " + full-width X */
    static const unsigned char wide_mix[] = {0x82, 0x60, 0x81, 0x40, 0x82, 0x81, 0x82, 0x4F, 0x82, 0x58, 0};
    static const unsigned char kana[] = {0x83, 0x43, 0x83, 0x93, 0}; /* katakana: not convertible */
    static const unsigned char cut[] = {'A', 0x82, 0}; /* a lead byte with nothing after it */
    CHECK(hudkit_trick_ascii(plain, out, sizeof out));
    CHECK(!strcmp(out, "Back Slide"));
    CHECK(hudkit_trick_ascii(wide_x, out, sizeof out));
    CHECK(!strcmp(out, "Far X"));
    CHECK(hudkit_trick_ascii(wide_mix, out, sizeof out));
    CHECK(!strcmp(out, "A a09"));
    CHECK(!hudkit_trick_ascii(kana, out, sizeof out));
    CHECK_EQ(out[0], 0);
    CHECK(!hudkit_trick_ascii(cut, out, sizeof out));
    CHECK(!hudkit_trick_ascii((const unsigned char *)"", out, sizeof out));
    CHECK(!hudkit_trick_ascii(plain, out, 4)); /* too long for the buffer: refused, never cut */
    CHECK(!hudkit_trick_ascii(NULL, out, sizeof out));
}

/* Can caps differ by character (20 to 35) and a boost always costs 10 cans: the arrows must follow the cap, not
 * assume 30 (the user, 2026-12-13). */
static void boost_arrows(void)
{
    CHECK_EQ(hudkit_boost_arrows(20), 2);
    CHECK_EQ(hudkit_boost_arrows(25), 2);
    CHECK_EQ(hudkit_boost_arrows(30), 3);
    CHECK_EQ(hudkit_boost_arrows(35), 3);
    CHECK_EQ(hudkit_boost_arrows(0), 1); /* never none, even before the cap is read */
    CHECK_NEAR(hudkit_arrow_fill(0, 0), 0, 1e-6);
    CHECK_NEAR(hudkit_arrow_fill(5, 0), 0.5, 1e-6);
    CHECK_NEAR(hudkit_arrow_fill(10, 0), 1, 1e-6); /* exactly enough for a boost: the first arrow is full */
    CHECK_NEAR(hudkit_arrow_fill(18, 1), 0.8, 1e-6);
    CHECK_NEAR(hudkit_arrow_fill(18, 2), 0, 1e-6);
    CHECK_NEAR(hudkit_arrow_fill(35, 2), 1, 1e-6);
}

/* The damage trail: a hit leaves the lost part showing, holds, then drains to the new health; healing never trails. */
static void health_trail(void)
{
    HudTrail t;
    hudkit_trail_init(&t);
    hudkit_trail_update(&t, 0.8f, 0.016f);
    CHECK_NEAR(t.trail, 0.8, 1e-6); /* the first value: no trail */
    CHECK_NEAR(t.flash, 0, 1e-6);
    hudkit_trail_update(&t, 0.5f, 0.016f); /* a hit */
    CHECK_NEAR(t.trail, 0.8, 1e-6);
    CHECK(t.flash > 0.9f);
    hudkit_trail_update(&t, 0.5f, 0.2f); /* still holding */
    CHECK_NEAR(t.trail, 0.8, 1e-6);
    for (int i = 0; i < 60; i++)
        hudkit_trail_update(&t, 0.5f, 0.016f);
    CHECK_NEAR(t.trail, 0.5, 1e-6); /* drained, and not below the health */
    CHECK_NEAR(t.flash, 0, 1e-6);
    hudkit_trail_update(&t, 0.9f, 0.016f); /* healed */
    CHECK_NEAR(t.trail, 0.9, 1e-6);
    hudkit_trail_update(&t, 0.7f, 0.016f); /* a hit while... */
    hudkit_trail_update(&t, 0.6f, 0.016f); /* ...another lands: the trail keeps its furthest start */
    CHECK_NEAR(t.trail, 0.9, 1e-6);
}

static void speed_segments(void)
{
    float part;
    CHECK_EQ(hudkit_speed_lit(0, 11, &part), 0);
    CHECK_NEAR(part, 0, 1e-6);
    CHECK_EQ(hudkit_speed_lit(0.5f, 10, &part), 5);
    CHECK_NEAR(part, 0, 1e-5);
    CHECK_EQ(hudkit_speed_lit(0.55f, 10, &part), 5);
    CHECK_NEAR(part, 0.5, 1e-5);
    CHECK_EQ(hudkit_speed_lit(1.0f, 11, &part), 11); /* boosting: all of them */
    CHECK_EQ(hudkit_speed_lit(2.3f, 11, &part), 11); /* the game's value past its maximum */
    CHECK_EQ(hudkit_speed_lit(-1, 11, &part), 0);
}

/* The arrows fill from the left by clipping their shape. */
static void clip(void)
{
    const float x[4] = {0, 1, 1, 0}, y[4] = {0, 0, 1, 1};
    float ox[5], oy[5];
    CHECK_EQ(hudkit_clip_x(x, y, 4, 2, ox, oy), 4); /* all inside */
    CHECK_EQ(hudkit_clip_x(x, y, 4, 0.5f, ox, oy), 4); /* half: still a box */
    CHECK_NEAR(ox[1], 0.5, 1e-6);
    CHECK_EQ(hudkit_clip_x(x, y, 4, -1, ox, oy), 0); /* none of it */
}

/* The area comes from the stage file the game opens (2026-12-13): only "StgNN_" files under any folder count. */
static void stages(void)
{
    CHECK_EQ(hudkit_stage_from_path("\\??\\Z:\\Media\\Stage\\Stg12_03.dat"), 12);
    CHECK_EQ(hudkit_stage_from_path("\\??\\D:\\Media\\Stage\\Stg10_.bin"), 10);
    CHECK_EQ(hudkit_stage_from_path("D:/Media/Stage/stg00_t.bin"), 0);
    CHECK_EQ(hudkit_stage_from_path("\\??\\Z:\\Media\\Stage\\"), -1); /* the folder itself */
    CHECK_EQ(hudkit_stage_from_path("\\??\\Z:\\Media\\StgObj\\StgObj11.bin"), -1);
    CHECK_EQ(hudkit_stage_from_path("\\??\\Z:\\Media\\Stage\\Stg1_.bin"), -1);
    CHECK_EQ(hudkit_stage_from_path(NULL), -1);
    CHECK(hudkit_area_name(0) != NULL);
    CHECK(hudkit_area_name(10) != NULL);
    CHECK(hudkit_area_name(12) != NULL);
    CHECK(hudkit_area_name(99) == NULL); /* not confirmed in play: the HUD shows no area */
}

/* The score reads better grouped (the user, 2026-12-13: the design showed 11,520 but the build drew 11520). */
static void grouping(void)
{
    char s[32];
    hudkit_group_digits(11520, 1, s, sizeof s);
    CHECK(!strcmp(s, "11,520"));
    hudkit_group_digits(1234567, 3, s, sizeof s);
    CHECK(!strcmp(s, "1.234.567"));
    hudkit_group_digits(11520, 2, s, sizeof s);
    CHECK(!strcmp(s, "11 520"));
    hudkit_group_digits(999, 1, s, sizeof s);
    CHECK(!strcmp(s, "999"));
    hudkit_group_digits(1000, 0, s, sizeof s);
    CHECK(!strcmp(s, "1,000"));
    hudkit_group_digits(0, 1, s, sizeof s);
    CHECK(!strcmp(s, "0"));
    hudkit_group_digits(-2500, 1, s, sizeof s);
    CHECK(!strcmp(s, "-2,500"));
    hudkit_group_digits(1234567, 1, s, 6); /* too small: cut, never overrun */
    CHECK_EQ((long long)strlen(s), 5);
}

void test_hudkit(void)
{
    grouping();
    stages();
    trick_names();
    boost_arrows();
    health_trail();
    speed_segments();
    clip();
}
