/* Achievements: reads the game's progress and the HUD's numbers, unlocks, and keeps them (achievements.h). */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "d3d/d3d.h"
#include "env.h"
#include "filewhole.h"
#include "flow.h"
#include "kernel.h"
#include "settings.h"
#include "ui/achievements.h"
#include "ui/hud.h"
#include "ui/menu.h"
#include "audio/dsound.h"
#include "disc.h"

/* The game's progress object (FUN_0003B090 loads a save slot into it, FUN_0003B2D0 saves it; docs/ACHIEVEMENTS.md):
 * +0x08 the story's mission (its file's number), +0x14 the characters unlocked, +0xF8 the graffiti designs owned. */
#define PROGRESS GA(0x1F5C50u)
#define SOUL_AREAS GA(0x1FE900u) /* each design's area, -1 for those that aren't a soul's */
#define EVERY 10             /* frames between reads (the combo popups hold 120) */

static CRITICAL_SECTION g_lock;
static AchState g_state;
static AchSnapshot g_snap;
static WCHAR g_file[MAX_PATH];
static int g_ready;
static unsigned char *g_bank; /* the radio DJ's sound bank, read from the player's own game; kept for the sound */
static SfxWave g_sound;
static int g_have_sound;

/* The unlock sound: the DJ's "goal" call, sound 3 in Media\Sounds\SE\se_djk.dat (the user's pick, 2026-12-14). Read
 * from the game the player installed, never shipped. Played by ReJet's mixer, not the game's buffers or CRI ADX. */
#define SOUND_BANK L"\\Media\\Sounds\\SE\\se_djk.dat"
#define SOUND_INDEX 3

static void load_sound(void)
{
    WCHAR path[MAX_PATH];
    HANDLE h;
    DWORD size, got = 0;
    swprintf(path, MAX_PATH, L"%ls" SOUND_BANK, io_disc_dir());
    h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        log_printf("achievements: no unlock sound (can't open the DJ's sound bank)\n");
        return;
    }
    size = GetFileSize(h, NULL);
    if (size != INVALID_FILE_SIZE && size < (16u << 20) && (g_bank = (unsigned char *)malloc(size)) != NULL)
        ReadFile(h, g_bank, size, &got, NULL);
    CloseHandle(h);
    g_have_sound = g_bank && got == size && sfxbank_find(g_bank, got, SOUND_INDEX, &g_sound);
    log_printf("achievements: unlock sound %s\n", g_have_sound ? "ready" : "not found in the bank");
}

/* The file is written on a thread of its own: getting it safely onto the disk takes about 7 ms on an SSD and more on
 * a hard disk or an SD card, and save() is called in the middle of a frame, at every tag. */
static SRWLOCK g_text_lock = SRWLOCK_INIT;
static char g_text[4096]; /* the newest text; one still waiting is replaced */
static int g_text_len;
static HANDLE g_text_new;

static DWORD WINAPI writer(void *arg)
{
    static char text[sizeof g_text];
    (void)arg;
    for (;;) {
        int n;
        WaitForSingleObject(g_text_new, INFINITE);
        AcquireSRWLockExclusive(&g_text_lock);
        n = g_text_len;
        memcpy(text, g_text, (size_t)n);
        ReleaseSRWLockExclusive(&g_text_lock);
        if (!file_write_whole(g_file, text, (size_t)n))
            log_printf("achievements: can't write the file (error %lu)\n", GetLastError());
    }
}

static void save(void)
{
    char text[sizeof g_text];
    int n = achkit_write(&g_state, text, sizeof text);
    if (n < 0 || !g_file[0] || !g_text_new)
        return;
    AcquireSRWLockExclusive(&g_text_lock);
    memcpy(g_text, text, (size_t)n);
    g_text_len = n;
    ReleaseSRWLockExclusive(&g_text_lock);
    SetEvent(g_text_new);
}

