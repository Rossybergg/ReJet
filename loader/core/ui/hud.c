/* Based on ReJet (https://github.com/Rossybergg/ReJet). HUD and menu designs by the ReJet project.
 * This code is GPL-3.0 with additional terms (LICENSE-ADDITIONAL-TERMS.md): keep this notice. ReJet's artwork,
 * and its designs recreated other than through this code, are not open source (ASSETS-LICENSE.md). */

/* The game's HUD, seen from its display-node tree (docs/HUD.md).
 *
 * JSRF draws its 2D overlay as a tree of nodes: FUN_00011220 walks it (children at +0x28,
 * siblings at +0x30) and, unless a node's flags (+4) have 0x40000, pushes the matrix stack
 * (0x1BB480), calls the node's draw method (vtable slot 3, thiscall, one argument 0) and pops
 * it (0x1BB510). The HUD's draw methods live in one block of game code, 0x100000-0x10F000.
 * hud_draw_tree replaces the walker with the same steps in C, so ReJet can leave out the
 * original HUD's nodes when it draws its own. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "d3d/d3d.h"
#include "d3d/tex.h"
#include "env.h"
#include "flow.h"
#include "hle.h"
#include "kernel.h"
#include "memstats.h"
#include "settings.h"
#include "ui/hud.h"
#include "ui/debugkit.h"
#include "ui/gamemenus.h"
#include "ui/hudkit.h"
#include "ui/menu.h"
#include "ui/titlekit.h"
#include "disc.h"
#include "photo.h"

#define HUD_CODE_START GA(0x100000u) /* the HUD module's draw methods */
#define HUD_CODE_END GA(0x10F000u)

typedef void(__fastcall *NodeDraw)(void *self, void *edx_unused, int arg); /* thiscall, 1 argument */
typedef void (*MatrixFn)(void);


static int g_hide = -1; /* REJET_HUDHIDE=1: leave out the original HUD; =cycle: one method at a time */
static const DWORD HUD_METHODS[] = {PA(0x1080A0), PA(0x10DEA0), PA(0x106AD0), PA(0x105A90), PA(0x10E680), PA(0x10A590)};
volatile int g_hud_in_draw;

/* The HUD-visibility flags of the player a HUD node belongs to, as its draw method reads them:
 * player = *(manager + 0x98 + index * 4), manager at 0x236580 (FUN_00012890); flags at player
 * + 0x16AC. Health shows when bit 31 is set, cans with 0x4000000, the speed meter with 0x2000000. */
static DWORD player_flags(int index)
{
    const unsigned char *manager = *(const unsigned char *const *)(UINT_PTR)GA(0x236580), *player;
    if (!manager || index < 0)
        return 0;
    player = *(const unsigned char *const *)(manager + 0x98 + (UINT_PTR)index * 4);
    return player ? *(const DWORD *)(player + 0x16AC) : 0;
}
/* The game's stat getter (FUN_00108f00, thiscall on the player): 0xD/0xE/0xF are the trick
 * popup's points, multiplier and total (drawn by 0x1009F0), 0xA the number 0x102940 shows. */
typedef int(__fastcall *StatFn)(const void *player, void *edx_unused, int id);
static int player_stat(int index, int id)
{
    const unsigned char *manager = *(const unsigned char *const *)(UINT_PTR)GA(0x236580), *player;
    if (!manager || index < 0)
        return -1;
    player = *(const unsigned char *const *)(manager + 0x98 + (UINT_PTR)index * 4);
    return player ? ((StatFn)(UINT_PTR)GA(0x108F00))(player, NULL, id) : -1;
}

/* The game's stat setter (FUN_00109060, thiscall on the player): the player tools write health (1) and cans (5). */
typedef void(__fastcall *SetStatFn)(void *player, void *edx_unused, int id, int value);
static void player_set_stat(int index, int id, int value)
{
    const unsigned char *manager = *(const unsigned char *const *)(UINT_PTR)GA(0x236580);
    void *player;
    if (!manager || index < 0)
        return;
    player = *(void *const *)(manager + 0x98 + (UINT_PTR)index * 4);
    if (player)
        ((SetStatFn)(UINT_PTR)GA(0x109060))(player, NULL, id, value);
}

static int hud_logging(void);

/* A player's combo from the character object the stat getter reads (the player's + 0x16B8 is its id, and its + 0x24 the
 * object): + 0x1050 the tricks so far, + 0x104C the multiplier chain's points. The game clears both as the combo ends
 * (0x9CC40). `index`: the player's object id, as for player_stat (in the thousands, not 0-3). */
static void player_combo(int index, HudComboSum *sum, int *tricks, int *total)
{
    typedef unsigned char *(__fastcall * FindFn)(void *manager, void *edx_unused, int id);
    unsigned char *manager = *(unsigned char *const *)(UINT_PTR)GA(0x236580), *player, *found, *body = NULL;
    int chain = 0, was = sum->total, before = sum->tricks;
    FlowStatus flow;
    *tricks = 0;
    if (manager && index >= 0 && (player = ((FindFn)(UINT_PTR)GA(0x12890))(manager, NULL, index)) != NULL &&
        (found = ((FindFn)(UINT_PTR)GA(0x12890))(manager, NULL, *(const int *)(player + 0x16B8))) != NULL)
        body = *(unsigned char *const *)(found + 0x24);
    if (body) {
        *tricks = *(const int *)(body + 0x1050);
        chain = *(const int *)(body + 0x104C);
    }
    flow_status(&flow);
    *total = hudkit_combo_sum(sum, *tricks, chain, flow.mission);
    if (hud_logging() && (*total != was || *tricks != before)) /* REJET_HUDLOG=1: the live combo as it changes */
        log_printf("hud: combo: %d tricks, chain %d, total %d, frame %lu\n", *tricks, chain, *total, d3d_frame());
}

/* Full health and Full cans: the frame each was asked for (0 never), and the ask each player last carried out
 * (debugkit_request_due: every player in split screen, once). */
static volatile LONG g_want_health, g_want_cans, g_no_damage, g_tools_env_read;
static ULONG g_health_done[HUD_PLAYERS], g_cans_done[HUD_PLAYERS];

static LONG ask_frame(void) { return (LONG)(d3d_frame() ? d3d_frame() : 1); }
void hud_player_full_health(void) { InterlockedExchange(&g_want_health, ask_frame()); }
void hud_player_full_cans(void) { InterlockedExchange(&g_want_cans, ask_frame()); }
void hud_player_no_damage(int on) { InterlockedExchange(&g_no_damage, on ? 1 : 0); }
int hud_player_no_damage_on(void) { return g_no_damage != 0; }

/* Carries out the player tools for player `index` (from the health node's draw: the game's thread). */
static void player_tools(int index)
{
    DebugPlayerFix fix;
    int want_health, want_cans;
    if (!g_tools_env_read) { /* REJET_PLAYERTOOLS=health,cans,nodamage: the same, asked for at start */
        static char v[64];
        g_tools_env_read = 1;
        if (env_get("REJET_PLAYERTOOLS", v, sizeof v) && *v) {
            if (strstr(v, "health"))
                g_want_health = ask_frame();
            if (strstr(v, "cans"))
                g_want_cans = ask_frame();
            if (strstr(v, "nodamage"))
                g_no_damage = 1;
            io_block_saves();
            log_printf("hud: REJET_PLAYERTOOLS=%s: saving blocked\n", v);
        }
    }
    if ((!g_want_health && !g_want_cans && !g_no_damage) || index < 0 || index >= HUD_PLAYERS)
        return;
    want_health = debugkit_request_due((ULONG)g_want_health, g_health_done[index], d3d_frame());
    want_cans = debugkit_request_due((ULONG)g_want_cans, g_cans_done[index], d3d_frame());
    if (want_health)
        g_health_done[index] = (ULONG)g_want_health;
    if (want_cans)
        g_cans_done[index] = (ULONG)g_want_cans;
    {
        int health = player_stat(index, 1), health_max = player_stat(index, 0);
        int cans = player_stat(index, 5), cans_max = player_stat(index, 4);
        fix = debugkit_player_fix(health, health_max, cans, cans_max, want_health, want_cans, g_no_damage != 0);
        if (fix.set_health)
            player_set_stat(index, 1, fix.health);
        if (fix.set_cans)
            player_set_stat(index, 5, fix.cans);
        if (want_health || want_cans || (fix.set_health && hud_logging()))
            log_printf("debug: player tools, player %d: health %d of %d%s, cans %d of %d%s, frame %lu\n", index + 1,
                       health, health_max, fix.set_health ? " (filled)" : "", cans, cans_max, fix.set_cans ? " (filled)" : "",
                       (unsigned long)d3d_frame());
    }
}

/* The stage's tag spots, as the game's "5/16" popup gets them (FUN_001077B0): FUN_0004DC00 on
 * the object behind handle 9 fills a summary whose first two fields are the tags in the stage
 * and the ones done. */
