/* Which button and key does what (loader/core/input/bindkit.c). */
#include <string.h>

#include "test.h"
#include "input/bindkit.h"

static int same(const BindMap *a, const BindMap *b) { return !memcmp(a, b, sizeof *a); }

void test_bindkit(void)
{
    BindMap d, m;
    int other;
    bind_defaults(&d);
    m = d;
    bind_check(&m);
    CHECK(same(&m, &d)); /* the defaults are allowed */
    { /* by default every button reaches the game as it is */
        static const struct { unsigned short in; int analog; unsigned short out; } one[] = {
            {0x1000, 0, 0}, {0x2000, 1, 0}, {0x4000, 2, 0}, {0x8000, 3, 0}, {0x0200, 4, 0}, {0x0100, 5, 0},
            {0x0001, -1, 1}, {0x0008, -1, 8}, {0x0010, -1, 0x10}, {0x0020, -1, 0x20}, {0x0040, -1, 0x40}, {0x0080, -1, 0x80}};
        for (int i = 0; i < (int)(sizeof one / sizeof one[0]); i++) {
            BindPad p = {one[i].in, 0, 0, 0};
            BindOut o;
            bind_apply(&d, &p, &o);
            CHECK_EQ(o.buttons, one[i].out);
            for (int k = 0; k < 8; k++)
                CHECK_EQ(o.analog[k], k == one[i].analog ? 255 : 0);
        }
        BindPad p = {0, 30, 200, 0x3F}; /* half-pressed triggers stay so, and paddles do nothing */
        BindOut o;
        bind_apply(&d, &p, &o);
        CHECK(o.analog[6] == 30 && o.analog[7] == 200 && !o.buttons && !o.analog[0]);
    }
    /* Jump to RB, which nothing uses: A then does nothing, and RB isn't Black as well */
    CHECK(bind_set_pad(&m, ACT_JUMP, PB_RB, &other) && other == -1);
    {
        BindPad p = {0x0200, 0, 0, 0}, a = {0x1000, 0, 0, 0};
        BindOut o;
        bind_apply(&m, &p, &o);
        CHECK(o.analog[0] == 255 && o.analog[4] == 0);
        bind_apply(&m, &a, &o);
        CHECK(!o.analog[0] && !o.analog[1]);
    }
    /* Boost to RT, which sprays: they swap, and each works from the other's kind of button */
    CHECK(bind_set_pad(&m, ACT_BOOST, PB_RT, &other) && other == ACT_SPRAY);
    CHECK(m.pad[ACT_SPRAY] == PB_B && m.pad[ACT_BOOST] == PB_RT);
    {
        BindPad light = {0, 0, 40, 0}, p = {0x2000, 0, 200, 0};
        BindOut o;
        bind_apply(&m, &light, &o);
        CHECK(!o.analog[1]); /* a resting trigger isn't a press */
        bind_apply(&m, &p, &o);
        CHECK(o.analog[1] == 255 && o.analog[7] == 255);
    }
    /* ReJet's own take a free button only, and let go of it when it's given again */
    CHECK(!bind_set_pad(&m, ACT_SCREENSHOT, PB_X, &other) && other == ACT_TRICK1);
    CHECK_EQ(m.pad[ACT_SCREENSHOT], PB_NONE);
    CHECK(bind_set_pad(&m, ACT_SCREENSHOT, PB_TOUCHPAD, &other) && other == -1);
    CHECK(bind_set_pad(&m, ACT_PHOTO, PB_TOUCHPAD, &other) && other == ACT_SCREENSHOT); /* from each other, freely */
    CHECK(m.pad[ACT_PHOTO] == PB_TOUCHPAD && m.pad[ACT_SCREENSHOT] == PB_NONE);
    CHECK(bind_set_pad(&m, ACT_PHOTO, PB_TOUCHPAD, &other) && m.pad[ACT_PHOTO] == PB_NONE);
    CHECK(bind_set_pad(&m, ACT_JUMP, PB_RB, &other) && m.pad[ACT_JUMP] == PB_RB); /* the game's keep theirs */
    CHECK(!bind_set_pad(&m, ACT_FORWARD, PB_A, &other));
    CHECK(!bind_set_pad(&m, ACT_JUMP, PB_NONE, &other) && !bind_set_pad(&m, ACT_JUMP, PB_COUNT, &other));
    /* keys */
    CHECK(bind_set_key(&m, ACT_JUMP, 'W', &other) && other == ACT_FORWARD);
    CHECK(m.key[ACT_JUMP] == 'W' && m.key[ACT_FORWARD] == 0x20);
    {
        static const int never[] = {0, 0x08, 0x0D, 0x12, 0x1B, 0x25, 0x26, 0x27, 0x28, 0x2C, 0x5B, 0x5C, 0x70, 0x77, 0x7B, 0xFF, 300};
        BindMap before = m;
        for (int i = 0; i < (int)(sizeof never / sizeof never[0]); i++)
            CHECK(!bind_set_key(&m, ACT_BOOST, never[i], &other) && other == -1);
        CHECK(!bind_set_key(&m, ACT_SCREENSHOT, 'P', &other));
        CHECK(same(&before, &m));
    }
    CHECK(!bind_set_key(&m, ACT_MAP, 'C', &other) && other == ACT_TRICK1); /* Tricks couldn't have Enter in return */
    CHECK(bind_set_key(&m, ACT_MAP, 0x09, &other) && bind_set_key(&m, ACT_MAP, 0x0D, &other)); /* Tab, and back */
    /* whatever is pressed, no two share a button and nothing of the game's goes without */
    {
        unsigned seed = 1;
        for (int i = 0; i < 5000; i++) {
            BindMap c;
            seed = seed * 1103515245u + 12345u;
            bind_set_pad(&m, (int)(seed >> 16) % ACT_COUNT, (int)(seed >> 8 & 0xFF) % PB_COUNT, &other);
            bind_set_key(&m, (int)(seed >> 20) % ACT_COUNT, (int)(seed >> 6 & 0xFF), &other);
            c = m;
            bind_check(&c);
            if (!same(&c, &m)) {
                CHECK(!"a layout bind_check would refuse");
                break;
            }
        }
    }
    /* a rejet.ini edited by hand: only the half that is wrong goes back */
    m = d;
    m.key[ACT_JUMP] = 'P';
    m.pad[ACT_JUMP] = PB_B;
    bind_check(&m);
    CHECK(!memcmp(m.pad, d.pad, sizeof d.pad) && m.key[ACT_JUMP] == 'P');
    m.pad[ACT_JUMP] = PB_LB;
    m.key[ACT_BOOST] = 'P';
    bind_check(&m);
    CHECK(!memcmp(m.key, d.key, sizeof d.key) && m.pad[ACT_JUMP] == PB_LB);
    m.pad[ACT_MAP] = PB_NONE;
    bind_check(&m);
    CHECK(same(&m, &d));
    m.pad[ACT_PHOTO] = 200;
    bind_check(&m);
    CHECK(same(&m, &d));
    /* what was pressed */
    {
        BindPad none = {0, 0, 0, 0}, a = {0x1000, 0, 0, 0}, ax = {0x5000, 0, 0, 0}, t = {0, 0, 255, 0}, pad = {0, 0, 0, 0x20};
        CHECK_EQ(bind_pressed(&none, &none), PB_NONE);
        CHECK_EQ(bind_pressed(&none, &a), PB_A);
        CHECK_EQ(bind_pressed(&a, &a), PB_NONE);
        CHECK_EQ(bind_pressed(&a, &ax), PB_X);
        CHECK_EQ(bind_pressed(&none, &t), PB_RT);
        CHECK_EQ(bind_pressed(&none, &pad), PB_TOUCHPAD);
    }
    CHECK(!strcmp(bind_key_name(0x20), "Space") && !strcmp(bind_key_name('Q'), "Q") && !strcmp(bind_key_name(0x65), "Num 5"));
    CHECK(!strcmp(bind_key_name(0x76), "F7") && !bind_key_name(0xBA));
    CHECK(!strcmp(bind_extra_name(PB_TOUCHPAD), "Touchpad") && !strcmp(bind_extra_name(PB_NONE), "None"));
}
