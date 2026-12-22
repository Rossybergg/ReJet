/* CRI ADX's lock (0x13BB50 / 0x13BB90) is made of thread priorities: the first locker saves its
 * priority, raises itself to 15 and resumes a priority-2 spinner (0x13BC30), so on the Xbox's
 * one CPU no thread at priority 1 or below can run until the unlock puts the priority back. The
 * count is global, so any thread's unlock counts, and the library tells whether a thread holds
 * it by its priority alone (0x144260: "while my priority is 15, unlock"). ReJet keeps every Xbox
 * thread on one host core, so on Windows' strict priority scheduling this holds.
 *
 * Linux doesn't enforce Windows priorities, so under Proton two threads get in at once: the
 * count and the saved priority mix up, and a thread is left at 15 with the count at 0, looping
 * in 0x144260 for ever (issue 2: a Steam Deck freezing in the DJ K cutscene, the music still
 * playing; the freeze dump showed the game thread there). The spinner, never held back either,
 * takes the shared core from the music decoder, which crackles.
 *
 * Here the lock excludes for real and the spinner never runs. The count stays the original's:
 * one for the lock, nesting for its holder, and an unlock from any thread counts (a first
 * version that ignored other threads' unlocks left the lock held and froze in the same
 * cutscene). Those unlocks are logged, and the freeze dump says who holds it (adx_lock_log).
 * And like the original it only excludes while its holder runs: every wait an Xbox thread makes
 * releases it and takes it back after (adx_wait_begin / adx_wait_end). A second version without
 * that froze with the vblank thread waiting for a vblank while holding it.
 * Windows too since 0.6.2 (issue 4: a PC froze the same way, the game thread at priority 15 in
 * 0x144260 with the spinner running): Windows' strict priorities mostly hold, but it briefly
 * boosts a starved thread, which can let a second thread in. To go back to the original:
 * [Audio] AudioLock=0 in rejet.ini, or REJET_ADXLOCK=0 (adx_lock_choose). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <intrin.h>
#include <stdlib.h>

#include "env.h"
#include "adx_lock.h"
#include "kernel.h"
#include "platform.h"
#include "settings.h"
#include "disc.h"

#define CROSS_LOGS 8 /* unlocks by another thread logged per session */

static CRITICAL_SECTION g_state; /* guards the fields below, never held while waiting */
static HANDLE g_free;            /* auto-reset event: set while nobody holds the lock */
static INIT_ONCE g_once = INIT_ONCE_STATIC_INIT;
static DWORD g_owner;            /* thread holding it, 0 when free */
static int g_depth;              /* the count: how many locks are outstanding */
static LONG g_cross;             /* unlocks by a thread other than the holder */

static BOOL CALLBACK init_lock(INIT_ONCE *once, void *param, void **ctx)
{
    (void)once, (void)param, (void)ctx;
    InitializeCriticalSection(&g_state);
    g_free = CreateEventW(NULL, FALSE, TRUE, NULL);
    return TRUE;
}

void __cdecl adx_lock(void)
{
    DWORD me = GetCurrentThreadId();
    InitOnceExecuteOnce(&g_once, init_lock, NULL, NULL);
    EnterCriticalSection(&g_state);
    if (g_owner == me) { /* nesting */
        g_depth++;
        LeaveCriticalSection(&g_state);
        return;
    }
    LeaveCriticalSection(&g_state);
    WaitForSingleObject(g_free, INFINITE);
    EnterCriticalSection(&g_state);
    g_owner = me;
    g_depth = 1;
    LeaveCriticalSection(&g_state);
}

void __cdecl adx_unlock(void)
{
    DWORD me = GetCurrentThreadId(), owner;
    int cross;
    InitOnceExecuteOnce(&g_once, init_lock, NULL, NULL);
    EnterCriticalSection(&g_state);
    if (!g_depth) { /* not held: nothing to release */
        LeaveCriticalSection(&g_state);
        return;
    }
    owner = g_owner;
    cross = owner != me;
    if (--g_depth == 0) {
        g_owner = 0;
        SetEvent(g_free);
    }
    LeaveCriticalSection(&g_state);
    if (cross && InterlockedIncrement(&g_cross) <= CROSS_LOGS) {
        log_printf("adx: unlock by thread %lu while thread %lu held the lock\n", me, owner);
        log_backtrace(_AddressOfReturnAddress(), 10);
    }
}

int __cdecl adx_unlock_all(void)
{
    int n = 0;
    InitOnceExecuteOnce(&g_once, init_lock, NULL, NULL);
    EnterCriticalSection(&g_state);
    if (g_owner == GetCurrentThreadId()) {
        n = g_depth;
        g_depth = 0;
        g_owner = 0;
        SetEvent(g_free);
    }
    LeaveCriticalSection(&g_state);
    return n;
}

int adx_wait_begin(void)
{
    if (!g_free || g_owner != GetCurrentThreadId()) /* only this thread sets g_owner to itself */
        return 0;
    return adx_unlock_all();
}

void adx_wait_end(int count)
{
    if (count <= 0)
        return;
    adx_lock();
    EnterCriticalSection(&g_state);
    g_depth = count;
    LeaveCriticalSection(&g_state);
}

void adx_lock_log(void)
{
    if (!g_free) /* never used */
        return;
    EnterCriticalSection(&g_state);
    log_printf("adx: lock held by thread %lu, count %d; %ld unlocks by another thread\n", g_owner, g_depth,
               g_cross);
    LeaveCriticalSection(&g_state);
}

int adx_lock_choose(const char *env, int ini)
{
    if (env)
        return atoi(env) != 0;
    if (ini >= 0)
        return ini != 0;
    return 1;
}

int adx_lock_wanted(void)
{
    char env[8];
    int has_env = env_get("REJET_ADXLOCK", env, sizeof env);
    return adx_lock_choose(has_env ? env : NULL, settings_audio_lock());
}

const HlePatch g_adx_lock_patches[] = {
    {PA(0x0013BB50u), (void *)adx_lock, "CRI ADX lock"},
    {PA(0x0013BB90u), (void *)adx_unlock, "CRI ADX unlock"},
    {PA(0x00144260u), (void *)adx_unlock_all, "CRI ADX unlock all"},
};
const unsigned g_adx_lock_patch_count = sizeof g_adx_lock_patches / sizeof g_adx_lock_patches[0];