typedef void(__fastcall *SummaryFn)(void *self, void *edx_unused, DWORD *out);
/* The area's tag total from the last walk of its tag spots (stage_tags): the "N/M" popup also counts other
 * things sprayed, such as the police in a fight, and those numbers aren't the area's. */
static int g_area_tags_total;
static ULONG g_tags_frame; /* when the tag spots were last walked: counts from before the area changed are another's */

static void stage_tags(int *done, int *total)
{
    const unsigned char *manager = *(const unsigned char *const *)(UINT_PTR)GA(0x236580);
    void *stage = manager ? *(void *const *)(manager + 0x98 + 9 * 4) : NULL;
    DWORD summary[0x46] = {0};
    *done = *total = 0;
    if (!stage)
        return;
    ((SummaryFn)(UINT_PTR)GA(0x4DC00))(stage, NULL, summary);
    *total = (int)summary[0];
    *done = (int)summary[1];
}

/* The stage's save-point tags: kind 0 (+0xBC) in the list FUN_0004DC00 counts, which takes kinds 3 and up only
 * (FUN_0003EEF0). +0x98 is the spot's parts and +0xA4 their state, as FUN_0003EF30 reads them. */
static void save_point_tags(int *done, int *total)
{
    const unsigned char *spot = *(const unsigned char *const *)(UINT_PTR)(GA(0x237D50) + 0x808);
    *done = *total = 0;
    for (; spot; spot = *(const unsigned char *const *)(spot + 0x10C)) {
        if (*(const unsigned *)(spot + 0xC4) || *(const unsigned *)(spot + 0xBC))
            continue;
        ++*total;
        *done += hudkit_tag_done(*(const unsigned *)(spot + 0x98), *(const unsigned *)(spot + 0xA4));
    }
}

void hud_stage_tags(int *done, int *total) { stage_tags(done, total); }

static int g_hud_log = -1; /* REJET_HUDLOG, or the debug menu's HUD log */
static int hud_logging(void)
{
    if (g_hud_log < 0)
        g_hud_log = env_flag("REJET_HUDLOG");
    return g_hud_log;
}

void hud_set_logging(int on) { g_hud_log = on ? 1 : 0; }
int hud_logging_on(void) { return hud_logging(); }

/* REJET_HUDLOG=1: log the player's stats (0..0x10) whenever one changes, to name them from play
 * (which one counts the stage's tags, the score, ...). */
static void log_stats(int index)
{
    static int last[17], primed;
    int now[17];
    if (!hud_logging())
        return;
    if (!primed) {
        memset(last, 0x7F, sizeof last);
        primed = 1;
    }
    for (int i = 0; i < 17; i++)
        now[i] = player_stat(index, i);
    if (memcmp(now, last, sizeof now)) {
        char line[320];
        int n = snprintf(line, sizeof line, "hud: stats");
        for (int i = 0; i < 17; i++)
            n += snprintf(line + n, sizeof line - n, " %X=%d", i, now[i]);
        log_printf("%s\n", line);
        memcpy(last, now, sizeof now);
    }
}
static ULONG g_talk_frame = (ULONG)-10; /* a talk box (the message window without its banner flag) last showing */
#define SOUL_HOLD 0 /* the soul popup lasts as long as the game's, then fades over 20 frames */
/* The game's soul popups seen lately, one per node: two pickups close together leave two alive (the
 * first paused by its spin), and ReJet shows only the newest. state is +0x128: 3 holding (paused
 * while not drawn), 5 fading, 6 done. */
typedef struct { const void *node; ULONG first, last; int soul, state, retired; } HudSoul;
/* Trick names (0x104FF0), one node per name on screen (the game stacks up to three): ReJet shows the
 * newest. first: when the node started showing; name: its text, converted (hudkit_trick_ascii). */
typedef struct { const void *node; ULONG first, last; float fade, slide; char name[64]; } HudTrick;

/* Each player's HUD, as their own HUD tree draws it. In split screen the game walks one tree per player, each while
 * that player's viewport is set (2026-12-14); hud_draw_tree picks the slot from the viewport (hudkit_viewport_player). */
typedef struct {
    HudValues values;
    ULONG values_frame;                          /* when the health node last drew */
    ULONG combo_frame, tricks_frame, tag_frame;  /* popups */
    ULONG race_frame, place_frame, lap_frame, item_frame;
    HudSoul souls[4];
    HudTrick tricks[4];
    unsigned long vp_x, vp_y, vp_w, vp_h;        /* the viewport it drew in (Xbox pixels) */
    ULONG seen_frame;                            /* when its tree last drew */
    int logged_item;                             /* the item slot's icon last logged (0: none yet) */
    int index;                                   /* the game's player index (from the health node), -1 unknown */
    int held;                                    /* the item held at the last look (stat 0xC), when no slot is seen */
    ULONG pickup_frame;                          /* when that item was picked up (ReJet's own spin) */
    HudComboSum combo_sum;                       /* the combo's points, added up */
} PlayerHud;
static PlayerHud g_players[HUD_PLAYERS + 1] = {{.index = -1}, {.index = -1}, {.index = -1}, {.index = -1}, {.index = -1}};
/* the last: the shared tree drawn over the whole screen in split screen */
static PlayerHud *g_pl = &g_players[0]; /* the player whose tree is drawing */
#define g_values (g_pl->values)
#define g_values_frame (g_pl->values_frame)
#define g_combo_frame (g_pl->combo_frame)
#define g_tricks_frame (g_pl->tricks_frame)
#define g_tag_frame (g_pl->tag_frame)
#define g_race_frame (g_pl->race_frame)
#define g_place_frame (g_pl->place_frame)
#define g_lap_frame (g_pl->lap_frame)
#define g_item_frame (g_pl->item_frame)
#define g_souls (g_pl->souls)
#define g_tricks (g_pl->tricks)

/* The name a trick-name node shows, as its draw method (0x104FF0) looks it up: the language
 * (*(int *)0x258818), the trick (+0x44) and its kind (+0x4C): 3 a wall trick (table 0x2233C4), below 0
 * an air trick (0x222CBC), else a grind (0x223364, 0x17 per kind). Each table holds, per language, a
 * list of string pointers. NULL if anything is out of range. */
static const unsigned char *trick_string(const unsigned char *node)
{
    int lang = *(const int *)(UINT_PTR)GA(0x258818), id = *(const int *)(node + 0x44), kind = *(const int *)(node + 0x4C);
    DWORD table, list, str;
    int index = id;
    if (lang < 0 || lang > 5 || id < 0)
        return NULL;
    if (kind == 3)
        table = GA(0x2233C4), index = id < 3 ? id : -1;
    else if (kind < 0)
        table = GA(0x222CBC), index = id < 0x4C ? id : -1;
    else
        table = GA(0x223364), index = kind * 0x17 + id < 0x46 ? kind * 0x17 + id : -1;
    if (index < 0)
        return NULL;
    list = *(const DWORD *)(UINT_PTR)(table + (DWORD)lang * 4);
    if (list < 0x10000 || list > 0x300000)
        return NULL;
    str = *(const DWORD *)(UINT_PTR)(list + (DWORD)index * 4);
    return str >= 0x10000 && str < 0x300000 ? (const unsigned char *)(UINT_PTR)str : NULL;
}

static volatile LONG g_stage = -1; /* the area's stage, from the file layer (hud_stage_opened) */
static volatile LONG g_stage_frame;
/* The objective: the game's centre banner (message window 0xF8A40 with flag 0x40000000 at +0x48, showing while its
 * state +0x170 is 2..7, typing its line into +0x54). ReJet keeps the line under the area name until the next mission
 * file loads; a line that only grows is the same line being typed out. */
static char g_objective[128];
static ULONG g_objective_frame;
static volatile LONG g_objective_clear;
/* The mission file last opened, whose lines are the objectives: the banner also announces other things ("X has joined
 * you!") that are not, and those the game draws as usual. Its path is kept when it opens; it's read when a banner
 * first needs it. */
static SRWLOCK g_mission_lock = SRWLOCK_INIT;
static WCHAR g_mission_path[MAX_PATH * 2];
static LONG g_mission_gen, g_mission_read = -1;
static unsigned char *g_mission_bytes;
static unsigned long g_mission_len;

/* Whether the banner's text is a line of the current mission file (hudkit_banner_in_file); 1 too when the file can't
 * be read, as before this check. Remembers its last answer, as the banner is drawn every frame. */
