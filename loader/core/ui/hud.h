/* The game HUD hook (hud.c, docs/HUD.md). */
#pragma once

#include "hle.h"

extern const HlePatch g_hud_patches[];
extern const unsigned g_hud_patch_count;

/* Set while one of the HUD module's draw methods runs (REJET_HUDTEX dumps its textures). */
extern volatile int g_hud_in_draw;

/* What the game's own HUD would show this frame, read from its nodes (docs/HUD.md). */
typedef struct HudValues {
    float health;     /* 0..1: current health, over the whole bar */
    float health_max; /* 0..1: this character's maximum, over the whole bar (lost health shows black) */
    int cans, cans_max;
    float speed; /* 0..1: the speed meter (full when boosting) */
    int show_health, show_cans, show_speed; /* the game's own visibility flags (hidden in story scenes) */
    int score;                          /* stat 6: the score, from tricks */
    int trick_points, trick_mult, trick_total; /* stats 0xD/0xE: the newest trick; the whole combo's points */
    int combo_tricks;                   /* the combo running now: its tricks so far (0: none) */
    int tricks;                         /* stat 0xA: tricks in the last combo ("TRICKS" popup) */
    int tags_done, tags_total;          /* the stage's tag spots (FUN_0004DC00), as the "5/16" popup */
    int save_tags_done, save_tags;      /* the stage's save-point tags, which the game leaves out of that count */
    /* the game's popups, as their nodes draw them (0 when not drawing): fade, and slide in (0..1) */
    float combo_fade, combo_slide, combo_total_fade; /* 0x1009F0: points x multiplier, then the total */
    float tricks_fade, tricks_slide;                 /* 0x102940: "N TRICKS" */
    float tag_fade;                                  /* 0x104AD0: "5/16" when a tag is done */
    float soul_fade;                                 /* 0x1054D0: "GET No. N", a graffiti soul picked up */
    int soul;                                        /* its number, as the game shows it */
    float race_time;                                 /* 0x10F640: the race timer, in seconds (-1: not shown) */
    int race_mode;                                   /* its mode (+0x160) */
    int race_place;                                  /* 0x1037D0: the position, 1 = first (-1: not shown) */
    int race_lap, race_laps;                         /* 0x104500: the lap (from 1) and how many (-1: not shown) */
    int item;                                        /* 0x10A590: the item slot's icon, 0 boost, 1-8 pickups (-1: none) */
    int item_spinning;                               /* 1 while it spins through the icons after a pickup */
    float item_fade;                                 /* its fade in (0..1) */
    char trick[64];                                  /* 0x104FF0: the newest trick's name (ASCII), "" if none */
    float trick_fade, trick_slide;                   /* its fade and slide-in (0..1) */
    int stage;                                       /* the area's stage number (-1: none yet) */
    float stage_age;                                 /* seconds since it changed */
    char objective[128];                             /* the mission's objective, from the game's banner ("": none) */
    float objective_age;                             /* seconds since it appeared */
    int talking;                                     /* a talk box (the DJ's call) is up, bottom left */
} HudValues;

/* The file layer (kernel/io.c) calls this when the game opens a stage's file: the area you're in. */
void hud_install(void);
/* The tags in the area being played, and those sprayed, counted by the game now. */
void hud_stage_tags(int *done, int *total);
void hud_stage_opened(const char *xbox_path, const wchar_t *host_path);

/* The values, and 1 while the game is drawing its gameplay HUD (not on the map or in cutscenes): player 1's, or
 * player `player`'s (0-3) in split screen. */
int hud_values(HudValues *out);
int hud_values_for(int player, HudValues *out); /* player HUD_PLAYERS: the shared tree drawn over the whole screen */

/* A call (the DJ's, or anyone's; some wait for a button) in the ReJet HUD: ReJet draws it, on its own strip (menu.c). */
typedef struct HudCall {
    void *picture;             /* the caller's, a Direct3D 9 texture (the game's own, from the disc), or NULL */
    int caller;                /* its number (hudkit_caller) */
    char text[256];            /* the page being typed out ... */
    unsigned char marked[256]; /* ... its letters the game colours ... */
    int shown;                 /* ... and how many are typed (hudkit_call_text) */
    int button;                /* it waits for A */
    int match;                 /* a match's: 1 above the line along the bottom, 2 in the middle (three or four players) */
} HudCall;
/* Someone joining the GGs, which the game's centre banner says ("Beat" has joined you!): their name and the rest of it. */
typedef struct HudJoin {
    char name[24], rest[96];
    int button; /* it waits for A */
} HudJoin;
int hud_join(HudJoin *out); /* 1 while it's up */
/* The newest call; 1 while it's on. */
int hud_call(HudCall *out);

/* The players' scores in a match or a story battle, which the game shows in boxes: up to four, 1 while they're up. */
typedef struct HudScores {
    int n, middle;             /* how many; between four players' screens, or near the bottom */
    struct {
        int player;            /* 0 to 3, or -1 for a rival */
        int face, score, team; /* the VS portrait; its side, 1 or 2 (0: none) */
    } p[4];
} HudScores;
int hud_scores(HudScores *out);

/* What someone says in a speech bubble while the game stops for it (a cutscene, Roboy): ReJet draws the bubble (menu.c). */
typedef struct HudTalk {
    const void *bubble;        /* the game's: another one is another bubble */
    char text[256];            /* as HudCall's: nothing yet, or no more, is an empty bubble */
    unsigned char marked[256];
    int shown;
    float fade;                /* the words', 0..1 */
    int button;                /* it waits for A */
    char name[24];             /* who says it, or empty: the game shows it */
} HudTalk;

#define HUD_PLAYERS 4
/* How many players' HUDs drew lately (1 single player, 2-4 split screen), and the viewport each drew in (Xbox px). */
int hud_players(void);
void hud_player_viewport(int player, unsigned long *x, unsigned long *y, unsigned long *w, unsigned long *h);

/* 1 when the ReJet HUD has its own picture for item slot icon `item` (menu.c); otherwise the game draws its slot. */
int hud_item_drawn(int item);

/* The HUD style in use: the setting (0 Classic, 1 Refined, 2 ReJet), but Classic in split screen for Refined, which
 * only knows player 1 (hudkit_style). */
int hud_style_now(void);

/* The debug menu's player tools, carried out on the game's thread the next time the player's health is drawn (with
 * the game's own stat setter, FUN_00109060): fill health once, fill the cans once, and keep health full while
 * no_damage is on. REJET_PLAYERTOOLS=health,cans,nodamage asks for them at start (for scripted checks). */
void hud_player_full_health(void);
void hud_player_full_cans(void);
void hud_player_no_damage(int on);
int hud_player_no_damage_on(void);
/* The HUD log (REJET_HUDLOG), switched from the debug menu. */
void hud_set_logging(int on);
int hud_logging_on(void);
