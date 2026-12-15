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