static int banner_is_objective(const unsigned char *raw, int complete)
{
    static unsigned char last[128];
    static int last_answer, last_gen = -1, last_complete;
    int r;
    LONG gen;
    AcquireSRWLockExclusive(&g_mission_lock);
    gen = g_mission_gen;
    if (g_mission_read != gen) {
        HANDLE f = CreateFileW(g_mission_path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0,
                               NULL);
        DWORD size = f != INVALID_HANDLE_VALUE ? GetFileSize(f, NULL) : 0, got = 0;
        free(g_mission_bytes);
        g_mission_bytes = NULL;
        g_mission_len = 0;
        if (size && size != INVALID_FILE_SIZE && size < (16u << 20) && (g_mission_bytes = malloc(size)) != NULL &&
            ReadFile(f, g_mission_bytes, size, &got, NULL) && got == size)
            g_mission_len = size;
        if (f != INVALID_HANDLE_VALUE)
            CloseHandle(f);
        g_mission_read = gen;
        if (hud_logging())
            log_printf("hud: mission file %ls, %lu bytes\n", g_mission_path, g_mission_len);
    }
    if (last_gen == gen && last_complete == complete && !strncmp((const char *)last, (const char *)raw, sizeof last - 1))
        r = last_answer;
    else {
        r = g_mission_len ? hudkit_banner_in_file(raw, g_mission_bytes, g_mission_len, complete) : 1;
        strncpy((char *)last, (const char *)raw, sizeof last - 1);
        last_answer = r;
        last_gen = gen;
        last_complete = complete;
    }
    ReleaseSRWLockExclusive(&g_mission_lock);
    return r;
}

static DWORD g_seen[256];
static unsigned g_nseen;

/* Log each draw method the first time it runs, for the HUD inventory in docs/HUD.md. */
static void note(DWORD draw, const unsigned char *node)
{
    for (unsigned i = 0; i < g_nseen; i++)
        if (g_seen[i] == draw)
            return;
    if (g_nseen < sizeof g_seen / sizeof g_seen[0])
        g_seen[g_nseen++] = draw;
    log_printf("hud: node draw %08lX (vtable %08lX, flags %08lX)%s\n", draw, *(const DWORD *)node,
               *(const DWORD *)(node + 4), draw >= HUD_CODE_START && draw < HUD_CODE_END ? " HUD module" : "");
}

/* REJET_HUDLOG=1: log the HUD nodes' candidate value fields whenever they change, to confirm
 * them from a real play session (docs/HUD.md): health segments, cans, boost geometry. */
static void log_values(DWORD draw, const unsigned char *node)
{
    static DWORD last[3][4];
    static const struct { DWORD draw; const char *name; unsigned off[4]; } fields[] = {
        {PA(0x106AD0), "health", {0x60, 0xC0, 0x108, 0x120}},
        {PA(0x10E680), "cans", {0xB8, 0xD8, 0xD0, 0xD4}},
        {PA(0x10DEA0), "speed", {0x1D0, 0x1D4, 0xA8, 0xC0}},
    };
    if (!hud_logging())
        return;
    for (int i = 0; i < 3; i++) {
        DWORD v[4];
        if (GA(fields[i].draw) != draw)
            continue;
        for (int k = 0; k < 4; k++)
            v[k] = *(const DWORD *)(node + fields[i].off[k]);
        if (memcmp(v, last[i], sizeof v)) {
            memcpy(last[i], v, sizeof v);
            log_printf("hud: %s node %p: +%X=%08lX +%X=%08lX +%X=%08lX +%X=%08lX\n", fields[i].name, (void *)node,
                       fields[i].off[0], v[0], fields[i].off[1], v[1], fields[i].off[2], v[2], fields[i].off[3], v[3]);
        }
    }
}

/* REJET_HUDLOG=1 also logs which HUD-module methods draw, whenever that set changes from one
 * frame to the next (to find state-dependent pieces, such as the boost icon from 10 cans). */
/* The message window (0xF8A40): banner or talk box, state and line, when any of them changes. */
static void log_message(DWORD draw, const unsigned char *node)
{
    static const unsigned char *last_node;
    static DWORD last_flags, last_state;
    static char last_text[64];
    DWORD flags, state;
    if (!hud_logging() || draw != GA(0xF8A40))
        return;
    flags = *(const DWORD *)(node + 0x48) & 0x40000000u;
    state = *(const DWORD *)(node + 0x170);
    if (node == last_node && flags == last_flags && state == last_state &&
        !strncmp(last_text, (const char *)node + 0x54, sizeof last_text - 1))
        return;
    last_node = node;
    last_flags = flags;
    last_state = state;
    strncpy(last_text, (const char *)node + 0x54, sizeof last_text - 1);
    log_printf("hud: message %p %s state %lu, frame %lu: %.80s\n", (const void *)node, flags ? "banner" : "talk", state,
               d3d_frame(), (const char *)node + 0x54);
}

static void log_active(DWORD draw)
{
    static ULONG frame;
    static DWORD now[16], prev[16];
    static unsigned nnow, nprev;
    if (!hud_logging() || draw < HUD_CODE_START || draw >= HUD_CODE_END)
        return;
    if (d3d_frame() != frame) { /* a new frame: compare the last one with the one before */
        int same = nnow == nprev;
        for (unsigned i = 0; same && i < nnow; i++) {
            unsigned k = 0;
            while (k < nprev && prev[k] != now[i])
                k++;
            same = k < nprev;
        }
        if (!same) {
            char line[256];
            int n = snprintf(line, sizeof line, "hud: drawing (cans %d)", g_values.cans);
            for (unsigned i = 0; i < nnow && n < (int)sizeof line - 12; i++)
                n += snprintf(line + n, sizeof line - n, " %06lX", now[i]);
            log_printf("%s\n", line);
        }
        memcpy(prev, now, sizeof now);
        nprev = nnow;
        nnow = 0;
        frame = d3d_frame();
    }
    for (unsigned i = 0; i < nnow; i++)
        if (now[i] == draw)
            return;
    if (nnow < 16)
        now[nnow++] = draw;
}

/* REJET_HUDLOG=1: while a soul popup is alive, log each node (draw method and instance) the first time
 * it draws, to find what else a pickup shows. */
static void log_soul_nodes(DWORD draw, const unsigned char *node)
{
    static const void *seen[64];
    static unsigned n;
    int alive = 0;
    if (!hud_logging())
        return;
    for (int k = 0; k < 4; k++)
        alive |= g_souls[k].node && d3d_frame() - g_souls[k].last < 600;
    if (!alive)
        return;
    for (unsigned i = 0; i < n; i++)
        if (seen[i] == node)
            return;
    if (n < 64)
        seen[n++] = node;
    log_printf("hud: soul-time node %p draw %08lX flags %08lX\n", (const void *)node, draw, *(const DWORD *)(node + 4));
}

static void __fastcall hud_draw_tree_walk(unsigned char *node);

/* A call: the bubble's node (0xFE6E0, or 0xFBD40 for a mission's spoken ones) with the caller's picture (0x1004A0) and the
 * message window typing the words (0xF8A40) under it. docs/SUBSYSTEMS.md, "The DJ's calls". */
static HudCall g_call;
static ULONG g_call_frame = (ULONG)-1000;

/* A speech bubble's fields past +0x48, its words' past +0x170, and a mission's spoken call's, sit 4 bytes earlier on the US
 * disc (its constructors at 0xFD8B9, its words' step at 0xF8B10 and that call's draw at 0xFB380). */
static DWORD talk_field(const unsigned char *node, int pal_offset)
{
    return *(const DWORD *)(node + pal_offset - (GA(0xFE6E0) != 0xFE6E0 ? 4 : 0));
}

/* Whether a talk's words have a page with a question to answer. */
static int asks_question(const unsigned char *words)
{
    const unsigned char *const pages = *(const unsigned char *const *)(words + 0x50);
    const DWORD count = *(const DWORD *)(words + 0x158); /* how many */
    for (DWORD i = 0; i < count && i < 64; i++)
        if (*(const DWORD *)(pages + i * 0x114u + 0x100) == 1)
            return 1;
    return 0;
}

/* Shows a call on ReJet's strip: who is calling, and their picture, are from its portrait `face`; a match's box (c->match)
 * has the DJ's in its own model. */
static void call_shown(HudCall *c, unsigned char *face)
{
    const ULONG f = d3d_frame();
    c->caller = c->match ? 19 : *(const int *)(face + 0x44);
    c->picture = g_call.picture;
    if (hud_logging() && strcmp(c->text, g_call.text))
        log_printf("hud: call from picture %d, frame %lu: %s\n", c->caller, f, c->text);
    if (!c->picture || c->caller != g_call.caller || f - g_call_frame > 30) { /* its picture, from the draw that would have used it */
        g_dropped_tex = NULL;
        g_drop_draws = c->match ? 4 : 2;
        ((void(__fastcall *)(void *, void *, int))(UINT_PTR)(*(DWORD **)face)[3])(face, NULL, 0);
        g_drop_draws = 0;
        if (g_dropped_tex && IDirect3DBaseTexture9_GetType(g_dropped_tex) != D3DRTYPE_TEXTURE)
            g_dropped_tex = NULL;
        if (g_dropped_tex)
            IDirect3DBaseTexture9_AddRef(g_dropped_tex);
        if (g_call.picture)
            IDirect3DBaseTexture9_Release((IDirect3DBaseTexture9 *)g_call.picture);
        c->picture = g_dropped_tex;
        g_dropped_tex = NULL;
    }
    g_call = *c;
    g_call_frame = f;
}

/* If ReJet's strip shows the call held by `bubble`, takes it in and returns 1: the game's is then left out. The rest
 * stay the game's own: talks with a question to answer, and Japanese. */
