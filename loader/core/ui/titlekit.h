/* Based on ReJet (https://github.com/Rossybergg/ReJet). HUD and menu designs by the ReJet project.
 * This code is GPL-3.0 with additional terms (LICENSE-ADDITIONAL-TERMS.md): keep this notice. ReJet's artwork,
 * and its designs recreated other than through this code, are not open source (ASSETS-LICENSE.md). */

/* The ReJet title menu's timing and order (pure, so it is tested; drawn by ui/menu.c, docs/MENU_DESIGN.md).
 *
 * The game's title is one object: its state at +0x44, the chosen row at +0x54 and whether there are saves at +0x74.
 * The game still runs the menu; ReJet only reads these and draws. */
#pragma once

enum { TITLE_ROW_NEW, TITLE_ROW_LOAD, TITLE_ROW_VS, TITLE_ROWS }; /* the game's row numbers */

/* The object's states with something of ours on screen. The others: the logo flying in or out, the wait after it, and
 * the views of the city when nobody presses anything. */
enum { TITLE_STATE_START = 3, TITLE_STATE_MENU = 4, TITLE_STATE_VIEWS = 6, TITLE_STATE_CHOSEN = 7 };

typedef struct TitleAnim {
    int state;       /* the game's, or 0 when the band is away */
    int was;         /* the state before it: 0 if the band has just come in */
    int left;        /* what the band last showed, while it slides out */
    int sel, prev, dir; /* the chosen row and the one before it; 1 the last move was down, -1 up, 0 none yet */
    double t_in, t_out, t_state, t_sel; /* when it came in, went out, changed state and changed row (ms) */
} TitleAnim;

/* One frame: what the game's title is doing at `now` (ms). Returns 1 while there is something to draw. */
int titlekit_step(TitleAnim *a, int state, int sel, int saves, double now);

/* How far in the band is, 0 (away) to 1. */
float titlekit_in(const TitleAnim *a, double now);

/* Whether it is on its way out (to the right) rather than in (from the left). Once a row is chosen it goes by itself,
 * TITLE_CHOSEN_MS later, while the game fades to black (60 frames). */
int titlekit_leaving(const TitleAnim *a, double now);

/* B on the menu goes back to Press Start (the original has no way back: it only leaves the menu when nobody plays).
 * `pressed`: the buttons each of the game's four controllers has just pressed, its own bits. */
#define TITLE_PRESSED_B 8u
int titlekit_back(int state, const unsigned char pressed[4]);

/* The row shown `i` places (0 or 1) under the chosen one: the ones that pressing down brings up. */
int titlekit_below(int sel, int i);

/* The game never stops on Load Game without a save. */
int titlekit_can_pick(int row, int saves);

/* The menu side's size on a screen whose right edge is at `right` on the 2560-wide board: 1 on 16:9, less on 4:3. */
float titlekit_fit(float right);
/* The two lower rows' size: they stay clear of the logo, which ends at 1837. */
float titlekit_rows_fit(float right);

#define TITLE_IN_MS 280.0
#define TITLE_OUT_MS 200.0
#define TITLE_CHOSEN_MS 550.0
#define TITLE_SEL_MS 150.0
#define TITLE_SWAP_MS 220.0 /* Press Start to the menu, and back */
