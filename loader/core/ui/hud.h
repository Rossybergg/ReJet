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
    int trick_points, trick_mult, trick_total; /* stats 0xD/0xE/0xF: the combo popup (points x multiplier, total) */
    int tricks;                         /* stat 0xA: tricks in the last combo ("TRICKS" popup) */
    int tags_done, tags_total;          /* the stage's tag spots (FUN_0004DC00), as the "5/16" popup */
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
void hud_stage_opened(const char *xbox_path, const wchar_t *host_path);

/* The values, and 1 while the game is drawing its gameplay HUD (not on the map or in cutscenes). */
int hud_values(HudValues *out);

/* 1 when the ReJet HUD has its own picture for item slot icon `item` (menu.c); otherwise the game draws its slot. */
int hud_item_drawn(int item);

/* The HUD style in use: the setting (0 Classic, 1 Refined, 2 ReJet), but Classic in split screen, where the ReJet HUDs
 * only know player 1 (user, 2026-12-14; a split-screen ReJet HUD is for later). */
int hud_style_now(void);