static int read_call(unsigned char *bubble, int before)
{
    unsigned char *face = NULL, *words = NULL;
    const unsigned char *page;
    HudCall c;
    DWORD state;
    int n = 0;
    if (hud_style_now() != 2 || d3d_split_screen() || photo_active())
        return 0;
    for (unsigned char *k = *(unsigned char **)(bubble + 0x28); k && n < 16; k = *(unsigned char **)(k + 0x30), n++) {
        DWORD draw = (*(DWORD **)k)[3];
        if (draw == GA(0x1004A0))
            face = k;
        else if (draw == GA(0xF8A40) && !(*(const DWORD *)(k + 0x48) & 0x40000000u))
            words = k;
    }
    if (!words) /* not made yet, or already gone: the bubble outlives its words by a few frames */
        return before >= 0 ? before : face != NULL;
    if (!face || !*(const unsigned char *const *)(words + 0x50) || (talk_field(words, 0x1A4) && asks_question(words)))
        return 0;
    state = *(const DWORD *)(words + 0x170);
    if (state == 6) /* a question */
        return 0;
    if (state < 1 || state > 4) /* starting, or closing: nothing to read, and the strip is on its way */
        return before != 0;
    page = *(const unsigned char *const *)(words + 0x50) + *(const DWORD *)(words + 0x15C) * 0x114u;
    memset(&c, 0, sizeof c);
    /* state 1 waits to start the next page: the last one's letters may still be there */
    if (!hudkit_call_text(page, state == 1 ? NULL : words + 0x54, c.text, c.marked, sizeof c.text, &c.shown))
        return 0;
    c.button = talk_field(words, 0x1A4) && state == 4;
    call_shown(&c, face);
    return 1;
}

/* A match's calls (the DJ's in VS Mode; draw 0xFAF20): a bubble whose words, all on one line, run through a slim box from
 * the right, over static. Its line is number +0x80 of the table at 0x25F158, 20 bytes each (+0 its kind, 3 made of two;
 * +0x10 the text), and +0xBC the text as the game made it up. Every one is short enough to show whole. */
static int read_match_call(unsigned char *bubble, int before)
{
    const char *const made = (const char *)(UINT_PTR)talk_field(bubble, 0xBC);
    const unsigned char *const lines = *(const unsigned char *const *)(UINT_PTR)GA(0x25F158);
    const DWORD at = talk_field(bubble, 0x80);
    char line[256];
    HudCall c;
    if (hud_style_now() != 2 || photo_active())
        return 0;
    if (!made || !lines || at >= 100) /* between two calls */
        return before > 0;
    {
        const char *raw = *(const char *const *)(lines + at * 20 + 0x10);
        int whole = raw && hudkit_match_text(raw, made, line, sizeof line);
        for (int i = 0; raw && !whole && i < 100 && *(const int *)(lines + at * 20) == 3; i++) { /* a flag taken, and how many are left */
            const char *more = *(const char *const *)(lines + i * 20 + 0x10);
            char both[256];
            if (more && *more && *(const int *)(lines + i * 20) == 0 && strlen(raw) + strlen(more) < sizeof both) {
                snprintf(both, sizeof both, "%s%s", raw, more);
                whole = hudkit_match_text(both, made, line, sizeof line);
            }
        }
        memset(&c, 0, sizeof c);
        if (!hudkit_call_text((const unsigned char *)(whole ? line : made), NULL, c.text, c.marked, sizeof c.text, &c.shown))
            return 0; /* no words, or Japanese */
    }
    c.shown = (int)strlen(c.text);
    c.match = *(const float *)(bubble + 0xB4 - (GA(0xFE6E0) != 0xFE6E0 ? 4 : 0)) < 300 ? 2 : 1;
    call_shown(&c, bubble);
    return 1;
}

/* The same, keeping to what was decided for this bubble, so the game's never shows for a moment as a call comes or goes. */
static int take_call(unsigned char *bubble, int match)
{
    static struct { const unsigned char *bubble; ULONG frame; int taken; } seen[4]; /* a banner's can be up with a call's */
    const ULONG f = d3d_frame();
    int k = 0, before = -1;
    for (int i = 0; i < 4; i++) {
        if (seen[i].bubble == bubble && f - seen[i].frame <= 2) {
            k = i, before = seen[i].taken;
            break;
        }
        if (seen[i].frame < seen[k].frame)
            k = i;
    }
    seen[k].bubble = bubble;
    seen[k].frame = f;
    seen[k].taken = match ? read_match_call(bubble, before) : read_call(bubble, before);
    if (hud_logging() && seen[k].taken != before)
        log_printf("hud: talk box %p is %s, frame %lu\n", (const void *)bubble, seen[k].taken ? "ReJet's" : "the game's", f);
    return seen[k].taken;
}

/* The same for a speech bubble (kind 1 at +0x80): its words in `t`. The game keeps its timing, its typing and what it waits
 * for; a question's answers are over the bubble, on ReJet's band (loadscreens.c). */
static int read_talk(const unsigned char *bubble, HudTalk *t)
{
    static HudTalk last; /* once a page is done the game moves on from it before the words have faded */
    const unsigned char *words = NULL, *page;
    DWORD state;
    int n = 0;
    if (hud_style_now() != 2 || d3d_split_screen() || photo_active() || talk_field(bubble, 0x80) != 1 ||
        !*(const int *)(UINT_PTR)GA(0x258818)) /* Japanese */
        return 0;
    memset(t, 0, sizeof *t);
    t->bubble = bubble;
    t->button = talk_field(bubble, 0x7C) != 0;
    for (unsigned char *k = *(unsigned char *const *)(bubble + 0x28); k && n < 16; k = *(unsigned char **)(k + 0x30), n++)
        if ((*(DWORD **)k)[3] == GA(0xF8A40))
            words = k;
    if (!words || !*(const unsigned char *const *)(words + 0x50))
        return 1;
    state = *(const DWORD *)(words + 0x170);
    if (state < 2 || state > 7)
        return 1;
    if (state >= 6) {
        if (last.bubble == bubble) {
            memcpy(t->text, last.text, sizeof t->text);
            memcpy(t->marked, last.marked, sizeof t->marked);
            t->shown = (int)strlen(t->text);
        }
    }
    else {
        page = *(const unsigned char *const *)(words + 0x50) + *(const DWORD *)(words + 0x15C) * 0x114u;
        if (!hudkit_call_text(page, words + 0x54, t->text, t->marked, sizeof t->text, &t->shown) && *page)
            return 0;
        if (hud_logging() && strcmp(t->text, last.text))
            log_printf("hud: speech bubble, frame %lu: %s\n", d3d_frame(), t->text);
        last = *t;
    }
    t->fade = state == 7 ? (float)(talk_field(words, 0x1A0) & 0xFF) / 255 : 1;
    return 1;
}

/* The caption with the speaker's name, in the lower black bar: a message window in a bubble of its own (with nothing to
 * see), which is beside the speech bubble and before it in the tree. ReJet has the name on the bubble, where it's being
 * read already. */
static int is_caption(const unsigned char *node)
{
    return (*(DWORD *const *)node)[3] == GA(0xF8A40) && *(const char *const *)(node + 0x50) &&
           !strncmp(*(const char *const *)(node + 0x50) + *(const DWORD *)(node + 0x15C) * 0x114u, "$x320$n$x", 9);
}

static int caption_name(const unsigned char *node, char *out, int cap)
{
    char plain[64];
    return hudkit_message_text(*(const unsigned char *const *)(node + 0x50) + *(const DWORD *)(node + 0x15C) * 0x114u, plain, sizeof plain) &&
           hudkit_talk_name(plain, out, cap);
}

/* The first child of `parent` that `want` picks, or NULL. */
static const unsigned char *child(const unsigned char *parent, int (*want)(const unsigned char *))
{
    const unsigned char *k = parent ? *(const unsigned char *const *)(parent + 0x28) : NULL;
    for (int n = 0; k && n < 64; k = *(const unsigned char *const *)(k + 0x30), n++)
        if (!(*(const DWORD *)(k + 4) & 0x40000) && want(k))
            return k;
    return NULL;
}

static int holds_caption(const unsigned char *node)
{
    return (*(DWORD *const *)node)[3] == GA(0xFE6E0) && child(node, is_caption);
}

static int take_talk(const unsigned char *bubble)
{
    static HudTalk t;
    static const void *named; /* its caption goes first: the name stays until the bubble does */
    static char last[sizeof t.name];
    static ULONG frame;
    const unsigned char *caption;
    char name[sizeof t.name];
    if (!read_talk(bubble, &t))
        return 0;
    if (named != bubble || d3d_frame() - frame > 2)
        last[0] = 0;
    named = bubble, frame = d3d_frame();
    caption = child(*(const unsigned char *const *)(bubble + 0x24), holds_caption);
    if (caption && (caption = child(caption, is_caption)) != NULL && caption_name(caption, name, sizeof name))
        memcpy(last, name, sizeof name);
    memcpy(t.name, last, sizeof last);
    return menu_talk_box(&t);
}

