/* The Velocity HUD's pure parts (loader/core/ui/hudkit.c). Synthetic strings and values only. */
#include <math.h>
#include <string.h>

#include "test.h"
#include "ui/hud.h"
#include "ui/hudkit.h"

/* Trick names come from the game's string tables: ASCII with Shift-JIS full-width letters (one trick's name ends in a
 * full-width X). They must convert, and anything else (the Japanese tables) must be refused so the game draws its
 * own name rather than ReJet showing garbage (2026-12-13). */
static float ten_wide(const char *s, int n)
{
    (void)s;
    return 10.0f * (float)n;
}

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
    CHECK_EQ(hudkit_mission_from_path("\\??\\Z:\\Media\\Mission\\mssn0120.bin"), 120);
    CHECK_EQ(hudkit_mission_from_path("D:/Media/Mission/MSSN3412.dat"), 3412);
    CHECK_EQ(hudkit_mission_from_path("\\??\\Z:\\Media\\Mission\\"), -1);
    CHECK_EQ(hudkit_mission_from_path("\\??\\Z:\\Media\\Mission\\mssn012.bin"), -1);
    CHECK_EQ(hudkit_mission_from_path(NULL), -1);
    CHECK_EQ(hudkit_mission_text_file("\\??\\Z:\\Media\\Mission\\mssn0110.bin"), 1); /* the objectives' file */
    CHECK_EQ(hudkit_mission_text_file("D:/Media/Mission/MSSN0110.BIN"), 1);
    CHECK_EQ(hudkit_mission_text_file("\\??\\Z:\\Media\\Mission\\mssn0110.dat"), 0); /* opened next: no text */
    CHECK_EQ(hudkit_mission_text_file("\\??\\Z:\\Media\\Stage\\stg12.bin"), 0);
    CHECK_EQ(hudkit_mission_text_file(NULL), 0);
    { /* the banner: an objective only if it starts one of the mission file's strings (invented text, not the game's) */
        static const unsigned char file[] = "\x01\x02\0Paint the $c5Old Pier$c1 red!\0Peins le quai\0Go!\0\x05" "Dexyz\0tail";
        unsigned long len = sizeof file - 1;
#define BANNER(text, complete) hudkit_banner_in_file((const unsigned char *)(text), file, len, complete)
        CHECK_EQ(BANNER("$x150Paint the $c5Old Pier$c1 red!", 1), 1);
        CHECK_EQ(BANNER("$x150Paint the $c", 0), 1); /* still typing */
        CHECK_EQ(BANNER("$x150Paint", 0), 1);
        CHECK_EQ(BANNER("$x150Pain", 0), -1); /* 4 letters: too few to tell */
        CHECK_EQ(BANNER("$x190\"Zed\" has joined you!", 1), 0);
        CHECK_EQ(BANNER("$x190", 0), -1); /* nothing typed yet */
        CHECK_EQ(BANNER("$x150Go!", 1), 1); /* a short line, typed out */
        CHECK_EQ(BANNER("$x150Go!", 0), -1);
        CHECK_EQ(BANNER("$x150the $c5Old Pier", 0), 0); /* in a line, not at its start */
        CHECK_EQ(BANNER("$x150Dexyz", 1), 0);           /* after other bytes, not a zero: chance */
        CHECK_EQ(BANNER("$x150tail", 1), 1);            /* up to the very end */
        CHECK_EQ(BANNER("$x150tails", 1), 0);
        CHECK_EQ(hudkit_banner_in_file((const unsigned char *)"Paint", NULL, 0, 1), 0);
        /* a long line: the game wraps it where it reaches the banner's width, typing "$n" and the next line's
         * position over the file's space (seen 2026-12-13: the objective stopped at the wrap and the game's own
         * banner took over) */
        CHECK_EQ(BANNER("$x150Paint the $c5Old$n$x168Pier$c1 red!", 1), 1);
        CHECK_EQ(BANNER("$x150Paint the $c5Old$n$x168P", 0), 1);
        CHECK_EQ(BANNER("$x150Paint the $c5Old$n$x16", 0), 1); /* still typing the position */
        CHECK_EQ(BANNER("$x150Paint the $c5Old$n", 0), 1);
        CHECK_EQ(BANNER("$x150Paint the $c5Old$", 0), 1);
        CHECK_EQ(BANNER("$x150Paint the$n$x160$c5Old Pier$c1 red!", 1), 1);
        CHECK_EQ(BANNER("$x150Paint the $c5Old$n$x168Dock", 1), 0); /* the wrap matches a space, not anything */
        CHECK_EQ(BANNER("$x150Paint$n$x160the$n$x170$c5Old Pier$c1 red!", 1), 1); /* three lines */
        CHECK_EQ(BANNER("$x150Paint the$n", 0), 1);
        CHECK_EQ(BANNER("$x150Paint the$nOld", 0), 0); /* the wrap stands for the space, so "$c5" must follow */
        CHECK_EQ(BANNER("$x150Peins le quai", 1), 1);
        CHECK_EQ(BANNER("$x150Peins le$n$x170quai", 1), 1);
#undef BANNER
    }
    CHECK_EQ(hudkit_tag_popup_is_area(16, 16), 1); /* a wall in an area of 16 tags */
    CHECK_EQ(hudkit_tag_popup_is_area(9, 16), 0);  /* the police in a fight, counted on their own */
    CHECK_EQ(hudkit_tag_popup_is_area(9, 0), 0);   /* the area's total not known yet */
    CHECK_EQ(hudkit_tag_popup_is_area(0, 0), 0);
    /* the Stadium's save point as it's sprayed: three parts (2027-01-02) */
    CHECK_EQ(hudkit_tag_done(3, 0xFFFFFFFFu), 0);
    CHECK_EQ(hudkit_tag_done(3, 0xFFFFFFC7u), 0);
    CHECK_EQ(hudkit_tag_done(3, 0xFFFFFE07u), 0);
    CHECK_EQ(hudkit_tag_done(3, 0xFFFFFE00u), 1);
    { /* a line break the file already has: the game types it as it is */
        static const unsigned char file[] = "\0Ride the$nlong rail\0";
        CHECK_EQ(hudkit_banner_in_file((const unsigned char *)"$x150Ride the$n$x160long rail", file, sizeof file - 1, 1), 1);
        CHECK_EQ(hudkit_banner_in_file((const unsigned char *)"$x150Ride the long rail", file, sizeof file - 1, 1), 0);
    }
    CHECK(hudkit_area_name(0) != NULL);
    CHECK(hudkit_area_name(10) != NULL);
    CHECK(hudkit_area_name(12) != NULL);
    CHECK(hudkit_area_name(11) != NULL); /* confirmed with the debug menu's area jump (2026-12-13) */
    CHECK(hudkit_area_name(20) != NULL);
    CHECK(hudkit_area_name(30) != NULL);
    CHECK(hudkit_area_name(8) == NULL); /* a cutscene's set, not an area */
    { /* every area the debug menu's Area list finds is named (2026-12-13) */
        static const int stages[] = {0, 10, 11, 12, 13, 20, 21, 22, 23, 24, 30, 31, 32, 33, 34, 50, 51, 52};
        for (unsigned i = 0; i < sizeof stages / sizeof *stages; i++)
            CHECK(hudkit_area_name(stages[i]) != NULL);
        for (unsigned i = 0; i < sizeof stages / sizeof *stages; i++) /* the strip that stays: no longer than Fortified Residential Zone (26 letters, a quarter of a 16:9 screen) */
            CHECK(hudkit_area_short_name(stages[i]) && strlen(hudkit_area_short_name(stages[i])) <= 26);
    }
    CHECK(strcmp(hudkit_area_short_name(34), hudkit_area_name(34)) != 0); /* a long one: shortened */
    CHECK(strcmp(hudkit_area_short_name(12), hudkit_area_name(12)) == 0); /* a short one: the same */
    CHECK(hudkit_area_short_name(99) == NULL);
    { /* a speech bubble's lines: only the ones far too wide are split, at the space nearest the middle */
        char fits[] = "short\nlines", wide[] = "abcd ef ghij", both[] = "abcdefgh ij\nkl mnopqrst", solid[] = "abcdefghijklm", three[] = "a\nb\nabcd efgh ijkl";
        char name[24], small[5];
        hudkit_talk_wrap(fits, 100, ten_wide);
        CHECK(!strcmp(fits, "short\nlines"));
        hudkit_talk_wrap(wide, 100, ten_wide);
        CHECK(!strcmp(wide, "abcd ef\nghij") || !strcmp(wide, "abcd\nef ghij"));
        hudkit_talk_wrap(both, 100, ten_wide); /* three lines are the most there's room for */
        CHECK(!strcmp(both, "abcdefgh\nij\nkl mnopqrst"));
        hudkit_talk_wrap(solid, 100, ten_wide);
        CHECK(!strcmp(solid, "abcdefghijklm"));
        hudkit_talk_wrap(three, 100, ten_wide);
        CHECK(!strcmp(three, "a\nb\nabcd efgh ijkl"));
        CHECK(hudkit_talk_name("Poison Jam", name, sizeof name) && !strcmp(name, "POISON JAM"));
        CHECK(!hudkit_talk_name("Caf\xE9", name, sizeof name)); /* an accent: the game keeps it */
        CHECK(!hudkit_talk_name("Combo", small, sizeof small));  /* never cut */
        CHECK(!hudkit_talk_name("", name, sizeof name));
    }
    { /* strips slide fully off screen for a talk box, however long (a long objective peeked out, 2026-12-13) */
        static const float widths[] = {120, 400, 900, 1600};
        static const float edges[] = {0, -213, -400}; /* the screen's left edge: 4:3, 16:9 and wider (2026-12-13) */
        for (unsigned e = 0; e < sizeof edges / sizeof *edges; e++)
            for (unsigned i = 0; i < sizeof widths / sizeof *widths; i++) {
                float left = edges[e] + 40, x0 = left - hudkit_slide_away(left, edges[e], widths[i], 24, 1);
                CHECK(x0 + widths[i] + 24 <= edges[e] + 0.001f);
            }
        CHECK(hudkit_talk_box_showing(0, 1)); /* a new line starting: still on screen (the strips came back) */
        CHECK(hudkit_talk_box_showing(0, 2));
        CHECK(hudkit_talk_box_showing(0, 7)); /* closing: still on screen */
        CHECK(!hudkit_talk_box_showing(0, 8)); /* gone */
        CHECK(!hudkit_talk_box_showing(0, 0));
        CHECK(!hudkit_talk_box_showing(0x40000000ul, 4)); /* a banner, not a talk box */
        CHECK(hudkit_slide_away(40, 0, 900, 24, 0) == 0);
        CHECK(hudkit_slide_away(40, 0, 900, 24, 0.5f) > 0);
    }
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

