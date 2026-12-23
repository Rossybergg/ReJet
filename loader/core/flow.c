/* The game-flow object: one per mission (a new one on every area change), running one handler per state (+0x5C, 119
 * states) from three tables in .data (the same object's update in different modes). flow_install puts one wrapper in
 * every entry; it runs the game's handler, then notes the state, the current object and the missions loaded, logs the
 * changes for REJET_STAGELOG, and carries out an area jump the debug menu asked for: what an exit does (state 95:
 * fade, build the next mission's flow object from +0x4C and +0x54, wait), so the old area is left the game's way.
 * All of it runs on the game's thread, inside its own update. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "d3d/d3d.h"
#include "env.h"
#include "flow.h"
#include "kernel.h"
#include "stagetrace.h"
#include "ui/debugkit.h"
#include "disc.h"

#define STATES 119
#define EXIT_STATE 95
#define GAME_CODE_START GA(0x11000u)
#define GAME_CODE_END GA(0x13B010u)

typedef void(__fastcall *Handler)(void *self, void *edx_unused);
static const DWORD g_tables[3] = {PA(0x1FF578u), PA(0x1FF938u), PA(0x1FFB18u)};
static Handler g_handler[3][STATES];
static volatile LONG g_installed;

static unsigned char *g_cur;        /* the current flow object (the newest) */
static DWORD g_cur_state = (DWORD)-1, g_state_frame, g_other_frame = (DWORD)-1000;
static DWORD g_missions[64];
static volatile LONG g_nmissions;
static volatile LONG g_jump_pending;
static volatile LONG g_jump_to;
static int g_logging;
static const char *volatile g_waiting = "";
static DWORD g_last_run;
static volatile DWORD g_cur_mission; /* the current object's mission, kept as its update ran: the object itself may be
                                      * freed by the time flow_status asks (a crash when achievements asked in play) */

/* REJET_TOUR=<mission>,<mission>,...: the scripted area jump over and over, round the list, REJET_TOUREVERY seconds
 * (30) in each area: long unattended runs, for memory (tools/memory_tour.py). */
static int g_tour[32], g_tour_n, g_tour_at;
static ULONGLONG g_tour_ms, g_tour_next;

static void tour_next(void)
{
    if (!g_tour_n || g_jump_pending || GetTickCount64() < g_tour_next)
        return;
    log_printf("flow: tour: lap %d, stop %d\n", g_tour_at / g_tour_n + 1, g_tour_at % g_tour_n + 1);
    flow_request_jump(debugkit_mission_packed(g_tour[g_tour_at++ % g_tour_n]));
    g_tour_next = GetTickCount64() + g_tour_ms;
}

static void note_mission(DWORD packed)
{
    LONG n = g_nmissions;
    for (LONG i = 0; i < n; i++)
        if (g_missions[i] == packed)
            return;
    if (n < (LONG)(sizeof g_missions / sizeof *g_missions)) {
        g_missions[n] = packed;
        InterlockedExchange(&g_nmissions, n + 1);
    }
}

static void after(int table, unsigned char *self, DWORD before)
{
    DWORD frame = d3d_frame(), now = *(const DWORD *)(self + 0x5C);
    if (before == 0 || !g_cur) { /* a new flow object starts at 0: it's the current one from now */
        if (self != g_cur) {
            if (g_cur)
                g_other_frame = frame;
            g_cur = self;
            g_cur_state = (DWORD)-1;
        }
    }
    if (self != g_cur) {
        g_other_frame = frame; /* the old one, still finishing */
        return;
    }
    g_last_run = frame;
    g_cur_mission = *(const DWORD *)(self + 0x58);
    if (before == 0)
        note_mission(*(const DWORD *)(self + 0x58));
    if (now != g_cur_state) {
        if (g_logging)
            log_printf("stage: flow %p state %lu -> %lu (table %d, mission %04d), frame %lu\n", self, g_cur_state, now,
                       table, debugkit_mission_file(*(const DWORD *)(self + 0x58)), frame);
        g_cur_state = now;
        g_state_frame = frame;
    }
    tour_next();
    if (g_jump_pending) { /* why it can't go yet, for the panel and the log (once per reason) */
        DWORD mission = *(const DWORD *)(self + 0x58);
        const char *why = (mission >> 16) < 1                  ? "not in a story mission yet (load your game)"
                          : now < 15                           ? "the area is still loading"
                          : now >= 93 && now <= 118            ? "the area is already being left"
                          : frame - g_state_frame < 30         ? "waiting for the game to settle"
                          : frame - g_other_frame < 60         ? "the last area is still closing"
                                                               : "";
        if (why != g_waiting && *why)
            log_printf("debug: area jump waiting: %s (mission %04d, state %lu), frame %lu\n", why,
                       debugkit_mission_file(mission), now, frame);
        g_waiting = why;
    }
    if (g_jump_pending && debugkit_jump_ready(*(const DWORD *)(self + 0x58), now, frame - g_state_frame, frame - g_other_frame < 60)) {
        DWORD to = (DWORD)g_jump_to;
        *(DWORD *)(self + 0x4C) = to >> 16;   /* the next mission: high part, */
        *(DWORD *)(self + 0x54) = to & 0xFFFF; /* low part, */
        *(DWORD *)(self + 0x5C) = EXIT_STATE;  /* and the exit that builds it */
        InterlockedExchange(&g_jump_pending, 0);
        io_block_saves(); /* from the jump on (the menu has already); not at start, where the game writes its files */
        log_printf("debug: area jump to mission %04d (%08lX) from mission %04d, state %lu, frame %lu\n",
                   debugkit_mission_file(to), to, debugkit_mission_file(*(const DWORD *)(self + 0x58)), now, frame);
    }
}