static int is_talk_bubble(const unsigned char *node)
{
    static HudTalk t;
    return (*(DWORD *const *)node)[3] == GA(0xFE6E0) && read_talk(node, &t);
}

/* Whether the node is the caption of a bubble ReJet draws. Once A is pressed its page is over, with nothing to tell it by,
 * but it takes half a second more to fade: one that was taken stays so until it's gone (the user saw it flash). */
static int caption_taken(const unsigned char *node, DWORD draw)
{
    static const unsigned char *taken;
    static ULONG frame;
    const ULONG f = d3d_frame();
    const int before = taken == node && f - frame <= 2;
    const unsigned char *const holder = *(const unsigned char *const *)(node + 0x24);
    char name[sizeof((HudTalk *)0)->name];
    if (draw != GA(0xF8A40) || hud_style_now() != 2 || photo_active() || d3d_split_screen())
        return 0;
    if (!is_caption(node)) {
        if (!before)
            return 0;
    }
    else if (!caption_name(node, name, sizeof name) ||
             !(before || (holder && child(*(const unsigned char *const *)(holder + 0x24), is_talk_bubble))))
        return 0;
    if (hud_logging() && !before)
        log_printf("hud: %s's name is on the bubble, frame %lu\n", name, f);
    taken = node, frame = f;
    return 1;
}

/* Whether the node is part of someone joining, which ReJet draws (menu.c): the banner that says so, its button (a child of
 * the same parent), and the caption with the speaker's name at the bottom, which would say it twice. */
static HudJoin g_join;
static ULONG g_join_frame = (ULONG)-1000;

static int join_taken(const unsigned char *node, DWORD draw)
{
    static const unsigned char *parent, *banner, *caption;
    static ULONG banner_frame, caption_frame;
    const DWORD state = draw == GA(0xF8A40) ? *(const DWORD *)(node + 0x170) : 0;
    if (hud_style_now() != 2 || d3d_split_screen() || photo_active() || !*(const int *)(UINT_PTR)GA(0x258818)) /* Japanese */
        return 0;
    /* once A is pressed the page is over, but the game fades its words for half a second more */
    if (banner && node == banner && draw == GA(0xF8A40) && d3d_frame() - banner_frame <= 2 && state >= 6) {
        banner_frame = d3d_frame();
        return 1;
    }
    if (draw == GA(0xF8A40) && (*(const DWORD *)(node + 0x48) & 0x40000000u) && state >= 2 && state <= 7) {
        const unsigned char *pages = *(const unsigned char *const *)(node + 0x50);
        HudJoin j;
        char text[256];
        unsigned char marked[256];
        int shown;
        if (!pages || !hudkit_call_text(pages + *(const DWORD *)(node + 0x15C) * 0x114u, NULL, text, marked, sizeof text, &shown) ||
            !hudkit_joined(text, j.name, sizeof j.name, j.rest, sizeof j.rest) || banner_is_objective(node + 0x54, state >= 3) > 0)
            return 0;
        j.button = state == 4;
        if (hud_logging() && d3d_frame() - g_join_frame > 60)
            log_printf("hud: %s joins, frame %lu\n", j.name, d3d_frame());
        parent = *(const unsigned char *const *)(node + 0x24);
        banner = node, banner_frame = d3d_frame();
        g_join = j;
        if (state < 7) /* closing: ReJet's goes at once */
            g_join_frame = d3d_frame();
        return 1;
    }
    if (draw == GA(0xF8A40) && !strncmp((const char *)node + 0x54, "$x320$n$x", 9) && /* the caption's place */
        (d3d_frame() - g_join_frame <= 40 || (node == caption && d3d_frame() - caption_frame <= 2))) { /* the scene's: it outlasts the banner */
        caption = node, caption_frame = d3d_frame();
        return 1;
    }
    if (d3d_frame() - g_join_frame > 40) /* past the banner's own fade */
        return 0;
    if (*(const DWORD *)node == GA(0x1D2338))
        return *(const unsigned char *const *)(node + 0x24) == parent;
    return 0;
}

int hud_join(HudJoin *out)
{
    *out = g_join;
    return d3d_frame() - g_join_frame <= 2;
}

int hud_call(HudCall *out)
{
    *out = g_call;
    return d3d_frame() - g_call_frame <= 8; /* one call may follow another at once */
}

/* The game's item slot (0x10A590), with its draws dropped while the ReJet HUD shows the item. Leaving it out of the HUD
 * walk isn't enough: in split screen player 1's is drawn only through a deferred 3D list (0x5F0D0, 0x1080A0, 0x46EF0).
 * This was told from the return addresses on the stack until 2026-12-30, and ones left over from the slot's last draw
 * took the DJ's picture and bubble with it in races. */
typedef void(__fastcall *ItemSlotFn)(void *self, void *edx_unused, int pass);
static ItemSlotFn g_item_slot;

static void __fastcall item_slot_draw(void *self, void *edx, int pass)
{
    g_drop_draws = hud_style_now() == 2;
    g_item_slot(self, edx, pass);
    g_drop_draws = 0;
}

/* The size of the design for the graffiti spot a player's by, 0 to 4, as the game's marker picks it (0x101300): at +0xFC0
 * of the character (player_combo says how that's found). -1 if there's none. */
static int spot_size(int index)
{
    typedef unsigned char *(__fastcall * FindFn)(void *manager, void *edx_unused, int id);
    unsigned char *manager = *(unsigned char *const *)(UINT_PTR)GA(0x236580), *player, *found, *body = NULL;
    int size;
    if (manager && index >= 0 && (player = ((FindFn)(UINT_PTR)GA(0x12890))(manager, NULL, index)) != NULL &&
        (found = ((FindFn)(UINT_PTR)GA(0x12890))(manager, NULL, *(const int *)(player + 0x16B8))) != NULL)
        body = *(unsigned char *const *)(found + 0x24);
    if (!body)
        return -1;
    size = *(const int *)(body + 0xFC0);
    return size == 5 ? 2 : size >= 0 && size < 5 ? size : -1;
}

/* The icon over someone you can talk to (0x1017A0, kind 1 at +0x60), by a graffiti spot, with the design's size (kind 0),
 * or on a save point, asking for Start (kind 2): ReJet draws its own where the game's would have been, with the game's own
 * movement. */
static int talk_icon(unsigned char *node)
{
    float place[9];
    const DWORD kind = *(const DWORD *)(node + 0x60);
    const int size = kind == 0 ? spot_size(*(const int *)(node + 0x90)) : -1;
    if (kind > 2 || (kind == 0 && size < 0) || hud_style_now() != 2 || !menu_talk_icon(NULL))
        return 0;
    d3d_dropped_place(place); /* forget any older one */
    g_drop_draws = kind == 0 ? 5 : 3; /* the size bubble's model starts with a speck that doesn't move as the bubble does */
    ((NodeDraw)(UINT_PTR)GA(0x1017A0))(node, NULL, 0);
    g_drop_draws = 0;
    if (d3d_dropped_place(place))
        switch (kind) {
        case 0: menu_size_icon(place, size); break;
        case 1: menu_talk_icon(place); break;
        default: menu_start_icon(place); break;
        }
    return 1;
}

void hud_install(void)
{
    DWORD *slot = (DWORD *)(UINT_PTR)GA(0x1D5E34), old; /* vtable 0x1D5E28, slot 3 */
    if (*slot != GA(0x10A590)) {
        log_printf("hud: the item slot's vtable isn't as expected; the game's item slot stays\n");
        return;
    }
    g_item_slot = (ItemSlotFn)(UINT_PTR)*slot;
    VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &old);
    *slot = (DWORD)(UINT_PTR)item_slot_draw;
    VirtualProtect(slot, sizeof *slot, old, &old);
}

/* Players' trees walked this frame and the last: how many players there are, even where two viewports would share a
 * slot (a three-player layout with a full-width half, hudkit_viewport_player). */
static ULONG g_trees_frame;
static int g_trees_now, g_trees_last;

/* The game's HUD walker (0x11220): the tree is walked once per player per frame, in that player's viewport. */
static void __fastcall hud_draw_tree(unsigned char *node)
{
    static int depth;
    if (depth++ == 0) {
        unsigned long x, y, w, h, sw, sh;
        int p;
        static int logged[HUD_PLAYERS + 1];
        d3d_viewport(&x, &y, &w, &h, &sw, &sh);
        /* in split screen a tree also draws over the whole screen (the race's shared pieces): not player 1's */
        p = hudkit_hud_slot(d3d_split_screen(), x, y, w, h, sw, sh, HUD_PLAYERS);
        if (d3d_frame() != g_trees_frame) {
            g_trees_last = g_trees_now;
            g_trees_now = 0;
            g_trees_frame = d3d_frame();
        }
        if (p < HUD_PLAYERS)
            g_trees_now++;
        g_pl = &g_players[p];
        if (!logged[p]) {
            logged[p] = 1;
            log_printf("hud: %s%d's HUD drawn in viewport %lu,%lu %lux%lu, frame %lu\n", p < HUD_PLAYERS ? "player " : "shared ",
                       p + 1, x, y, w, h, d3d_frame());
        }
        g_pl->vp_x = x, g_pl->vp_y = y, g_pl->vp_w = w, g_pl->vp_h = h;
        g_pl->seen_frame = d3d_frame();
    }
    hud_draw_tree_walk(node);
    if (--depth == 0)
        g_pl = &g_players[0];
}