void achievements_init(void)
{
    char text[4096] = {0};
    DWORD got = 0;
    HANDLE h;
    InitializeCriticalSection(&g_lock);
    settings_file_beside(L"achievements.ini", g_file, MAX_PATH);
    g_text_new = CreateEventW(NULL, FALSE, FALSE, NULL);
    CloseHandle(CreateThread(NULL, 0, writer, NULL, 0, NULL));
    h = g_file[0] ? CreateFileW(g_file, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL)
                  : INVALID_HANDLE_VALUE;
    if (h != INVALID_HANDLE_VALUE) {
        ReadFile(h, text, sizeof text - 1, &got, NULL);
        CloseHandle(h);
    }
    text[got] = 0;
    /* no file (a first start, or deleted): counted afresh from the save as the game loads it. Changed outside ReJet
     * (the user, 2026-12-14: no unlocking by editing it): emptied and rebuilt the same way, so only the skill ones,
     * which no save records, have to be earned again */
    switch (achkit_read(&g_state, text)) {
    case ACH_FILE_NONE:
        log_printf("achievements: no file yet: counting from the save\n");
        break;
    case ACH_FILE_CHANGED:
        log_printf("achievements: the file was changed outside ReJet: rebuilding it from the save\n");
        save();
        break;
    default:
        break;
    }
    g_snap.stage = -1;
    load_sound();
    flow_install(); /* which mission is playing: achievements count in the story only */
    g_ready = 1;
    log_printf("achievements: %d of %d unlocked\n", achkit_unlocked(&g_state), achkit_count());
}

int achievements_souls(int area)
{
    const int *of = (const int *)(UINT_PTR)SOUL_AREAS;
    int n = 0;
    for (int i = 0; i < ACH_SOULS_MAX; i++)
        n += area < 0 ? of[i] >= 0 : of[i] == area;
    return n;
}

static void read_game(AchSnapshot *s)
{
    const unsigned char *p = (const unsigned char *)(UINT_PTR)PROGRESS;
    HudValues v;
    FlowStatus f;
    memset(s, 0, sizeof *s);
    s->stage = -1;
    s->characters = *(const unsigned *)(p + 0x14);
    s->have_save = (s->characters & ((1u << ACH_CHARACTERS) - 1)) != 0; /* a new game starts with 3: 0 is none */
    if (s->have_save) {
        s->mission = *(const int *)(p + 0x08);
        s->chapter = *(const int *)(p + 0x04);
        memcpy(s->graffiti, p + 0xF8, sizeof s->graffiti);
        s->soul_area = (const int *)(UINT_PTR)SOUL_AREAS;
    }
    flow_status(&f);
    /* a story mission (chapters 1-9; versus and Test Runs are 20 and up) that is running now and past loading */
    s->in_story = f.known && f.last_run < 60 && (f.mission >> 16) >= 1 && (f.mission >> 16) <= 9 && f.state >= 15;
    s->flow_state = f.known && f.last_run < 60 ? (int)f.state : -1;
    s->race_mode = -1;
    s->boosting = d3d_boosting();
    if (hud_values(&v)) {
        s->stage = v.stage;
        s->tags_done = v.tags_done;
        s->tags_total = v.tags_total;
        s->combo_mult = v.trick_mult;
        s->combo_tricks = v.tricks;
        s->combo_points = v.trick_total;
        s->race_mode = v.race_mode;
    }
    { /* a race won without boosting: followed across reads (a boost lasts 3 s, reads are 10 frames apart) */
        static AchRace race;
        int was = race.racing;
        s->race_clean_win = achkit_race(&race, s);
        if (race.racing != was || s->race_clean_win)
            log_printf("achievements: race %s (flow state %d, boosted %d), frame %lu\n", race.racing ? "started" : "over",
                       s->flow_state, race.boosted, d3d_frame());
    }
}

