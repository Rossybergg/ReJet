/* The pure parts of ReJet's debug menu (debugkit.c): no Direct3D or game memory, so the unit tests can run them. */
#pragma once
#include <wchar.h>

/* The unlock: a sequence typed while the ReJet menu is open. Each input is one code; the pad's are DK_* below, a
 * key is its lower-case character. Returns 1 when the last input completes the pad's or the keyboard's sequence. */
enum { DK_LB = 1000, DK_RB, DK_Y, DK_OTHER };
typedef struct DebugUnlock {
    int pad, keys; /* how far into each sequence */
} DebugUnlock;
int debugkit_unlock(DebugUnlock *u, int input);

/* A mission's packed number (high << 16 | low, as the game passes it) as its file's number: mssnABCD.bin has the
 * high part's tens and ones, then the low part's tens and ones (the low part's hundreds digit is a flag that isn't in
 * the name). 0x0001006E is 110. */
int debugkit_mission_file(unsigned long packed);

/* The packed number for a mission file the game hasn't been seen loading: the low part's hundreds flag set, as the
 * game sets it when moving between areas in the story (110, 100, 120 for files 0110, 0100, 0120). */
unsigned long debugkit_mission_packed(int file);

/* A list of mission files ("110,230,100") into out; returns how many (0 if any part isn't a mission's number). */
int debugkit_tour(const char *list, int *out, int cap);

/* Whether an open of `host` (a path on the PC) would change the saves in `udata` (the save folder, with a trailing
 * backslash): a file opened for writing or with a disposition that creates or replaces it, or a folder created (a new
 * save slot). Reading stays allowed. Used once a debug tool has been used: saving is blocked for the session. */
int debugkit_blocks_save(const wchar_t *host, const wchar_t *udata, unsigned long access, unsigned long disposition,
                         unsigned long options);

/* Whether the game-flow object can take an area jump now: a story mission (`mission` packed, its high part, the
 * chapter, 1 or more: the title's own mission, 0090, also reaches state 15, and an exit there froze the game), in
 * play (state 15 in the city, 63 in the Garage, or any other state from 15 that isn't an exit or a wait, 93 to 118),
 * unchanged for half a second, and the only flow object about (a second appears while an area changes). Until then
 * the jump waits. */
int debugkit_jump_ready(unsigned long mission, unsigned long state, unsigned long stable_frames, int other_flow_recent);

/* Areas from the mission files: every mission of an area carries that area's data in its .dat, so the missions of one
 * area have .dat files of the same size (seen: Dogenzaka Hill's are all 448,278 bytes). Groups of 2 or more with a
 * .dat of at least 1 KB (smaller ones are event scenes, 80 bytes) are areas; `files` (mission numbers) and `sizes`
 * go in pairs, any order. Each area's `first` is its lowest mission (the chapter's first visit: the jump goes there).
 * Returns how many, sorted by `first`. */
typedef struct DebugArea {
    int first, count;
    unsigned long size;
} DebugArea;
int debugkit_areas(const int *files, const unsigned long *sizes, int n, DebugArea *out, int cap);

/* The stage of an area's first mission, where confirmed in play (the HUD names it: hudkit_area_name); -1 if not yet. */
int debugkit_known_stage(int first_mission);

/* The player tools (the debug menu's Full health, Full cans and No damage): what to write to the player's stats, from
 * the game's own getter (FUN_00108F00: 1 health, 0 its maximum, 5 cans held, 4 their cap). A stat of -1 means no
 * player; nothing is written then, nor when the value is already there (No damage asks every frame). */
typedef struct DebugPlayerFix {
    int set_health, health; /* write stat 1 = health */
    int set_cans, cans;     /* write stat 5 = cans */
} DebugPlayerFix;
DebugPlayerFix debugkit_player_fix(int health, int health_max, int cans, int cans_max, int want_health, int want_cans,
                                   int no_damage);

/* Whether a player tool asked for at frame `asked` (0: never) is still to be done for a player last done at frame
 * `done`, at frame `now`: once per player, within DEBUG_REQUEST_FRAMES of the ask (every player's HUD draws within a
 * frame, so all of them are reached; one that joins later isn't filled by an old ask). Full health and Full cans
 * filled only the first player drawn in split screen (review 2026-12-14). */
#define DEBUG_REQUEST_FRAMES 30u
int debugkit_request_due(unsigned long asked, unsigned long done, unsigned long now);
