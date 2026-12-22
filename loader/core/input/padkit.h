/* The ReJet menu's controller button (pure, so it is tested): Back on any controller, on its own. Back + Start, used up
 * to 0.7, is a Steam Input chord on a PC (it brought up Steam's on-screen keyboard), and the game never reads Back: a
 * hardware watch on its Back byte through the logos, title, new game, tutorial and map found no code reading it but
 * the controller poll (2026-12-14). So Back belongs to ReJet and the game never sees it. */
#pragma once

#define PADKIT_BACK 0x20u  /* XInput's and the Xbox's Back bit */
#define PADKIT_START 0x10u

/* Whether this frame's buttons open (or close) the menu: Back has just gone down. */
int padkit_menu_pressed(unsigned short before, unsigned short now);

/* The buttons the game gets: everything but Back. */
unsigned short padkit_game_buttons(unsigned short buttons);

/* A rumble motor's speed at the Rumble setting (percent, 0 = off, 100 = as the game asks). */
unsigned short padkit_rumble(unsigned short speed, int percent);

/* Hold Start to skip a cutscene: frames Start has been held for, counted per game frame (60 a second) and back to 0
 * when it's let go. A hold, not a press, so nobody skips by accident; it skips at PADKIT_SKIP_FRAMES. */
#define PADKIT_SKIP_FRAMES 36 /* 0.6 s */
int padkit_hold(int frames, int down);

/* One hold skips one cutscene: a hold that has skipped one doesn't count toward the next (they can follow each other
 * at once) until Start is let go. `fresh`: this frame belongs to a cutscene other than the last one counted. Returns
 * 1 while this cutscene should be skipped. */
typedef struct PadSkip {
    int frames;  /* the hold, as padkit_hold counts it */
    int spent;   /* the hold has skipped a cutscene: wait for Start to be let go */
} PadSkip;
int padkit_skip(PadSkip *s, int fresh, int down);

/* Skipping the graffiti warning at start-up with Start or A (d3d.c). `*state`: 0 waiting for the warning, 1 skipping
 * it, 2 done with it. `showing`: the warning was drawn in the last couple of frames. Returns 1 while skipping: the
 * frame is neither waited for nor shown, so the game's own frame-counted timer runs out in a moment. Not showing those
 * frames matters on a Steam Deck in Game Mode, where showing one waits for the screen whatever ReJet asks (issue 9). */
int padkit_warning(int *state, int showing, int pressed);