void achievements_frame(void)
{
    AchSnapshot s;
    int got[ACH_MAX], n, changed;
    AchState before;
    char name[96], desc[160];
    if (!g_ready || d3d_frame() % EVERY)
        return;
    { /* REJET_ACHTEST=1: the banner and the sound every 15 s, to check their look without earning anything */
        static int test = -1;
        if (test < 0)
            test = env_flag("REJET_ACHTEST");
        if (test && d3d_frame() % 900 == 0) {
            menu_ach_banner("Shibuya Takeover", 0);
            if (g_have_sound)
                dsound_play_ui(&g_sound);
        }
    }
    if (io_saves_blocked()) /* the debug menu's area jump: nothing earned until ReJet restarts */
        return;
    read_game(&s);
    { /* each combo's tricks as they climb, and the best this session: for the skill achievements' targets */
        static int last_tricks, best_tricks;
        if (s.combo_tricks != last_tricks && s.combo_tricks > 0) {
            if (s.combo_tricks > best_tricks)
                best_tricks = s.combo_tricks;
            log_printf("achievements: combo %d tricks, x%d, %d points (best %d), frame %lu\n", s.combo_tricks,
                       s.combo_mult, s.combo_points, best_tricks, d3d_frame());
        }
        last_tricks = s.combo_tricks;
    }
    { /* what the save says, whenever it changes: for play-checks and bug reports */
        static AchSnapshot last;
        static int seen;
        if (!seen || s.have_save != last.have_save || s.mission != last.mission || s.chapter != last.chapter ||
            s.characters != last.characters ||
            memcmp(s.graffiti, last.graffiti, sizeof s.graffiti) || s.in_story != last.in_story ||
            (s.stage >= 0 && (s.stage != last.stage || s.tags_done != last.tags_done || s.tags_total != last.tags_total))) {
            int souls = 0, all = 0;
            for (int i = 0; s.soul_area && i < ACH_SOULS_MAX; i++)
                if (s.soul_area[i] >= 0) {
                    all++;
                    souls += (int)(s.graffiti[i >> 5] >> (i & 31) & 1);
                }
            log_printf("achievements: read: save %d, mission %04d, chapter %d, characters %08X, souls %d/%d, story %d, stage %d, "
                       "tags %d/%d, frame %lu\n", s.have_save, s.mission, s.chapter, s.characters, souls, all, s.in_story, s.stage,
                       s.tags_done, s.tags_total, d3d_frame());
            last = s;
            seen = 1;
        }
    }
    EnterCriticalSection(&g_lock);
    before = g_state;
    n = achkit_update(&g_state, &s, got, ACH_MAX);
    changed = achkit_changed(&before, &g_state);
    g_snap = s;
    LeaveCriticalSection(&g_lock);
    if (changed) /* a new tag count too: the list shows it after a restart (the play-check kept 22 of 24, 2026-12-14) */
        save();
    if (n <= 0)
        return;
    for (int i = 0; i < n && i < ACH_MAX; i++) {
        achkit_text(got[i], name, sizeof name, desc, sizeof desc);
        log_printf("achievements: unlocked \"%s\" (%s), frame %lu\n", name, achkit_def(got[i])->key, d3d_frame());
    }
    if (g_settings.ach_sound && g_have_sound)
        dsound_play_ui(&g_sound);
    if (!g_settings.ach_popups)
        return;
    if (n == 1) { /* the HUD-style banner on the right (menu.c) */
        achkit_text(got[0], name, sizeof name, desc, sizeof desc);
        menu_ach_banner(name, got[0]);
    }
    else { /* a save's progress counted at once: one banner, not a queue of them */
        snprintf(name, sizeof name, "%d achievements", n);
        menu_ach_banner(name, -1);
    }
}

void achievements_view(AchState *st, AchSnapshot *s)
{
    if (!g_ready) {
        memset(st, 0, sizeof *st);
        memset(s, 0, sizeof *s);
        return;
    }
    EnterCriticalSection(&g_lock);
    *st = g_state;
    *s = g_snap;
    LeaveCriticalSection(&g_lock);
}