/* The objective banner's lines, as the message window holds them while it types them out: markup goes, line breaks
 * become spaces, Latin-1 accents stay, and Shift-JIS (the Japanese text) is refused so the game shows its own
 * banner (2026-12-13). */
static void messages(void)
{
    char out[64];
    static const unsigned char accents[] = {0xA1, 'H', 'o', 'l', 0xE1, '!', 0};
    static const unsigned char sjis[] = {'$', 'x', '9', 0x83, 0x43, 0};
    CHECK(hudkit_message_text((const unsigned char *)"$x138Go grind the rail!", out, sizeof out));
    CHECK(!strcmp(out, "Go grind the rail!"));
    CHECK(hudkit_message_text((const unsigned char *)"Spray $c5the wall$c1 now!$r$e$r", out, sizeof out));
    CHECK(!strcmp(out, "Spray the wall now!"));
    CHECK(hudkit_message_text((const unsigned char *)"Two$nlines,  one  line ", out, sizeof out));
    CHECK(!strcmp(out, "Two lines, one line"));
    CHECK(hudkit_message_text(accents, out, sizeof out));
    CHECK(!strcmp(out, (const char *)accents));
    CHECK(hudkit_message_text((const unsigned char *)"\x81\x40$n$x097Press the $c5\x81\x67" "A button\x81\x68$c1 now!", out, sizeof out)); /* a lesson's */
    CHECK(!strcmp(out, "Press the \"A button\" now!"));
    CHECK(hudkit_message_text((const unsigned char *)"Press the $c5\x81", out, sizeof out)); /* half a sign typed */
    CHECK(!strcmp(out, "Press the"));
    CHECK(hudkit_message_text((const unsigned char *)"Hehe\x81\x63Now", out, sizeof out));
    CHECK(!strcmp(out, "Hehe...Now"));
    CHECK(hudkit_message_text((const unsigned char *)"Hehe\x81\x63", out, 8)); /* the dots just fit */
    CHECK(!strcmp(out, "Hehe..."));
    CHECK(!hudkit_message_text((const unsigned char *)"Hehe\x81\x63", out, 7)); /* never one or two of them */
    CHECK(!hudkit_message_text((const unsigned char *)"Hehe\x81\x63", out, 6));
    CHECK(!hudkit_message_text(sjis, out, sizeof out));
    CHECK(!hudkit_message_text((const unsigned char *)"$x120", out, sizeof out)); /* nothing typed yet */
    CHECK(!hudkit_message_text((const unsigned char *)"A long line", out, 6)); /* refused, never cut */
    CHECK(!out[0]);
    CHECK(!hudkit_message_text(NULL, out, sizeof out));
}

