/* Every controller, for all of ReJet: the game (xpp.c), the menu, photo mode, first-run setup and the skips.
 * Xbox pads, and everything Steam Input presents as one, come through XInput as they always have. The rest
 * (PlayStation, Nintendo and D-Input pads, issue 11) come through SDL, when SDL3.dll is there. */
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <Xinput.h>

#include "input/bindkit.h"
#include "input/padmap.h"

/* Player `port` (0 to 3)'s controller in XInput's terms. 0 with nothing pressed when there is none. */
int pads_read(unsigned port, XINPUT_GAMEPAD *g);

/* The same with the buttons XInput has no names for (paddles, touchpad: SDL's controllers only). */
int pads_read_all(unsigned port, XINPUT_GAMEPAD *g, BindPad *all);

/* The motors, 0 to 65535, until the next call. */
void pads_rumble(unsigned port, WORD low, WORD high);

/* ReJet is ending: stops SDL's controllers' motors, which nothing else would (a PlayStation pad goes on with the last
 * thing it was told). Waits a moment at most; safe from any thread, after a crash too. */
void pads_stop(void);

/* The look of the controller used last, for button icons; Controls > Button icons can fix the kind. */
PadLook pads_look(void);