/* The score boxes (0x10D480): four entries of 0x104 bytes from +0x130: the box's model, the face's (+4), the face (+8), the
 * score (+0x10), whose it is (+0x14: 1 to 4 a player, 5 and 7 a rival) and its side (+0x18). +0x460 is where they go (1 and
 * 2 the middle, 0 and 3 the bottom) and +0x46C 2 once they're up. */
static HudScores g_scores;
static ULONG g_scores_frame = (ULONG)-1000;

static int read_scores(const unsigned char *node)
{
    const int place = *(const int *)(node + 0x460);
    HudScores s = {0};
    if (*(const int *)(node + 0x46C) != 2)
        return 0;
    s.middle = place == 1 || place == 2;
    for (int i = 0; i < 4; i++) {
        const unsigned char *e = node + 0x130 + 0x104 * i;
        const int whose = *(const int *)(e + 0x14);
        if (!*(const DWORD *)e || !*(const DWORD *)(e + 4) || !whose)
            continue;
        s.p[s.n].player = whose >= 1 && whose <= 4 ? whose - 1 : -1;
        s.p[s.n].face = *(const int *)(e + 8);
        s.p[s.n].score = *(const int *)(e + 0x10);
        s.p[s.n++].team = *(const int *)(e + 0x18);
    }
    g_scores = s;
    g_scores_frame = d3d_frame();
    return s.n > 0;
}

int hud_scores(HudScores *out)
{
    *out = g_scores;
    return d3d_frame() - g_scores_frame <= 1 && g_scores.n > 0;
}

/* Whether the node is a speech bubble ReJet draws, or one of its parts, which come after it in the tree. */
static int bubble_taken(unsigned char *node, DWORD draw)
{
    static const unsigned char *taken;
    static ULONG taken_frame; /* only for this frame: once the bubble is gone, another node may get its address */
    if (draw == GA(0xFE6E0) || draw == GA(0xFBD40) || draw == GA(0xFAF20)) {
        taken = take_call(node, draw == GA(0xFAF20)) || (draw == GA(0xFE6E0) && take_talk(node)) ? node : NULL;
        taken_frame = d3d_frame();
        return taken != NULL;
    }
    return taken && taken_frame == d3d_frame() && (draw == GA(0x1004A0) || draw == GA(0xF8A40) || *(DWORD *)node == GA(0x1D2338) /* its button */) &&
           *(const unsigned char *const *)(node + 0x24) == taken;
}

/* While the game is on hold (a controller lost, for one) it walks the same tree with other methods: `slot` 6, 12 or 15,
 * most of which draw nothing, but a bubble's draw it as ever (slot 3). */
static void hud_draw_held(unsigned char *node, int slot)
{
    for (; node; node = *(unsigned char **)(node + 0x30)) {
        const DWORD *methods = *(const DWORD **)node;
        if (!(*(DWORD *)(node + 4) & 0x40000) && !bubble_taken(node, methods[3]) && !join_taken(node, methods[3]) &&
            !caption_taken(node, methods[3])) {
            ((MatrixFn)(UINT_PTR)GA(0x1BB480))();
            ((NodeDraw)(UINT_PTR)methods[slot])(node, NULL, 0);
            ((MatrixFn)(UINT_PTR)GA(0x1BB510))();
        }
        if (*(unsigned char **)(node + 0x28))
            hud_draw_held(*(unsigned char **)(node + 0x28), slot);
    }
}

static void __fastcall hud_draw_held6(unsigned char *node) { hud_draw_held(node, 6); }
static void __fastcall hud_draw_held12(unsigned char *node) { hud_draw_held(node, 12); }
static void __fastcall hud_draw_held15(unsigned char *node) { hud_draw_held(node, 15); }