/* The words of a call, as ReJet's strip lays them out. */
static void calls(void)
{
    static const unsigned char sjis[] = {'$', 'x', '9', 0x83, 0x43, 0};
    const unsigned char *page = (const unsigned char *)"$x148Run into the cops!$n$c5Spray those on the ground$c1.";
    char s[64];
    unsigned char m[64];
    int shown, n = hudkit_call_text(page, (const unsigned char *)"$x148Run into the cops!$n$c", s, m, sizeof s, &shown);
    CHECK(n == 45 && !strcmp(s, "Run into the cops!\nSpray those on the ground."));
    CHECK(shown == 18 && !m[0] && !m[17] && m[19] && m[43] && m[44]);
    hudkit_call_lines(s, m, 1);
    CHECK(s[18] == '\n'); /* what to do keeps its own line */
    /* a speech bubble's wide signs: quotes, three dots and a space (0x81 and a second byte) */
    n = hudkit_call_text((const unsigned char *)"Heh\x81\x63 the\x81\x40\x81\x67Right Trigger\x81\x68.", (const unsigned char *)"Heh\x81\x63 the\x81",
                         s, m, sizeof s, &shown);
    CHECK(n == 27 && !strcmp(s, "Heh... the \"Right Trigger\"."));
    CHECK(shown == 10); /* half a sign typed isn't shown yet */
    CHECK(!hudkit_call_text((const unsigned char *)"Hi\x81\x63", NULL, s, m, 5, &shown)); /* no room for the dots: refused */
    n = hudkit_call_text((const unsigned char *)"If you are slow, they are$ngonna grab you. ", (const unsigned char *)"If you", s, m, sizeof s, &shown);
    CHECK(n == 41 && shown == 6 && s[25] == '\n');
    hudkit_call_lines(s, m, 0);
    CHECK(s[25] == '\n'); /* too long for one line: the game's break */
    hudkit_call_lines(s, m, 1);
    CHECK(!strcmp(s, "If you are slow, they are gonna grab you."));
    strcpy(s, "one\ntwo three\nfour"), memset(m, 0, sizeof m);
    hudkit_call_lines(s, m, 0); /* three lines into two */
    CHECK(!strcmp(s, "one two\nthree four"));
    CHECK(!hudkit_call_text(sjis, NULL, s, m, sizeof s, &shown) && !s[0]);
    CHECK(!hudkit_call_text((const unsigned char *)"Far too long for that", NULL, s, m, 8, &shown));
    CHECK(!hudkit_call_text(NULL, NULL, s, m, sizeof s, &shown));
    CHECK(hudkit_call_text(page, NULL, s, m, sizeof s, &shown) == 45 && shown == 0);
    CHECK(!strcmp(hudkit_caller(19), "DJ PROFESSOR K") && !hudkit_caller(23) && !hudkit_caller(-1));
    CHECK(!strcmp(hudkit_caller(38), "ROKKAKU POLICE") && !strcmp(hudkit_caller(41), "A.KU.MU") && !hudkit_caller(43));
}

