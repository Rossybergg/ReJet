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
 * [Audio] AudioLock=0 in rejet.ini, or REJET_ADXLOCK=0 (adx_lock_choose).
 *
 * Three more places rely on nothing else running, and let two threads in at once until 2026-12-23 (a Steam Deck
 * frozen in 0x1403C0, where the library stops for ever on finding a stream's buffer inconsistent: the game had
 * emptied it while the vblank thread was taking sound out):
 *  - 0x13CF20 / 0x13CF40 take the lock only when their own count (0x2658AC) is 0, so while one thread was inside, a
 *    second skipped the lock and walked in. The count is shared, so that also left the lock taken once too often.
 *  - 0x143FA0 / 0x143FC0, around each buffer operation, only count.
 *  - the vblank thread's turn (0x1429C0) takes no lock: at priority 1 the game's thread, at 0, can't interrupt it.
 * All three are now the same lock, which nests; the turn holds it from start to end.
 * The game's own calls need it too: "stop" (0x13B150) empties the buffers before it takes any lock, which the game's
 * thread could never do in the middle of a turn on the Xbox (the same Deck froze again, twice in all, there). So the
 * calls that change a stream (g_calls below) hold the lock from start to end as well. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <intrin.h>
#include <stdlib.h>

#include "env.h"
#include "adx_lock.h"
#include "dsound.h"
#include "kernel.h"
#include "platform.h"
#include "settings.h"
#include "disc.h"
#include "ui/menu.h"

#define CROSS_LOGS 8 /* unlocks by another thread logged per session */

static CRITICAL_SECTION g_state; /* guards the fields below, never held while waiting */
static HANDLE g_free;            /* auto-reset event: set while nobody holds the lock */
static INIT_ONCE g_once = INIT_ONCE_STATIC_INIT;
static DWORD g_owner;            /* thread holding it, 0 when free */
static int g_depth;              /* the count: how many locks are outstanding */
static LONG g_cross;             /* unlocks by a thread other than the holder */

/* If all that still fails, the player should lose the music, not the game (user, 2026-12-23). When the game has waited
 * JAM_SECONDS for the lock, its holder is stuck: say so, and let everyone through from then on. Counted in one-second
 * waits, so a Steam Deck waking from sleep adds one at most. The vblank thread never gives up: if it's the game that
 * is stuck, letting it through helps nobody. */
#define JAM_SECONDS 5
static volatile LONG g_jammed;
static __declspec(thread) int t_server; /* CRI ADX's vblank thread */

static int jammed(void)
{
    if (!InterlockedExchange(&g_jammed, 1)) {
        log_printf("adx: LOCK FAILED: waited %d s for thread %lu (count %d); carrying on without it\n", JAM_SECONDS,
                   g_owner, g_depth);
        adx_state_log();
        log_backtrace(_AddressOfReturnAddress(), 10);
        menu_toast_for(20000, "The music has stopped working. Save your game, then restart ReJet.");
    }
    return 1;
}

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
    int waited = 0;
    if (g_jammed)
        return;
    InitOnceExecuteOnce(&g_once, init_lock, NULL, NULL);
    EnterCriticalSection(&g_state);
    if (g_owner == me) { /* nesting */
        g_depth++;
        LeaveCriticalSection(&g_state);
        return;
    }
    LeaveCriticalSection(&g_state);
    while (WaitForSingleObject(g_free, 1000) != WAIT_OBJECT_0)
        if (g_jammed || (!t_server && ++waited >= JAM_SECONDS && jammed()))
            return;
    EnterCriticalSection(&g_state);
    g_owner = me;
    g_depth = 1;
    LeaveCriticalSection(&g_state);
}