static void __fastcall hud_draw_tree_walk(unsigned char *node)
{
    if (g_hide < 0) {
        int ch = env_char("REJET_HUDHIDE");
        g_hide = ch == 'c' ? 2 : ch == '1';
    }
    for (; node; node = *(unsigned char **)(node + 0x30)) {
        if (!(*(DWORD *)(node + 4) & 0x40000)) {
            DWORD draw = (*(DWORD **)node)[3];
            if (draw == (DWORD)(UINT_PTR)item_slot_draw)
                draw = GA(0x10A590);
            note(draw, node);
            log_values(draw, node);
            log_active(draw);
            log_message(draw, node);
            if (draw == GA(0xF8A40) &&
                hudkit_talk_box_showing(*(const DWORD *)(node + 0x48), *(const DWORD *)(node + 0x170)))
                g_talk_frame = d3d_frame(); /* the DJ's call and other talk boxes: bottom left, where ReJet's area is */
            /* the DJ's spoken calls are another object: its bubble model at +0x94, state +0x98 (3 to 5 while up) */
            if (draw == GA(0xFBD40) && talk_field(node, 0x98) - 3 <= 2 && talk_field(node, 0xB8))
                g_talk_frame = d3d_frame();
            log_soul_nodes(draw, node);
            int skip = (g_hide == 1 || photo_active()) && draw >= HUD_CODE_START && draw < HUD_CODE_END; /* photo mode: no HUD */
            /* photo mode: no talk boxes either (Roboy's line stayed up, 2026-12-22): the message window, its bubble and
             * the node that holds them, which live outside the HUD module */
            if (photo_active() && (draw == GA(0xF8A40) || draw == GA(0xFE6E0) || draw == GA(0x46540) || draw == GA(0xFBD40) || draw == GA(0xFAF20) ||
                                   draw == GA(0xFA1D0) || gamemenus_news_method(draw)))
                skip = 1;
            if (bubble_taken(node, draw) || join_taken(node, draw) || caption_taken(node, draw))
                skip = 1;
            if (draw == GA(0x10D480) && hud_style_now() == 2 && menu_scores_ready() && read_scores(node))
                skip = 1;
            if (draw == GA(0x10DEA0)) { /* speed: current (+0x1D0, clamped) over the maximum (+0x1D4), as its update (0x10DDA0) */
                float top = *(const float *)(node + 0x1D4);
                g_values.speed = top > 0 ? *(const float *)(node + 0x1D0) / top : 0;
                g_values.show_speed = (player_flags(*(const int *)(node + 0x1D8)) & 0x2000000u) != 0;
            }
            if (draw == GA(0x106AD0)) { /* health: quads over the background (+0x48..+0x60): the character's
                                     * maximum (+0xA8..+0xC0) and the current health (+0x108..+0x120) */
                float bg = *(const float *)(node + 0x60) - *(const float *)(node + 0x48);
                float top = *(const float *)(node + 0xC0) - *(const float *)(node + 0xA8);
                float now = *(const float *)(node + 0x120) - *(const float *)(node + 0x108);
                g_values.health_max = bg > 0 ? top / bg : 0;
                g_values.health = bg > 0 ? now / bg : 0;
                g_values.show_health = (player_flags(*(const int *)(node + 0x2B4)) & 0x80000000u) != 0;
                g_values_frame = d3d_frame();
                {
                    int index = *(const int *)(node + 0x2B4);
                    g_pl->index = index;
                    log_stats(index);
                    player_tools(index);
                    /* with any HUD, Classic too: the achievements count combos and tags from these */
                    g_values.score = player_stat(index, 6);
                    g_values.trick_points = player_stat(index, 0xD);
                    g_values.trick_mult = player_stat(index, 0xE);
                    player_combo(index, &g_pl->combo_sum, &g_values.combo_tricks, &g_values.trick_total);
                    g_values.tricks = player_stat(index, 0xA);
                    if (d3d_frame() % 30 == 0) { /* walks the stage's tag spots: twice a second is plenty */
                        stage_tags(&g_values.tags_done, &g_values.tags_total);
                        save_point_tags(&g_values.save_tags_done, &g_values.save_tags);
                        g_area_tags_total = g_values.tags_total;
                        g_tags_frame = d3d_frame();
                    }
                }
            }
            else if (draw == GA(0x10E680)) { /* cans held, and the cap */
                g_values.cans = *(const int *)(node + 0xB8);
                g_values.cans_max = *(const int *)(node + 0xD8);
                g_values.show_cans = (player_flags(*(const int *)(node + 0x100)) & 0x4000000u) != 0;
            }
            if (draw == GA(0x1009F0)) { /* the combo popup: its fade (+0x114), slide-in (+0x118) and the total's fade (+0x11C) */
                g_values.combo_fade = player_flags(*(const int *)(node + 0x120)) & 0x100u ? *(const float *)(node + 0x114) : 0;
                g_values.combo_slide = *(const float *)(node + 0x118);
                g_values.combo_total_fade = *(const float *)(node + 0x11C);
                g_combo_frame = d3d_frame();
            }
            else if (draw == GA(0x102940)) { /* "N TRICKS": fade +0x134, slide-in +0x13C */
                g_values.tricks_fade =
                    player_flags(*(const int *)(node + 0x138)) & 0x20000000u ? *(const float *)(node + 0x134) : 0;
                g_values.tricks_slide = *(const float *)(node + 0x13C);
                g_tricks_frame = d3d_frame();
            }
            else if (draw == GA(0x104AD0)) { /* a tag done ("5/16"): fade +0x134 */
                g_values.tag_fade = *(const float *)(node + 0x134);
                if (hudkit_tags_current(g_tags_frame, (ULONG)g_stage_frame) &&
                    hudkit_tag_popup_is_area(*(const int *)(node + 0x4C), g_area_tags_total)) {
                    g_values.tags_done = *(const int *)(node + 0x48); /* its numbers: the counter updates at once */
                    g_values.tags_total = *(const int *)(node + 0x4C);
                }
                g_tag_frame = d3d_frame();
            }
            else if (draw == GA(0x1054D0)) { /* a graffiti soul picked up: its number (+0x11C, its own player's stat
                                          * 0xB + 1). The game shows it on and off through the pickup's camera spin
                                          * (flag 0x100000); ReJet shows "GET No. N" for
                                          * as long as the node lives */
                if (*(const int *)(node + 0x11C) > 0) {
                    ULONG f = d3d_frame();
                    unsigned k = 0, oldest = 0;
                    while (k < 4 && g_souls[k].node != node)
                        k++;
                    if (k < 4 && g_souls[k].retired && f - g_souls[k].last <= 600) { /* an older popup: ignore it */
                        g_souls[k].last = f;
                        k = 4 + 1;
                    }
                    else if (k == 4 || f - g_souls[k].last > 600) { /* a new popup (a node unseen for 10 s is a new one) */
                        for (k = 0; k < 4; k++)
                            if (g_souls[k].last < g_souls[oldest].last)
                                oldest = k;
                        k = oldest;
                        for (unsigned j = 0; j < 4; j++) /* a newer pickup retires the older popups */
                            g_souls[j].retired = 1;
                        g_souls[k].node = node;
                        g_souls[k].retired = 0;
                        g_souls[k].first = f;
                    }
                    if (k < 4) {
                        g_souls[k].last = f;
                        g_souls[k].soul = *(const int *)(node + 0x11C);
                        g_souls[k].state = *(const int *)(node + 0x128);
                    }
                }
            }
            else if (draw == GA(0x10F640)) { /* the race timer (update 0x10F540): seconds, a float at +0x84; hidden
                                          * while +0x48 has bit 31; mode +0x160 */
                int mode = *(const int *)(node + 0x160);
                g_values.race_time = *(const DWORD *)(node + 0x48) & 0x80000000u ? -1 : *(const float *)(node + 0x84);
                if (mode != g_values.race_mode)
                    log_printf("hud: race timer mode %d -> %d at %.2f s\n", g_values.race_mode, mode, g_values.race_time);
                g_values.race_mode = mode;
                g_race_frame = d3d_frame();
            }
            else if (draw == GA(0xF8A40) && hud_style_now() == 2 && (*(const DWORD *)(node + 0x48) & 0x40000000u)) {
                DWORD state = *(const DWORD *)(node + 0x170);
                char line[sizeof g_objective];
                int objective = state >= 2 && state <= 7 ? banner_is_objective(node + 0x54, state >= 3) : 0;
                if (objective < 0) /* nothing typed yet: which it is isn't known, and there's nothing to see */
                    skip = 1;
                else if (objective && hudkit_message_text(node + 0x54, line, sizeof line)) {
                    if (InterlockedExchange(&g_objective_clear, 0) ||
                        strncmp(line, g_objective, strlen(g_objective))) /* not this line typed further */
                        g_objective_frame = d3d_frame();
                    if (strcmp(line, g_objective))
                        memcpy(g_objective, line, sizeof line);
                    skip = 1;
                }
            }
            else if (draw == GA(0x104FF0) && hud_style_now() == 2) { /* a trick's name: Velocity draws it in its own
                                                                       * lettering when it converts to ASCII */
                const unsigned char *player = *(const unsigned char *const *)(node + 0x24);
                float fade = *(const float *)(node + 0x60);
                const unsigned char *str = trick_string(node);
                char name[64];
                if (player && (*(const DWORD *)(player + 0x16AC) & 0x10000000u) && fade != 0 && str &&
                    hudkit_trick_ascii(str, name, sizeof name)) {
                    ULONG f = d3d_frame();
                    unsigned k = 0, oldest = 0;
                    while (k < 4 && !(g_tricks[k].node == node && f - g_tricks[k].last <= 2))
                        k++;
                    if (k == 4) { /* a new name (or a node back after a gap) */
                        for (k = 0; k < 4; k++)
                            if (g_tricks[k].last < g_tricks[oldest].last)
                                oldest = k;
                        k = oldest;
                        g_tricks[k].node = node;
                        g_tricks[k].first = f;
                    }
                    if (strcmp(g_tricks[k].name, name)) { /* the node now shows another trick: it is the newest */
                        memcpy(g_tricks[k].name, name, sizeof name);
                        g_tricks[k].first = f;
                    }
                    g_tricks[k].last = f;
                    g_tricks[k].fade = fade < 0 ? 0 : fade > 1 ? 1 : fade;
                    g_tricks[k].slide = *(const float *)(node + 0x64);
                    skip = 1;
                }
            }
            /* HUD: ReJet draws its own health, cans and speed meter (menu.c) */
            /* 0x10A590: the item slot; its boost icon (from 10 cans) is in ReJet's cans meter, a pickup is the game's */
            int item_hidden = 1;
            if (draw == GA(0x10A590)) { /* the item slot: 0 boost, 1-8 the pickups, then the ball (hudkit_item_icon) */
                int state = *(const int *)(node + 0x8C), shown = *(const int *)(node + 0x7C);
                float fade = *(const float *)(node + 0x94);
                g_values.item = hudkit_item_icon(state, *(const int *)(node + 0x74), shown, *(const int *)(node + 0x80));
                g_values.item_spinning = state == 8;
                g_values.item_fade = fade < 0 ? 0 : fade > 1 ? 1 : fade;
                g_item_frame = d3d_frame();
                /* Velocity draws it itself; Refined shows boost in its own meter and leaves a pickup to the game */
                item_hidden = (hud_style_now() == 2 && (state == 8 || hud_item_drawn(g_values.item))) ||
                              hudkit_item_slot_hidden(state, shown); /* the spin is always ReJet's */
                if (!g_values.item_spinning && g_values.item != g_pl->logged_item && g_values.item > 0)
                    log_printf("hud: item slot shows pickup %d, frame %lu\n", g_values.item, d3d_frame());
                g_pl->logged_item = g_values.item_spinning ? -2 : g_values.item;
            }
            else if (draw == GA(0x1037D0)) { /* the race position: stat 8 at +0x48, 1 = first */
                int place = *(const int *)(node + 0x48);
                if (place != g_values.race_place)
                    log_printf("hud: race position %d, frame %lu\n", place, d3d_frame());
                g_values.race_place = place;
                g_place_frame = d3d_frame();
            }
            else if (draw == GA(0x104500)) { /* the lap: stat 9 (from 1) at +0x48, the race's laps at +0x50 */
                int lap = *(const int *)(node + 0x48), laps = *(const int *)(node + 0x50);
                if (lap != g_values.race_lap || laps != g_values.race_laps)
                    log_printf("hud: race lap %d of %d, frame %lu\n", lap, laps, d3d_frame());
                g_values.race_lap = lap;
                g_values.race_laps = laps;
                g_lap_frame = d3d_frame();
            }
            /* 0x1009F0, 0x102940, 0x104AD0, 0x1054D0: the combo, tricks, tag and soul popups, redrawn by ReJet */
            if (hud_style_now() >= 1 &&
                (draw == GA(0x106AD0) || draw == GA(0x10E680) || draw == GA(0x10DEA0) || (draw == GA(0x10A590) && item_hidden) || draw == GA(0x1009F0) ||
                 draw == GA(0x102940) || draw == GA(0x104AD0) || draw == GA(0x1054D0) || draw == GA(0x10F640) ||
                 draw == GA(0x10B170) || /* Jet Technique's score: stat 6, the one ReJet's HUDs show */
                 (hud_style_now() == 2 && (draw == GA(0x1037D0) || draw == GA(0x104500))))) /* position, lap */
                skip = 1;
            if (g_hide == 2) { /* research: from frame 4200, hide HUD_METHODS[k] for 480 frames each, then none */
                static int last = -1;
                ULONG f = d3d_frame();
                int k = f < 4200 ? 6 : (int)((f - 4200) / 480) % 7;
                if (k != last)
                    log_printf("hud: cycle now hides %s %08lX\n", k < 6 ? "method" : "nothing", k < 6 ? GA(HUD_METHODS[k]) : 0);
                last = k;
                skip = k < 6 && draw == GA(HUD_METHODS[k]);
            }
            if (!skip) {
                ((MatrixFn)(UINT_PTR)GA(0x1BB480))();
                g_hud_in_draw = (draw >= HUD_CODE_START && draw < HUD_CODE_END) || draw == GA(0x7E2D0); /* or the title */
                if (draw == GA(0x7E2D0)) { /* the title: ReJet's menu goes under the logo */
                    int *state = (int *)(node + 0x44), was = *state;
                    const unsigned char *pads = (const unsigned char *)(UINT_PTR)GA(0x258688); /* just pressed, 0x40 apart */
                    const unsigned char pressed[4] = {pads[0], pads[0x40], pads[0x80], pads[0xC0]};
                    /* our lettering is English: in the game's other languages its own menu, which is translated, stays */
                    const int ours = g_settings.title_menu && *(const int *)(UINT_PTR)GA(0x258818) == 1;
                    if (ours && titlekit_back(was, pressed)) {
                        *state = was = TITLE_STATE_START; /* as its own way in: that state with its clock at 0 */
                        *(int *)(node + 0x4C) = 0;
                        ((void(__cdecl *)(int, int, int))(UINT_PTR)GA(0x119F10))(8, 2, 0); /* the menus' "back" sound */
                    }
                    /* "Press Start" and the menu's rows are the logo's picture plus words: as state 1 the same method
                     * draws the logo alone, at the same frame (+0x5C). Once a row is chosen the game drops the logo itself. */
                    if (ours && menu_title_draw(was, *(const int *)(node + 0x54), *(const int *)(node + 0x74)) &&
                        (was == TITLE_STATE_START || was == TITLE_STATE_MENU))
                        *state = 1;
                    if (ours && was == TITLE_STATE_VIEWS && menu_demo_draw()) {
                        /* the game's badge without its "Please press Start to begin": that part's brightness is at +0x58 */
                        float *bright = (float *)(*(unsigned char ***)(node + 0x7C))[1] + 0x58 / 4, kept = *bright;
                        *bright = 0;
                        ((NodeDraw)(UINT_PTR)draw)(node, NULL, 0);
                        *bright = kept;
                    }
                    else
                        ((NodeDraw)(UINT_PTR)draw)(node, NULL, 0);
                    d3d_clip_sides(0);
                    *state = was;
                }
                else if (draw != GA(0x1017A0) || !talk_icon(node))
                    ((NodeDraw)(UINT_PTR)draw)(node, NULL, 0);
                g_hud_in_draw = 0;
                ((MatrixFn)(UINT_PTR)GA(0x1BB510))();
            }
        }
        if (*(unsigned char **)(node + 0x28))
            hud_draw_tree(*(unsigned char **)(node + 0x28));
    }
}