/* The area strip covered the lap and position display in a race (user, 2026-12-14). */
static void area_strip(void)
{
    int named = -1;
    for (int s = 0; s < 100 && named < 0; s++)
        if (hudkit_area_name(s))
            named = s;
    CHECK(named >= 0);
    CHECK(hudkit_area_strip_shown(named, -1)); /* no race: shown */
    CHECK(!hudkit_area_strip_shown(named, 0)); /* the race has started (the timer at 0) */
    CHECK(!hudkit_area_strip_shown(named, 42.5f)); /* during the race */
    CHECK(!hudkit_area_strip_shown(-1, -1)); /* no area */
}

/* A bomb picked up showed nothing with the ReJet HUD: only boost (0) or nothing (-1) stays hidden (2026-12-14). */
static void item_slot(void)
{
    CHECK(hudkit_item_slot_hidden(2, 0)); /* boost from 10 cans: ReJet's cans meter shows it */
    CHECK(hudkit_item_slot_hidden(3, -1)); /* nothing held */
    CHECK(!hudkit_item_slot_hidden(8, 0)); /* spinning through the icons after a pickup */
    CHECK(!hudkit_item_slot_hidden(3, 4)); /* a pickup shown */
    CHECK(!hudkit_item_slot_hidden(7, 4)); /* a pickup fading out after it's used */
}

/* Race position and the item slot, as the ReJet HUD redraws them (2026-12-14). */
static void race_and_items(void)
{
    CHECK_EQ(hudkit_ordinal(1), 0); /* 1ST: the game's 1 (it showed 1ST with stat 8 at 1) */
    CHECK_EQ(hudkit_ordinal(2), 1); /* 2ND */
    CHECK_EQ(hudkit_ordinal(3), 2); /* 3RD */
    CHECK_EQ(hudkit_ordinal(4), 3); /* 4TH */
    CHECK_EQ(hudkit_ordinal(11), 3); /* 11TH */
    CHECK_EQ(hudkit_ordinal(21), 0); /* 21ST */
    CHECK_EQ(hudkit_item_icon(3, 5, 5, -1), 5); /* a pickup held */
    CHECK_EQ(hudkit_item_icon(2, -1, 5, -1), -1); /* nothing held: the old icon isn't drawn */
    CHECK_EQ(hudkit_item_icon(8, 6, 0, 3), 3); /* spinning: the spin's icon, not the held one */
    CHECK_EQ(hudkit_item_icon(8, 6, 0, -1), 0); /* the spin before its first step */
    CHECK_EQ(hudkit_item_icon(2, 0, 0, -1), 0); /* boost from 10 cans */
    CHECK_EQ(hudkit_item_icon(2, 10, 11, -1), 11); /* past the pickups: the ball */
    CHECK_EQ(hudkit_item_icon(2, 10, 12, -1), -1);
}

