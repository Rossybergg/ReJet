/* The world manager (vtable 0x1F1D08, 33 methods) loads the city's areas as stages and their missions:
 *   slot 0 (0x30B20)  start loading mission N (N at +0x1A8, packed as two halves of decimal digits; mssnABCD.bin)
 *   slot 3 (0x36720)  start loading stage N, if it isn't in the loaded list at +0x1C4 (N at +0x1D4; Stg<hi><lo>_)
 *   slot 4 (0x367E0)  make stage N, already loaded, the current one
 * Each takes one argument (thiscall, ret 4). REJET_STAGELOG=1 puts loggers in their slots that log the call (the
 * manager, the stage or mission, the frame and the game code up the stack) and then call the game's own method.
 * Research for the debug menu's area jump: who asks for an area, and with what. Off, the vtable is untouched.
 *
 * The game-flow object that calls them has its state changes logged too (flow.c). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <intrin.h>

#include "d3d/d3d.h"
#include "env.h"
#include "kernel.h"
#include "flow.h"
#include "stagetrace.h"
#include "disc.h"

#define VTABLE GA(0x1F1D08u)
#define GAME_CODE_START GA(0x11000u)
#define GAME_CODE_END GA(0x13B010u)

typedef int(__fastcall *Method1)(void *self, void *edx_unused, DWORD arg);

static Method1 g_orig[5];
static volatile LONG g_stage_on;

/* The game code that called, and the next few game-code addresses further up the stack (callers of callers, or
 * stray values: research only). */
static void log_call(const char *what, void *self, DWORD arg, void *ret, const DWORD *stack, int result)
{
    char up[96];
    int n = 0, len = 0;
    if (!g_stage_on)
        return;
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
    static volatile LONG installed;
    if (InterlockedExchange(&installed, 1)) { /* in already (the debug menu's Area log switched on again) */
        InterlockedExchange(&g_stage_on, 1);
        flow_set_logging(1);
        return 0;
    }
    DWORD *slot = (DWORD *)(UINT_PTR)VTABLE;
    if (slot[0] != GA(0x30B20u) || slot[3] != GA(0x36720u) || slot[4] != GA(0x367E0u)) {
        log_printf("stage: the world manager's vtable isn't as expected; not logging\n");
        return 0;
    }
    g_orig[0] = (Method1)(UINT_PTR)slot[0];
    g_orig[3] = (Method1)(UINT_PTR)slot[3];
    g_orig[4] = (Method1)(UINT_PTR)slot[4];
    slot[0] = (DWORD)(UINT_PTR)load_mission;
    slot[3] = (DWORD)(UINT_PTR)load_stage;
    slot[4] = (DWORD)(UINT_PTR)switch_stage;
    InterlockedExchange(&g_stage_on, 1);
    flow_install(); /* the flow's states: flow.c, which logs them for this switch */
    flow_set_logging(1);
    log_printf("stage: logging the world manager's stage and mission loads and the flow's states (REJET_STAGELOG)\n");
    return 3;
}

void stagetrace_set_logging(int on)
{
    if (on)
        stagetrace_install(); /* the vtable's loggers stay in from then on; off only stops their lines */
    InterlockedExchange(&g_stage_on, on ? 1 : 0);
    flow_set_logging(on);
}

int stagetrace_logging(void) { return g_stage_on != 0; }
