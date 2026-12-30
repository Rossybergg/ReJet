/* HLE patches: XDK library functions inside the XBE replaced by host implementations.
 *
 * Each patch overwrites the function entry with a 5-byte `jmp rel32` to a C function with
 * the same signature and calling convention (hybrid layer only; see CLAUDE.md). Addresses
 * are those of our own PAL Default.xbe, translated for another known disc (disc.h); the file's
 * SHA-1 must be one ReJet knows before anything is patched. */
#include <string.h>

#include "hle.h"
#include "env.h"
#include "flow.h"
#include "audio/adx_lock.h"
#include "ui/gametext.h"
#include "stagetrace.h"
#include "camera.h"
#include "cutscene.h"
#include "ui/loadscreens.h"
#include "ui/gamemenus.h"
#include "ui/garagemenus.h"
#include "ui/versusmenus.h"
#include "popin.h"
#include "ui/hud.h"
#include "kernel.h"
#include "xboxkrnl_impl.h"
#include "xdk_addrs.gen.h"
#include "disc.h"

/* --- Time (XAPILIB in .text) --- */

/* XAPI QueryPerformanceCounter (0x145FF0) is `rdtsc`, and QueryPerformanceFrequency (0x146001)
 * returns a constant 733,333,333 (the Xbox CPU clock), as in ReWhacked's XDK 4831. On a PC the
 * TSC runs several times faster, which would make the game's file-load timeouts and profiler
 * (and D3D) run fast. Return host time on the Xbox clock. */
#define XBOX_TSC_HZ 733333333ull

static BOOL XBAPI hle_QueryPerformanceCounter(LARGE_INTEGER *pCount)
{
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    ULONGLONG q;
    if (!f.QuadPart)
        QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    q = (ULONGLONG)c.QuadPart;
    pCount->QuadPart = (LONGLONG)((q / (ULONGLONG)f.QuadPart) * XBOX_TSC_HZ +
                                  (q % (ULONGLONG)f.QuadPart) * XBOX_TSC_HZ / (ULONGLONG)f.QuadPart);
    return TRUE;
}

/* XAPI SetThreadPriority goes through ObReferenceObjectByHandle and the kernel thread object;
 * our thread handles are host thread handles (kernel/ps.c), so set the priority directly.
 * JSRF raises the CRI ADX vblank thread's priority (0x13BDE0). */
static BOOL XBAPI hle_SetThreadPriority(HANDLE thread, int priority)
{
    if (priority > THREAD_PRIORITY_HIGHEST && priority != THREAD_PRIORITY_TIME_CRITICAL)
        priority = THREAD_PRIORITY_HIGHEST;
    if (priority < THREAD_PRIORITY_LOWEST && priority != THREAD_PRIORITY_IDLE)
        priority = THREAD_PRIORITY_LOWEST;
    return SetThreadPriority(thread, priority) ? TRUE : TRUE; /* best effort, like a console */
}

/* Same reason (ObReferenceObjectByHandle): CRI ADX's thread setup (0x13BB50, 0x13BDE0) reads
 * its thread's priority and turns priority boost off. */
static int XBAPI hle_GetThreadPriority(HANDLE thread)
{
    int p = GetThreadPriority(thread);
    return p == THREAD_PRIORITY_ERROR_RETURN ? THREAD_PRIORITY_NORMAL : p;
}

static BOOL XBAPI hle_SetThreadPriorityBoost(HANDLE thread, BOOL disable)
{
    SetThreadPriorityBoost(thread, disable);
    return TRUE;
}

static const HlePatch g_time_patches[] = {
    {XDK_XAPILIB_QueryPerformanceCounter, (void *)hle_QueryPerformanceCounter, "XAPILIB::QueryPerformanceCounter"},
    {XDK_XAPILIB_SetThreadPriority, (void *)hle_SetThreadPriority, "XAPILIB::SetThreadPriority"},
    {XDK_XAPILIB_GetThreadPriority, (void *)hle_GetThreadPriority, "XAPILIB::GetThreadPriority"},
    {XDK_XAPILIB_SetThreadPriorityBoost, (void *)hle_SetThreadPriorityBoost, "XAPILIB::SetThreadPriorityBoost"},
};

static unsigned patch_table(const HlePatch *t, unsigned count)
{
    for (unsigned i = 0; i < count; i++) {
        unsigned char *at = (unsigned char *)(UINT_PTR)GA(t[i].address);
        LONG rel = (LONG)((UINT_PTR)t[i].impl - ((UINT_PTR)at + 5));
        at[0] = 0xE9; /* jmp rel32 */
        memcpy(at + 1, &rel, sizeof rel);
    }
    return count;
}

void hle_patch_live(const HlePatch *t, unsigned count)
{
    for (unsigned i = 0; i < count; i++) {
        DWORD old;
        void *at = (void *)(UINT_PTR)GA(t[i].address);
        VirtualProtect(at, 5, PAGE_EXECUTE_READWRITE, &old);
        patch_table(&t[i], 1);
        VirtualProtect(at, 5, old, &old);
        FlushInstructionCache(GetCurrentProcess(), at, 5);
    }
}

int hle_xbe_supported(const unsigned char *xbe_file, unsigned long xbe_size)
{
    return disc_find(xbe_file, xbe_size) != NULL;
}

int hle_apply(const unsigned char *xbe_file, unsigned long xbe_size)
{
    unsigned n = 0;

    if (!disc_find(xbe_file, xbe_size)) {
        log_printf("error: Default.xbe isn't a disc ReJet knows; HLE addresses would be wrong\n");
        return 0;
    }
    n += patch_table(g_time_patches, sizeof g_time_patches / sizeof g_time_patches[0]);
    n += patch_table(g_d3d_patches, g_d3d_patch_count);
    n += patch_table(g_input_patches, g_input_patch_count);
    n += patch_table(g_audio_patches, g_audio_patch_count);
    n += patch_table(g_hud_patches, g_hud_patch_count);
    if (gametext_wanted())
        n += (unsigned)gametext_set_logging(1, patch_table);
    n += (unsigned)popin_install(); /* Graphics > Draw distance; Original leaves the game's choice alone */
    loadscreens_install(); /* ReJet's file and loading screens */
    gamemenus_install();   /* its player select and map */
    garagemenus_install(); /* its Garage */
    versusmenus_install(); /* its VS Mode */
    hud_install();
    n += (unsigned)cutscene_install(); /* hold Start to skip a cutscene */
    n += (unsigned)camera_install();   /* Controls > Right-stick camera */
    if (stagetrace_wanted())
        n += (unsigned)stagetrace_install();
    if (env_present("REJET_JUMP") || env_present("REJET_TOUR")) /* the scripted area jump needs the flow hooks, which otherwise wait for the debug
                                   * menu or REJET_STAGELOG (the release gate missed its jump, 2026-12-14) */
        n += (unsigned)flow_install();
    if (adx_lock_wanted()) { /* CRI ADX's priority lock can let two threads in (audio/adx_lock.c) */
        n += patch_table(g_adx_lock_patches, g_adx_lock_patch_count);
        log_printf("hle: CRI ADX lock replaced by a real lock\n");
    } else {
        log_printf("hle: CRI ADX keeps its original lock (AudioLock=0 or REJET_ADXLOCK=0)\n");
    }
    if (adx_calls_prepare(adx_lock_wanted())) /* either way: they tell the mixer which song plays (audio/radio.c) */
        n += patch_table(g_adx_call_patches, g_adx_call_patch_count);
    FlushInstructionCache(GetCurrentProcess(), NULL, 0);
    log_printf("hle: xbe hash ok, %u functions patched\n", n);
    return 1;
}