/* Split screen: each viewport's player (2026-12-14). */
static void combo_total(void)
{
    HudComboSum s;
    HudCombo c;
    /* the points: the user's play-check combo (500, 1,000, then the multiplier chain restarts: 10, 20) */
    memset(&s, 0, sizeof s);
    CHECK_EQ(hudkit_combo_sum(&s, 0, 0, 110), 0);
    CHECK_EQ(hudkit_combo_sum(&s, 1, 500, 110), 500);
    CHECK_EQ(hudkit_combo_sum(&s, 1, 500, 110), 500);
    CHECK_EQ(hudkit_combo_sum(&s, 2, 1500, 110), 1500);
    CHECK_EQ(hudkit_combo_sum(&s, 2, 0, 110), 1500); /* the chain broken, the combo still on */
    CHECK_EQ(hudkit_combo_sum(&s, 3, 10, 110), 1510);
    CHECK_EQ(hudkit_combo_sum(&s, 4, 30, 110), 1530);
    CHECK_EQ(hudkit_combo_sum(&s, 5, 20, 110), 1550); /* broken and started again between two frames */
    CHECK_EQ(hudkit_combo_sum(&s, 0, 0, 110), 1550);  /* over: kept */
    CHECK_EQ(hudkit_combo_sum(&s, 1, 10, 110), 10);   /* the next one */
    CHECK_EQ(hudkit_combo_sum(&s, 3, 70, 110), 70);
    CHECK_EQ(hudkit_combo_sum(&s, 1, 100, 110), 100); /* over and started again between two frames */
    CHECK_EQ(hudkit_combo_sum(&s, 2, 300, 120), 300); /* the story moves on in mid-combo: it carries on */
    CHECK_EQ(hudkit_combo_sum(&s, 0, 0, 120), 0);     /* another mission: the old total is gone */
    CHECK_EQ(hudkit_combo_sum(&s, 1, 50, 120), 50);
    CHECK_EQ(hudkit_combo_sum(&s, 0, 0, 120), 50);

    /* the strip */
    memset(&c, 0, sizeof c);
    hudkit_combo_update(&c, 0, 0, 0, 1, 0, 0, 0); /* no combo */
    CHECK(c.fade == 0);
    hudkit_combo_update(&c, 0.5f, 0.5f, 100, 1, 1, 100, 10); /* one starts, on the game's fade and slide */
    CHECK(c.fade == 0.5f && c.slide == 0.5f && c.swap == 0);
    hudkit_combo_update(&c, 1, 1, 470, 4, 5, 1880, 1000);
    CHECK(c.fade == 1 && c.swap == 0 && c.points == 470 && c.mult == 4);
    hudkit_combo_update(&c, 0, 1, 470, 4, 5, 1880, 9000); /* a long grind: the game's popup goes, the combo isn't over */
    CHECK(c.fade == 0 && c.swap == 0);
    hudkit_combo_update(&c, 0, 1, 470, 4, 0, 1880, 9016); /* over: the total, whatever the popup does */
    CHECK(c.fade == 1 && c.total == 1880);
    hudkit_combo_update(&c, 1, 1, 470, 4, 0, 1880, 9216);
    CHECK(c.fade == 1 && c.swap == 1 && c.total == 1880 && c.slide == 1);
    hudkit_combo_update(&c, 0, 0, 0, 1, 0, 1880, 9016 + HUDKIT_COMBO_HOLD_MS - 1);
    CHECK(c.fade == 1);
    hudkit_combo_update(&c, 0, 0, 0, 1, 0, 1880, 9016 + HUDKIT_COMBO_HOLD_MS + HUDKIT_COMBO_OUT_MS / 2);
    CHECK(c.fade > 0.4f && c.fade < 0.6f);
    hudkit_combo_update(&c, 1, 1, 0, 1, 0, 1880, 20000); /* gone, even with the game's popup still up */
    CHECK(c.fade == 0);
    /* a new combo takes the strip back at once, in the middle of the last one's total */
    hudkit_combo_update(&c, 1, 1, 50, 2, 2, 100, 21000);
    hudkit_combo_update(&c, 1, 1, 50, 2, 0, 100, 21016);
    CHECK(c.fade == 1 && c.total == 100);
    hudkit_combo_update(&c, 0.2f, 0.2f, 10, 1, 1, 10, 21200);
    CHECK(c.fade == 0.2f && c.swap == 0 && c.points == 10);
    /* a lone trick: its total is its points, so it goes on the game's fade */
    hudkit_combo_update(&c, 0.6f, 1, 10, 1, 0, 10, 21300);
    CHECK(c.fade == 0.6f && c.swap == 0);
}

static void timer_label(void)
{
    CHECK(!strcmp(hudkit_timer_label(3010), "TIME")); /* Jet Graffiti */
    CHECK(!strcmp(hudkit_timer_label(3110), "TIME")); /* Jet Technique */
    CHECK(!strcmp(hudkit_timer_label(3310), "TIME")); /* Jet Flag */
    CHECK(!strcmp(hudkit_timer_label(3210), "RACE")); /* Jet Rush */
    CHECK(!strcmp(hudkit_timer_label(230), "RACE"));  /* the story */
    CHECK(!strcmp(hudkit_timer_label(2100), "RACE")); /* versus */
}

