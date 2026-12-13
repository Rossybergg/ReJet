/* The world manager (vtable 0x1F1D08, 33 methods) loads the city's areas as stages and their missions:
 *   slot 0 (0x30B20)  start loading mission N (N at +0x1A8, packed as two halves of decimal digits; mssnABCD.bin)
 *   slot 3 (0x36720)  start loading stage N, if it isn't in the loaded list at +0x1C4 (N at +0x1D4; Stg<hi><lo>_)
 *   slot 4 (0x367E0)  make stage N, already loaded, the current one
 * Each takes one argument (thiscall, ret 4). REJET_STAGELOG=1 puts loggers in their slots that log the call (the
 * manager, the stage or mission, the frame and the game code up the stack) and then call the game's own method.
 * Research for the debug menu's area jump: who asks for an area, and with what. Off, the vtable is untouched.
 *
 * The game-flow object that calls them runs one handler per state (+0x5C, 119 states) from tables in .data (0x1FF578,
 * 0x1FF938, 0x1FFB18: the same object's update in different modes; state 0 loads the mission at +0x58, 9 the stage,
 * 11 the switch). With the switch on, each handler is wrapped to log the state changes, so a run that crosses areas
 * shows which state starts a change. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <intrin.h>

#include "d3d/d3d.h"
#include "env.h"
#include "kernel.h"
#include "stagetrace.h"

#define VTABLE 0x1F1D08u
#define GAME_CODE_START 0x11000u
#define GAME_CODE_END 0x13B010u

typedef int(__fastcall *Method1)(void *self, void *edx_unused, DWORD arg);

static Method1 g_orig[5];

#define STATES 119
typedef void(__fastcall *Handler)(void *self, void *edx_unused);
static const DWORD g_tables[3] = {0x1FF578u, 0x1FF938u, 0x1FFB18u};
static Handler g_handler[3][STATES];

/* After each handler: a change of state, or a state changed since the last handler ran (by other code), is logged. */
static void after(int table, void *self, DWORD before)
{
    static DWORD last = (DWORD)-1;
    const unsigned char *o = self;
    DWORD now = *(const DWORD *)(o + 0x5C);
    if (before != last && last != (DWORD)-1)
        log_printf("stage: flow %p state %lu -> %lu outside its handlers (mission %lu), frame %lu\n", self, last, before,
                   *(const DWORD *)(o + 0x58), d3d_frame());
    if (now != before)
        log_printf("stage: flow %p state %lu -> %lu in table %d's handler (mission %lu), frame %lu\n", self, before, now,
                   table, *(const DWORD *)(o + 0x58), d3d_frame());
    last = now;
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

/* The game code that called, and the next few game-code addresses further up the stack (callers of callers, or
 * stray values: research only). */
static void log_call(const char *what, void *self, DWORD arg, void *ret, const DWORD *stack, int result)
{
    char up[96];
    int n = 0, len = 0;
    up[0] = 0;
    for (int i = 0; i < 48 && n < 4; i++)
        if (stack[i] >= GAME_CODE_START && stack[i] < GAME_CODE_END) {
            len += wsprintfA(up + len, " %06lX", stack[i]);
            n++;
        }
    log_printf("stage: %s %lu-%lu (arg %08lX) on %p from %p, up%s; frame %lu -> %d\n", what, arg >> 16, arg & 0xFFFF,
               arg, self, ret, up, d3d_frame(), result);
}

static int __fastcall load_mission(void *self, void *edx, DWORD n)
{
    int r = g_orig[0](self, edx, n);
    log_call("load mission", self, n, _ReturnAddress(), (const DWORD *)_AddressOfReturnAddress() + 2, r);
    return r;
}

static int __fastcall load_stage(void *self, void *edx, DWORD n)
{
    int r = g_orig[3](self, edx, n);
    log_call("load stage", self, n, _ReturnAddress(), (const DWORD *)_AddressOfReturnAddress() + 2, r);
    return r;
}

static int __fastcall switch_stage(void *self, void *edx, DWORD n)
{
    int r = g_orig[4](self, edx, n);
    log_call("switch to stage", self, n, _ReturnAddress(), (const DWORD *)_AddressOfReturnAddress() + 2, r);
    return r;
}

int stagetrace_wanted(void)
{
    return env_flag("REJET_STAGELOG");
}

int stagetrace_install(void)
{
    DWORD *slot = (DWORD *)(UINT_PTR)VTABLE;
    if (slot[0] != 0x30B20u || slot[3] != 0x36720u || slot[4] != 0x367E0u) {
        log_printf("stage: the world manager's vtable isn't as expected; not logging\n");
        return 0;
    }
    g_orig[0] = (Method1)(UINT_PTR)slot[0];
    g_orig[3] = (Method1)(UINT_PTR)slot[3];
    g_orig[4] = (Method1)(UINT_PTR)slot[4];
    slot[0] = (DWORD)(UINT_PTR)load_mission;
    slot[3] = (DWORD)(UINT_PTR)load_stage;
    slot[4] = (DWORD)(UINT_PTR)switch_stage;
    for (int t = 0; t < 3; t++) {
        DWORD *e = (DWORD *)(UINT_PTR)g_tables[t];
        for (int i = 0; i < STATES; i++)
            if (e[i] >= GAME_CODE_START && e[i] < GAME_CODE_END) {
                g_handler[t][i] = (Handler)(UINT_PTR)e[i];
                e[i] = (DWORD)(UINT_PTR)g_wraps[t];
            }
    }
    log_printf("stage: logging the world manager's stage and mission loads and the flow's states (REJET_STAGELOG)\n");
    return 3;
}