#define WRAP(t)                                                                                                        \
    static void __fastcall wrap##t(void *self, void *edx)                                                              \
    {                                                                                                                  \
        DWORD before = *(const DWORD *)((const unsigned char *)self + 0x5C);                                           \
        if (before < STATES && g_handler[t][before])                                                                   \
            g_handler[t][before](self, edx);                                                                           \
        after(t, self, before);                                                                                        \
    }
WRAP(0)
WRAP(1)
WRAP(2)
static const Handler g_wraps[3] = {wrap0, wrap1, wrap2};

void flow_set_logging(int on) { g_logging = on; }

int flow_install(void)
{
    if (InterlockedExchange(&g_installed, 1))
        return 1;
    g_logging = stagetrace_wanted();
    for (int t = 0; t < 3; t++) {
        DWORD *e = (DWORD *)(UINT_PTR)GA(g_tables[t]);
        for (int i = 0; i < STATES; i++)
            if (e[i] >= GAME_CODE_START && e[i] < GAME_CODE_END) {
                g_handler[t][i] = (Handler)(UINT_PTR)e[i]; /* the game's handler first, then the entry */
                e[i] = (DWORD)(UINT_PTR)g_wraps[t];
            }
    }
    log_printf("flow: the game-flow states are followed (area jump, REJET_STAGELOG)\n");
    { /* REJET_JUMP=<mission file>: the debug menu's area jump, asked for at start, for scripted runs such as the
       * release gate (2026-12-14). It waits, as the menu's does, until the game is in play, and blocks saving from
       * then on. Not before: blocked at start, the game couldn't write its title files on the hard disk and quit. */
        long file = env_long("REJET_JUMP", 0);
        if (file > 0 && file < 10000) {
            flow_request_jump(debugkit_mission_packed((int)file));
            log_printf("flow: REJET_JUMP: area jump to mission %04ld once in play; saving blocked from then\n", file);
        }
        char tour[160];
        if (env_get("REJET_TOUR", tour, sizeof tour)) {
            g_tour_ms = (ULONGLONG)env_long("REJET_TOUREVERY", 30) * 1000;
            g_tour_n = debugkit_tour(tour, g_tour, sizeof g_tour / sizeof *g_tour);
            log_printf("flow: REJET_TOUR: %d areas\n", g_tour_n);
        }
    }
    return 1;
}

void flow_status(FlowStatus *out)
{
    DWORD frame = d3d_frame();
    unsigned char *cur = g_cur;
    out->known = cur != NULL;
    out->state = cur ? g_cur_state : 0;
    out->mission = cur ? g_cur_mission : 0;
    out->stable = cur ? frame - g_state_frame : 0;
    out->jump_pending = g_jump_pending != 0;
    out->waiting = g_jump_pending ? g_waiting : "";
    out->last_run = cur ? frame - g_last_run : 0;
}

int flow_missions(unsigned long *out, int cap)
{
    LONG n = g_nmissions;
    int i;
    for (i = 0; i < n && i < cap; i++)
        out[i] = g_missions[i];
    return i;
}

void flow_cancel_jump(void)
{
    if (InterlockedExchange(&g_jump_pending, 0))
        log_printf("debug: area jump cancelled\n");
}

void flow_request_jump(unsigned long packed)
{
    g_waiting = "";
    InterlockedExchange(&g_jump_to, (LONG)packed);
    InterlockedExchange(&g_jump_pending, 1);
    log_printf("debug: area jump to mission %04d asked for\n", debugkit_mission_file(packed));
}
