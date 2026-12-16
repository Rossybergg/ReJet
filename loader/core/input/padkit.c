/* The ReJet menu's controller button (padkit.h). */
#include "input/padkit.h"

int padkit_menu_pressed(unsigned short before, unsigned short now)
{
    return (now & PADKIT_BACK) && !(before & PADKIT_BACK);
}

unsigned short padkit_game_buttons(unsigned short buttons)
{
    return (unsigned short)(buttons & ~PADKIT_BACK);
}

unsigned short padkit_rumble(unsigned short speed, int percent)
{
    if (percent <= 0)
        return 0;
    if (percent >= 100)
        return speed;
    return (unsigned short)((unsigned)speed * (unsigned)percent / 100u);
}

int padkit_hold(int frames, int down)
{
    if (!down)
        return 0;
    return frames < PADKIT_SKIP_FRAMES ? frames + 1 : PADKIT_SKIP_FRAMES;
}

int padkit_skip(PadSkip *s, int fresh, int down)
{
    if (!down) {
        s->frames = s->spent = 0;
        return 0;
    }
    if (fresh) {
        if (s->frames >= PADKIT_SKIP_FRAMES)
            s->spent = 1;
        s->frames = 0;
    }
    if (s->spent)
        return 0;
    s->frames = padkit_hold(s->frames, 1);
    return s->frames >= PADKIT_SKIP_FRAMES;
}

int padkit_warning(int *state, int showing, int pressed)
{
    if (*state == 0 && showing && pressed)
        *state = 1;
    if (*state == 1 && !showing)
        *state = 2;
    return *state == 1;
}