static void viewport_players(void)
{
    CHECK_EQ(hudkit_viewport_player(0, 0, 640, 480, 640, 480), 0);     /* single player */
    CHECK_EQ(hudkit_viewport_player(0, 0, 320, 480, 640, 480), 0);     /* two players, left */
    CHECK_EQ(hudkit_viewport_player(320, 0, 320, 480, 640, 480), 1);   /* two players, right */
    CHECK_EQ(hudkit_viewport_player(0, 0, 640, 240, 640, 480), 0);     /* two players stacked, top */
    CHECK_EQ(hudkit_viewport_player(0, 240, 640, 240, 640, 480), 1);   /* stacked, bottom */
    CHECK_EQ(hudkit_viewport_player(320, 240, 320, 240, 640, 480), 3); /* four players, bottom right */
    CHECK_EQ(hudkit_viewport_player(160, 240, 320, 240, 640, 480), 2); /* three players, bottom middle */
    CHECK_EQ(hudkit_viewport_player(0, 240, 320, 240, 640, 480), 2);   /* four players, bottom left */
    CHECK_EQ(hudkit_hud_slot(1, 0, 0, 640, 480, 640, 480, 4), 4);      /* split: the whole-screen tree is shared */
    CHECK_EQ(hudkit_hud_slot(1, 320, 0, 320, 480, 640, 480, 4), 1);    /* split: the right half is player 2 */
    CHECK_EQ(hudkit_hud_slot(0, 0, 0, 640, 480, 640, 480, 4), 0);      /* single player: player 1 */
    CHECK_EQ(hudkit_player_count(0, 1, 3), 1); /* a single-player race draws three trees: one player (its timer showed
                                                 * only in the split HUD's lap strip, which it hasn't) */
    CHECK_EQ(hudkit_player_count(1, 1, 2), 2); /* split screen, two players sharing slot 1's tree count */
    CHECK_EQ(hudkit_player_count(1, 2, 2), 2);
    CHECK_EQ(hudkit_player_count(0, 0, 0), 0);
    CHECK(hudkit_split_viewport(320, 480, 640, 480));  /* two players */
    CHECK(hudkit_split_viewport(320, 240, 640, 480));  /* four players */
    CHECK(hudkit_split_viewport(318, 238, 640, 480));  /* with a border between them */
    CHECK(!hudkit_split_viewport(640, 480, 640, 480)); /* the whole screen */
    CHECK(!hudkit_split_viewport(159, 19, 640, 480));  /* Jet Technique's score, clipped to its own box */
    CHECK(!hudkit_split_viewport(320, 19, 640, 480));  /* a wide but low box */
    CHECK(!hudkit_split_viewport(0, 0, 640, 480));
    CHECK(!hudkit_split_viewport(0, 0, 0, 0));
    combo_total();
    /* tag counts: only once walked in the area now entered (else a complete last area unlocked this one's achievement) */
    CHECK(!hudkit_tags_current(16740, 16770)); /* walked before entering */
    CHECK(hudkit_tags_current(16770, 16770));
    CHECK(hudkit_tags_current(16800, 16770));
    CHECK(hudkit_tags_current(5, 0xFFFFFFF0ul)); /* across the frame counter's wrap */

    {
        int spin;
        CHECK_EQ(hudkit_item_from_stat(-1, 500, &spin), -1); /* nothing held */
        CHECK_EQ(hudkit_item_from_stat(0, 500, &spin), -1);  /* boost ready: the arrows, no tile */
        CHECK_EQ(hudkit_item_from_stat(1, 500, &spin), 1);   /* can x20, settled */
        CHECK(!spin);
        CHECK_EQ(hudkit_item_from_stat(1, 13, &spin), 2);    /* just picked up: spinning */
        CHECK(spin);
    }
    /* the help strip's scrolling line: 300 wide in a 200 box at 50 a second (2 s to cross) */
    CHECK(hudkit_marquee(150, 200, 50, 5000) == 0);  /* fits: never moves */
    CHECK(hudkit_marquee(300, 200, 50, 1000) == 0);  /* waiting at the start */
    CHECK(hudkit_marquee(300, 200, 50, 2500) > 49.9f && hudkit_marquee(300, 200, 50, 2500) < 50.1f); /* halfway */
    CHECK(hudkit_marquee(300, 200, 50, 4000) == 100); /* waiting at the end */
    CHECK(hudkit_marquee(300, 200, 50, 4500) > 99.9f && hudkit_marquee(300, 200, 50, 4500) < 100.1f); /* end wait over */
    CHECK(hudkit_marquee(300, 200, 50, 6000) > 49.9f && hudkit_marquee(300, 200, 50, 6000) < 50.1f); /* scrolling back, not a jump */
    CHECK(hudkit_marquee(300, 200, 50, 7000 + 500) == 0);  /* back at the start, waiting */
    CHECK(hudkit_marquee(300, 200, 50, 7000 + 1000) == 0); /* and round again */
    /* a long folder path starts at a folder, not mid-word (invented path) */
    {
        const char *p = "D:\\Games\\Skating\\Disc";
        CHECK(strcmp(hudkit_path_cut(p, 4), "\\Skating\\Disc") == 0); /* "mes\\Skating..." would be mid-word */
        CHECK(strcmp(hudkit_path_cut(p, 8), "\\Skating\\Disc") == 0);  /* at a folder already */
        CHECK(strcmp(hudkit_path_cut(p, 9), "\\Disc") == 0);            /* just past one: the next */
        CHECK(strcmp(hudkit_path_cut(p, 18), "isc") == 0);              /* no folder left: as asked */
        CHECK(strcmp(hudkit_path_cut(p, 99), "") == 0);
    }
    /* a restart setting's help explains its star */
    {
        char line[128];
        hudkit_help_line(line, sizeof line, "Pick a language.", 1);
        CHECK(strstr(line, "Pick a language.") == line && strstr(line, HUDKIT_RESTART_NOTE));
        hudkit_help_line(line, sizeof line, "Pick a colour.", 0);
        CHECK(strcmp(line, "Pick a colour.") == 0);
        hudkit_help_line(line, sizeof line, NULL, 1);
        CHECK(strcmp(line, HUDKIT_RESTART_NOTE) == 0);
    }
}