void hud_stage_opened(const char *xbox_path, const wchar_t *host_path)
{
    int stage = hudkit_stage_from_path(xbox_path);
    int mission = hudkit_mission_from_path(xbox_path);
    if (mission >= 0) {
        InterlockedExchange(&g_objective_clear, 1);
        AcquireSRWLockExclusive(&g_mission_lock);
        if (host_path && hudkit_mission_text_file(xbox_path) && wcscmp(host_path, g_mission_path)) {
            wcsncpy(g_mission_path, host_path, sizeof g_mission_path / sizeof *g_mission_path - 1);
            g_mission_gen++;
        }
        ReleaseSRWLockExclusive(&g_mission_lock);
        if (hud_logging())
            log_printf("hud: mission %04d, frame %lu\n", mission, d3d_frame());
    }
    if (stage >= 0 && InterlockedExchange(&g_stage, stage) != stage) {
        InterlockedExchange(&g_stage_frame, (LONG)d3d_frame());
        memstats_area(stage);
        log_printf("hud: area: stage %02d (%s)\n", stage, xbox_path);
    }
}

static int hud_values_of(HudValues *out, ULONG f);

int hud_style_now(void)
{
    return hudkit_style(g_settings.hud_style, d3d_split_screen()); /* Refined only knows player 1 */
}

int hud_players(void)
{
    ULONG f = d3d_frame();
    int n = 0;
    for (int p = 0; p < HUD_PLAYERS; p++)
        if (f - g_players[p].seen_frame <= 2)
            n = p + 1;
    if (f - g_trees_frame <= 2) /* more trees than slots seen: players sharing a slot, in split screen only */
        n = hudkit_player_count(d3d_split_screen(), n, g_trees_now > g_trees_last ? g_trees_now : g_trees_last);
    return n;
}

void hud_player_viewport(int player, unsigned long *x, unsigned long *y, unsigned long *w, unsigned long *h)
{
    const PlayerHud *q = &g_players[player >= 0 && player <= HUD_PLAYERS ? player : 0];
    *x = q->vp_x, *y = q->vp_y, *w = q->vp_w, *h = q->vp_h;
}

int hud_values(HudValues *out)
{
    return hud_values_for(0, out);
}

int hud_values_for(int player, HudValues *out)
{
    ULONG f = d3d_frame();
    PlayerHud *saved = g_pl;
    int shown;
    g_pl = &g_players[player >= 0 && player <= HUD_PLAYERS ? player : 0];
    shown = hud_values_of(out, f);
    g_pl = saved;
    return shown;
}

static int hud_values_of(HudValues *out, ULONG f)
{
    *out = g_values;
    if (f - g_combo_frame > 2)
        out->combo_fade = out->combo_total_fade = 0;
    if (f - g_tricks_frame > 2)
        out->tricks_fade = 0;
    if (f - g_tag_frame > 2)
        out->tag_fade = 0;
    if (f - g_race_frame > 2)
        out->race_time = -1, out->race_mode = -1;
    if (f - g_place_frame > 2)
        out->race_place = -1;
    if (f - g_lap_frame > 2)
        out->race_lap = out->race_laps = -1;
    if (f - g_item_frame > 2) { /* no item slot seen for this player: in split screen player 1's is drawn only through
                                 * a deferred list outside the HUD walk (2026-12-14). Its item, from the same stat */
        int held = g_pl->index >= 0 ? player_stat(g_pl->index, 0xC) : -1, spinning;
        if (held > 0 && held != g_pl->held)
            g_pl->pickup_frame = f;
        g_pl->held = held;
        out->item = hudkit_item_from_stat(held, f - g_pl->pickup_frame, &spinning);
        out->item_spinning = spinning;
        out->item_fade = 1;
    }
    { /* the newest popup still showing: full while the game's lives, then a 20-frame fade. Its timer stops
       * while the pickup's camera spin hides it, so while it was last seen holding (state < 5) it stays up (10 s cap) */
        int best = -1;
        out->soul_fade = 0;
        for (int k = 0; k < 4; k++) {
            ULONG t = f - g_souls[k].last;
            float fade;
            if (!g_souls[k].node || g_souls[k].retired)
                continue;
            if (g_souls[k].state < 5 && t < 600)
                t = 0;
            fade = t <= SOUL_HOLD ? 1.0f : t < SOUL_HOLD + 20 ? (float)(SOUL_HOLD + 20 - t) / 20.0f : 0;
            if (fade > 0 && (best < 0 || g_souls[k].first > g_souls[best].first)) {
                best = k;
                out->soul_fade = fade;
                out->soul = g_souls[k].soul;
            }
        }
    }
    { /* the newest trick name still showing */
        int best = -1;
        out->trick[0] = 0;
        out->trick_fade = out->trick_slide = 0;
        for (int k = 0; k < 4; k++)
            if (g_tricks[k].node && f - g_tricks[k].last <= 2 && (best < 0 || g_tricks[k].first > g_tricks[best].first))
                best = k;
        if (best >= 0) {
            memcpy(out->trick, g_tricks[best].name, sizeof out->trick);
            out->trick_fade = g_tricks[best].fade;
            out->trick_slide = g_tricks[best].slide;
        }
    }
    out->stage = (int)g_stage;
    if (!hudkit_tags_current(g_tags_frame, (ULONG)g_stage_frame)) /* not walked since entering: the last area's */
        out->tags_done = out->tags_total = out->save_tags_done = out->save_tags = 0;
    out->stage_age = (float)(f - (ULONG)g_stage_frame) / 60.0f;
    if (g_objective_clear)
        out->objective[0] = 0;
    else
        memcpy(out->objective, g_objective, sizeof out->objective);
    out->objective_age = (float)(f - g_objective_frame) / 60.0f;
    out->talking = f - g_talk_frame <= 2;
    return f - g_values_frame <= 2;
}

const HlePatch g_hud_patches[] = {
    {PA(0x11220), (void *)hud_draw_tree, "game::draw node tree (HUD)"},
    {PA(0x11450), (void *)hud_draw_held6, "game::draw node tree, on hold"},
    {PA(0x118B0), (void *)hud_draw_held12, "game::draw node tree, on hold (2)"},
    {PA(0x11AE0), (void *)hud_draw_held15, "game::draw node tree, on hold (3)"},
};
const unsigned g_hud_patch_count = sizeof g_hud_patches / sizeof g_hud_patches[0];