void __cdecl adx_unlock(void)
{
    DWORD me = GetCurrentThreadId(), owner;
    int cross;
    if (g_jammed)
        return;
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
    if (g_jammed)
        return 0;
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
    if (g_jammed)
        return;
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

void adx_state_log(void)
{
    const unsigned char *f = (const unsigned char *)GA(0x0027A040u); /* 40 open files of 0x150 bytes */
    log_printf("adx: vblanks %lu, worker rounds %lu, worker boosted %lu; server busy %lu, reads busy %lu\n",
               *(volatile DWORD *)GA(0x0026586Cu), *(volatile DWORD *)GA(0x00265870u), *(volatile DWORD *)GA(0x00265864u),
               *(volatile DWORD *)GA(0x00267FFCu), *(volatile DWORD *)GA(0x00267E98u));
    for (int i = 0; i < 40; i++, f += 0x150)
        if (f[0]) /* state 1 idle, 2 reading, 3 error */
            log_printf("adx: file %d: state %d, wanted %ld, in flight %ld, sector %ld of %ld\n", i, f[1],
                       *(const LONG *)(f + 0x148), *(const LONG *)(f + 0x14C), *(const LONG *)(f + 0x18),
                       *(const LONG *)(f + 0x14));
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

/* The calls the game makes that change a stream. Each entry is replaced by one that takes the lock, then runs the
 * original through a copy of its first instructions (`head` bytes, none of them relative). */
typedef int(__cdecl *AdxCall)(int, int, int, int);
static struct {
    unsigned at, head;
    AdxCall original;
} g_calls[] = {
    {PA(0x0013B150u), 5, NULL}, /* stop */
    {PA(0x0013B530u), 5, NULL}, /* pause */
    {PA(0x0013B630u), 5, NULL}, /* destroy */
    {PA(0x0013B730u), 8, NULL}, /* create */
    {PA(0x0013B960u), 5, NULL}, /* start a file */
};
#define CALLS (sizeof g_calls / sizeof g_calls[0])

static int g_stress;                /* REJET_ADXSTRESS, below */
static int g_song[3];               /* the last file started: for the stress test */
static char g_song_name[MAX_PATH];

static int g_calls_lock; /* 0 with AudioLock=0: the calls are still watched, for ReJet Radio, but not locked */
static int locked_call(int i, int a, int b, int c, int d)
{
    int r;
    if (g_stress && i == 4 && (const char *)(UINT_PTR)b != g_song_name) {
        g_song[0] = a, g_song[1] = c, g_song[2] = d;
        strncpy_s(g_song_name, sizeof g_song_name, (const char *)(UINT_PTR)b, _TRUNCATE);
        if (env_present("REJET_ADXSTRESSFILE"))
            env_get("REJET_ADXSTRESSFILE", g_song_name, sizeof g_song_name);
        log_printf("adx: stress: the game started %s; repeating %s\n", (const char *)(UINT_PTR)b, g_song_name);
    }
    if (g_stress == 2)
        return g_calls[i].original(a, b, c, d);
    if (g_calls_lock)
        adx_lock();
    if (i == 3)
        dsound_adx_begin();
    if (i == 4) /* the player's own songs may stand in for it (radio.c) */
        dsound_adx_start((void *)(UINT_PTR)a, (const char *)(UINT_PTR)b);
    r = g_calls[i].original(a, b, c, d); /* the game passes one to three; the rest are only read */
    if (i == 3)
        dsound_adx_end((void *)(UINT_PTR)r);
    if (g_calls_lock)
        adx_unlock();
    return r;
}
#define LOCKED(i) static int __cdecl locked_##i(int a, int b, int c, int d) { return locked_call(i, a, b, c, d); }
LOCKED(0)
LOCKED(1)
LOCKED(2)
LOCKED(3)
LOCKED(4)

int adx_calls_prepare(int lock)
{
    g_calls_lock = lock;
    g_stress = (int)env_long("REJET_ADXSTRESS", 0);
    if (g_stress)
        log_printf("adx: REJET_ADXSTRESS=%d\n", g_stress);
    unsigned char *to = (unsigned char *)VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!to)
        return 0;
    for (unsigned i = 0; i < CALLS; i++, to += 32) {
        const unsigned char *from = (const unsigned char *)(UINT_PTR)GA(g_calls[i].at);
        LONG rel = (LONG)((UINT_PTR)from + g_calls[i].head - ((UINT_PTR)to + g_calls[i].head + 5));
        memcpy(to, from, g_calls[i].head);
        to[g_calls[i].head] = 0xE9; /* jmp back into the original */
        memcpy(to + g_calls[i].head + 1, &rel, sizeof rel);
        g_calls[i].original = (AdxCall)(void *)to;
    }
    return 1;
}

const HlePatch g_adx_call_patches[] = {
    {PA(0x0013B150u), (void *)locked_0, "CRI ADX stop"},
    {PA(0x0013B530u), (void *)locked_1, "CRI ADX pause"},
    {PA(0x0013B630u), (void *)locked_2, "CRI ADX destroy"},
    {PA(0x0013B730u), (void *)locked_3, "CRI ADX create"},
    {PA(0x0013B960u), (void *)locked_4, "CRI ADX start a file"},
};
const unsigned g_adx_call_patch_count = CALLS;

/* REJET_ADXSTRESS=1: interrupt the vblank thread's turn at every buffer operation, as Linux can at any moment, and start
 * the last song (or REJET_ADXSTRESSFILE) again and again, so a missing lock shows in a minute instead of half an hour.
 * 2: the same with the game's calls left unlocked, as before the fix, to show that the test finds it. 3: no
 * interruptions, but after 20 s the vblank thread sticks for good, holding the lock. */
static __declspec(thread) int t_turn;

int adx_in_turn(void)
{
    return t_turn;
}

static void __cdecl buffer_lock(void)
{
    adx_lock();
    if ((g_stress == 1 || g_stress == 2) && t_turn)
        Sleep(1);
}

static __declspec(thread) int t_starting;

/* As the game closes a stream's file, just before it empties the stream's buffers: wait for the vblank thread's turn to
 * be under way. Closing takes long enough for that on a Steam Deck, not on Windows. */
void adx_stress_close(void)
{
    if (t_starting)
        for (int i = 0; i < 40 && !*(volatile DWORD *)GA(0x00267FFCu); i++)
            Sleep(1);
}

void adx_stress_frame(void)
{
    static unsigned frames, next = 45, turn;
    if ((g_stress != 1 && g_stress != 2) || !g_song_name[0] || ++frames < next)
        return;
    t_starting = 1;
    locked_4(g_song[0], (int)(UINT_PTR)g_song_name, g_song[1], g_song[2]);
    t_starting = 0;
    frames = 0;
    next = 10 + ++turn % 50;
}

/* 0x1403C0: where the library goes on finding a buffer inconsistent. The original is a jump to itself, which stops the
 * vblank thread for ever, holding the lock, and the game with it. Its caller is ready for it to return (0x14073C), so
 * log it and do: a glitch in the sound, and at worst that stream stays silent (dsound.c). */
static void __cdecl buffer_error(void *buffer, int code)
{
    static LONG n;
    const DWORD *b = (const DWORD *)buffer;
    if (InterlockedIncrement(&n) > 5)
        return;
    log_printf("adx: BUFFER INCONSISTENT (%d): %p, data %ld, room %ld, write %ld, read %ld, size %ld; carrying on\n", code,
               buffer, b[3], b[4], b[5], b[6], b[8]);
    adx_lock_log();
    log_backtrace(_AddressOfReturnAddress(), 10);
}

/* 0x1429C0, the vblank thread's turn: as the original (skipped if one is under way), holding the lock. */
int __cdecl adx_turn(void)
{
    volatile DWORD *busy = (volatile DWORD *)GA(0x00267FFCu);
    t_server = 1;
    adx_lock();
    if (g_stress == 3) {
        static DWORD first;
        if (!first)
            first = GetTickCount();
        while (GetTickCount() - first > 20000)
            Sleep(10);
    }
    if (!*busy) {
        *busy = 1;
        t_turn = 1;
        ((void(__cdecl *)(void))GA(0x0013B490u))();
        t_turn = 0;
        *busy = 0;
    }
    adx_unlock();
    return 0;
}

const HlePatch g_adx_lock_patches[] = {
    {PA(0x0013BB50u), (void *)adx_lock, "CRI ADX lock"},
    {PA(0x0013BB90u), (void *)adx_unlock, "CRI ADX unlock"},
    {PA(0x00144260u), (void *)adx_unlock_all, "CRI ADX unlock all"},
    {PA(0x0013CF20u), (void *)adx_lock, "CRI ADX nested lock"},
    {PA(0x0013CF40u), (void *)adx_unlock, "CRI ADX nested unlock"},
    {PA(0x00143FA0u), (void *)buffer_lock, "CRI ADX buffer lock"},
    {PA(0x00143FC0u), (void *)adx_unlock, "CRI ADX buffer unlock"},
    {PA(0x001429C0u), (void *)adx_turn, "CRI ADX vblank turn"},
    {PA(0x001403C0u), (void *)buffer_error, "CRI ADX buffer error"},
};
const unsigned g_adx_lock_patch_count = sizeof g_adx_lock_patches / sizeof g_adx_lock_patches[0];