static void travel_arrow_direction(void)
{
    float tip[2], tail[2];
    hudkit_arrow_point(0, 0, -1, 0, tip); /* straight ahead: up the screen */
    hudkit_arrow_point(0, 0, 1, 0, tail);
    CHECK(tip[1] < tail[1] && fabsf(tip[0]) < 0.001f);
    hudkit_arrow_point(0, 0, -1, 0x4000, tip); /* to the right */
    CHECK(tip[0] > 0.9f && fabsf(tip[1]) < 0.001f);
    hudkit_arrow_point(0, 0, -1, 0x8000, tip); /* behind you */
    CHECK(tip[1] > 0.5f && fabsf(tip[0]) < 0.001f);
    hudkit_arrow_point(0, 0, -1, -0x4000, tip); /* to the left: the game's angle can be below 0 */
    CHECK(tip[0] < -0.9f);
}

void test_hudkit(void)
{
    travel_arrow_direction();
    viewport_players();
    timer_label();
    race_and_items();
    item_slot();
    area_strip();
    calls();
    messages();
    grouping();
    stages();
    trick_names();
    boost_arrows();
    health_trail();
    speed_segments();
    clip();
    { /* the debug menu's HUD test: each state's values (hudkit_test_state) */
        HudValues v;
        memset(&v, 0, sizeof v);
        v.cans = 3;
        v.item = -1;
        { /* a match's call: the line with the player's name in it */
            char out[64];
            CHECK_EQ(hudkit_match_text("One lap... $a$rin the lead it's...$n$p!!!$r$e$r", "One lap... in the lead it's...Gum!!!", out, sizeof out), 1);
            CHECK(strcmp(out, "One lap... $a$rin the lead it's...$nGum!!!$r$e$r") == 0);
            CHECK_EQ(hudkit_match_text("$p $nis out!$r", "Beat is out!", out, sizeof out), 1);
            CHECK(strcmp(out, "Beat $nis out!$r") == 0);
            CHECK_EQ(hudkit_match_text("7 left!$r", "7 left!", out, sizeof out), 1); /* no name: the line as it is */
            CHECK(strcmp(out, "7 left!$r") == 0);
            CHECK_EQ(hudkit_match_text("$p is out!", "short", out, sizeof out), 0);
            CHECK_EQ(hudkit_match_text("7 left!$r", "7 left!", out, 8), 0);
            CHECK_EQ(hudkit_match_text("$p!$ngot it!$a$r6 left!$r", "Gum!got it!7 left!", out, sizeof out), 0); /* other words */
            CHECK_EQ(hudkit_match_text("", "", out, sizeof out), 0);
        }
        { /* someone joins, as each language on the disc says it */
            static const struct { const char *line, *name, *rest; } joins[] = {
                {"\"Beat\" has joined you!", "BEAT", "has joined you!"},
                {"\"Beat\" s'est joint \xE0 toi ! ", "BEAT", "s'est joint \xE0 toi !"},
                {"\"Beat\" hat sich\ndir angeschlossen!", "BEAT", "hat sich dir angeschlossen!"},
                {"\xA1\"Clutch\" est\xE1 contigo! ", "CLUTCH", "est\xE1 contigo!"},
                {"Ora, \"Boogie\" \xE8 con te! ", "BOOGIE", "\xE8 con te!"},
            };
            char name[24], rest[96], tiny[4];
            for (int i = 0; i < 5; i++) {
                CHECK_EQ(hudkit_joined(joins[i].line, name, sizeof name, rest, sizeof rest), 1);
                CHECK(strcmp(name, joins[i].name) == 0);
                CHECK(strcmp(rest, joins[i].rest) == 0);
            }
            CHECK_EQ(hudkit_joined("", name, sizeof name, rest, sizeof rest), 0);
            CHECK_EQ(hudkit_joined("Spray the backs!", name, sizeof name, rest, sizeof rest), 0);
            CHECK_EQ(hudkit_joined("\"Beat", name, sizeof name, rest, sizeof rest), 0);
            CHECK_EQ(hudkit_joined("\"\" has joined you!", name, sizeof name, rest, sizeof rest), 0);
            CHECK_EQ(hudkit_joined("\"Beat\"", name, sizeof name, rest, sizeof rest), 0);
            CHECK_EQ(hudkit_joined("Head for the so-called \"Graffiti\" now", name, sizeof name, rest, sizeof rest), 0);
            CHECK_EQ(hudkit_joined("\"Beat\" has joined you!", tiny, sizeof tiny, rest, sizeof rest), 0);
            CHECK_EQ(hudkit_joined("\"Beat\" has joined you!", name, sizeof name, tiny, sizeof tiny), 1);
            CHECK(strcmp(tiny, "has") == 0);
        }
        hudkit_test_state(&v, HUDTEST_OFF, 1);
        CHECK_EQ(v.cans, 3); /* off: untouched */
        CHECK_EQ(v.show_cans, 0);
        hudkit_test_state(&v, HUDTEST_BOOST, 1);
        CHECK(v.cans >= 10); /* BOOST READY needs 10 */
        CHECK_EQ(v.item, 0);
        CHECK_EQ(v.show_cans, 1);
        CHECK_EQ(v.cans_max, 30); /* a cap when the game gave none */
        memset(&v, 0, sizeof v);
        hudkit_test_state(&v, HUDTEST_HEALTH, 2);
        CHECK_NEAR(v.health, 0.5f, 0.01f); /* half drained after 2 s */
        hudkit_test_state(&v, HUDTEST_HEALTH, 2 + HUDTEST_LOOP); /* loops */
        CHECK_NEAR(v.health, 0.5f, 0.01f);
        hudkit_test_state(&v, HUDTEST_OBJECTIVE, 0.5f);
        CHECK_EQ((int)strlen(v.objective), 15); /* typing in at 30 letters a second */
        CHECK(hudkit_area_name(v.stage) != NULL);
        hudkit_test_state(&v, HUDTEST_CALL, 2);
        CHECK_EQ(v.talking, 1);
        hudkit_test_state(&v, HUDTEST_CALL, 5);
        CHECK_EQ(v.talking, 0);
        for (float t = 0; t < 20; t += 1) { /* items: only the ones seen in play (2 to 8) */
            hudkit_test_state(&v, HUDTEST_ITEMS, t);
            CHECK(v.item >= 2 && v.item <= 8);
        }
        hudkit_test_state(&v, HUDTEST_COMBO, 1);
        CHECK_NEAR(v.combo_fade, 1, 0.001f);
        CHECK_NEAR(v.combo_total_fade, 0, 0.001f);
        hudkit_test_state(&v, HUDTEST_COMBO, 4);
        CHECK_NEAR(v.combo_total_fade, 1, 0.001f);
        hudkit_test_state(&v, HUDTEST_TAGS, 3);
        CHECK_EQ(v.tags_done, v.tags_total);
        hudkit_test_state(&v, HUDTEST_RACE, 7);
        CHECK_EQ(v.race_lap, 2);
        CHECK_EQ(v.race_laps, 3);
        CHECK(v.race_place >= 1 && v.race_place <= 4);
        hudkit_test_state(&v, HUDTEST_RACE, 200); /* the timer stops at 0 */
        CHECK_NEAR(v.race_time, 0, 0.001f);
        CHECK(strcmp(hudkit_test_name(HUDTEST_RACE), "Race") == 0);
        CHECK(strcmp(hudkit_test_name(99), "Off") == 0);
    }
    /* the HUD in use: the ReJet HUD for any number of players; Refined knows player 1 only */
    CHECK_EQ(hudkit_style(2, 0), 2);
    CHECK_EQ(hudkit_style(2, 1), 2);
    CHECK_EQ(hudkit_style(1, 0), 1);
    CHECK_EQ(hudkit_style(1, 1), 0);
    CHECK_EQ(hudkit_style(0, 1), 0);

    { /* a long menu page scrolls just enough to keep the selected row in view (hudkit_list_first) */
        CHECK_EQ(hudkit_list_first(5, 6, 8, 0), 0);   /* it all fits */
        CHECK_EQ(hudkit_list_first(7, 11, 8, 0), 0);  /* the last row shown: no scroll yet */
        CHECK_EQ(hudkit_list_first(8, 11, 8, 0), 1);  /* one past: down by one */
        CHECK_EQ(hudkit_list_first(10, 11, 8, 1), 3); /* the end: as far as it goes */
        CHECK_EQ(hudkit_list_first(5, 11, 8, 3), 3);  /* moving up inside the view: stays */
        CHECK_EQ(hudkit_list_first(2, 11, 8, 3), 2);  /* above it: up to the row */
        CHECK_EQ(hudkit_list_first(0, 11, 8, 3), 0);  /* wrapped round to the top */
        CHECK_EQ(hudkit_list_first(4, 11, 8, 9), 3);  /* a stale start past the end: pulled back */
    }
}
