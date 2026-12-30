/* Which button and key does what (pure, so it is tested). The game keeps its own buttons: ReJet changes which of the
 * player's stand for them, so a moved button is moved in the game's menus too. ReJet's own menu, the D-pad, the sticks,
 * Enter, Esc and the arrow keys never move, so a layout can always be put right. */
#pragma once

/* What can be moved. */
typedef enum BindAct {
    /* the game's, with a button and a key each */
    ACT_JUMP, ACT_BOOST, ACT_TRICK1, ACT_TRICK2, ACT_SPRAY, ACT_CAMERA, ACT_SHUFFLE, ACT_MAP,
    /* ReJet's: a button if the player wants one (F12 and F8 do the same) */
    ACT_SCREENSHOT, ACT_PHOTO,
    /* the sticks' directions: keys only */
    ACT_FORWARD, ACT_BACKWARD, ACT_LEFT, ACT_RIGHT, ACT_LOOK_UP, ACT_LOOK_DOWN, ACT_LOOK_LEFT, ACT_LOOK_RIGHT,
    ACT_COUNT
} BindAct;
#define ACT_GAME_COUNT ACT_SCREENSHOT /* the game's: missed if they have none */
#define ACT_PAD_COUNT ACT_FORWARD     /* these can have one */

/* A controller's buttons, by place (named as the Xbox's). Those from PB_MISC on only some controllers have, and only
 * SDL sees them. Back is ReJet's menu button and can't be moved. */
typedef enum PadButton {
    PB_NONE, PB_A, PB_B, PB_X, PB_Y, PB_LB, PB_RB, PB_LT, PB_RT, PB_START, PB_LS, PB_RS,
    PB_MISC, PB_PADDLE1, PB_PADDLE2, PB_PADDLE3, PB_PADDLE4, PB_TOUCHPAD, PB_COUNT
} PadButton;

typedef struct BindMap {
    unsigned char pad[ACT_PAD_COUNT]; /* PadButton */
    unsigned char key[ACT_COUNT];     /* virtual-key codes; 0 = none, always so for ReJet's own actions */
} BindMap;

/* A controller as it is now: XInput's buttons and triggers, and one bit for each button from PB_MISC on. */
typedef struct BindPad {
    unsigned short buttons;
    unsigned char lt, rt;
    unsigned short extra;
} BindPad;

/* What the game gets, in the Xbox's terms: D-pad, Start, Back and stick clicks, then A, B, X, Y, Black, White, left and
 * right trigger. */
typedef struct BindOut {
    unsigned short buttons;
    unsigned char analog[8];
} BindOut;

void bind_defaults(BindMap *m);

/* Puts right what a hand-edited rejet.ini can hold: buttons or keys that don't exist, are ReJet's, or are there twice
 * put that half (buttons or keys) back to the defaults. */
void bind_check(BindMap *m);

/* Gives an action a button or a key. An action that had it loses it, and may be left with none (the user, 2026-12-30):
 * *other is that action, else -1. Returns 0, changing nothing, for a key that is ReJet's or Windows'. ReJet's own
 * actions let go of a button given twice. */
int bind_set_pad(BindMap *m, int act, int button, int *other);
int bind_set_key(BindMap *m, int act, int vk, int *other);

/* The first of the game's actions with no button (keys = 0) or no key (keys = 1), else -1. The Map key doesn't count:
 * Enter always does the same. */
int bind_missing(const BindMap *m, int keys);

/* How far a button is down, 0 to 255 (only the triggers have anything between). */
int bind_level(const BindPad *p, int button);
int bind_down(const BindPad *p, int button);

/* The first button down now that wasn't before; PB_NONE if there is none. */
int bind_pressed(const BindPad *before, const BindPad *now);

/* The game's controller from the player's. Buttons that do nothing here reach the game as they always have. */
void bind_apply(const BindMap *m, const BindPad *p, BindOut *out);

/* A key's name ("Space", "E"); NULL when it depends on the keyboard (punctuation) or has none. */
const char *bind_key_name(int vk);

/* What a button from PB_MISC on is called. */
const char *bind_extra_name(int button);
