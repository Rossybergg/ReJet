/* CRI ADX's lock as ReJet replaces it under Wine (loader/core/audio/adx_lock.c). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "audio/adx_lock.h"
#include "test.h"

/* the mixer (audio/dsound.c) hears of the players and files; not needed here */
void dsound_adx_begin(void) {}
void dsound_adx_end(void *player) { (void)player; }
void dsound_adx_start(void *player, const char *path) { (void)player, (void)path; }

static volatile LONG g_inside, g_overlaps, g_total;

static DWORD WINAPI contender(void *arg)
{
    (void)arg;
    for (int i = 0; i < 20000; i++) {
        adx_lock();
        adx_lock(); /* nested, as the library's own calls nest */
        if (InterlockedIncrement(&g_inside) != 1)
            InterlockedIncrement(&g_overlaps);
        g_total++; /* plain increment: only safe while the lock excludes */
        InterlockedDecrement(&g_inside);
        adx_unlock();
        adx_unlock();
    }
    return 0;
}

static DWORD WINAPI try_take(void *arg)
{
    adx_lock();
    *(volatile LONG *)arg = 1;
    adx_unlock();
    return 0;
}

/* Issue 2: under Proton the library's priority lock let two threads in, its count went wrong
 * and the game thread looped in "unlock while my priority is 15" for ever (the DJ K cutscene
 * freeze on a Steam Deck). The real lock nests per thread, "unlock all" says how many it
 * released and frees it for others, and two threads are never inside together. */
static void nesting_and_unlock_all(void)
{
    volatile LONG got = 0;
    HANDLE t;
    adx_lock();
    adx_lock();
    adx_lock();
    t = CreateThread(NULL, 0, try_take, (void *)&got, 0, NULL);
    CHECK(WaitForSingleObject(t, 100) == WAIT_TIMEOUT); /* held: the other thread waits */
    CHECK_EQ(got, 0);
    CHECK_EQ(adx_unlock_all(), 3);
    CHECK(WaitForSingleObject(t, 5000) == WAIT_OBJECT_0); /* released completely: it got in */
    CHECK_EQ(got, 1);
    CloseHandle(t);
    CHECK_EQ(adx_unlock_all(), 0); /* not held: nothing to release, and no loop */
    adx_unlock();                  /* an unlock without a lock is ignored, not counted */
    for (int i = 0; i < 3; i++)    /* 0x144280 takes it back that many times */
        adx_lock();
    CHECK_EQ(adx_unlock_all(), 3);
}

static DWORD WINAPI release_once(void *arg)
{
    (void)arg;
    adx_unlock();
    return 0;
}

/* The library's count is global: an unlock from another thread counts, as on the Xbox. The
 * first replacement ignored those, left the lock held, and froze in the same cutscene. */
static void unlock_from_another_thread(void)
{
    volatile LONG got = 0;
    HANDLE t;
    adx_lock();
    t = CreateThread(NULL, 0, release_once, NULL, 0, NULL);
    WaitForSingleObject(t, INFINITE);
    CloseHandle(t);
    t = CreateThread(NULL, 0, try_take, (void *)&got, 0, NULL);
    CHECK(WaitForSingleObject(t, 5000) == WAIT_OBJECT_0); /* free again */
    CHECK_EQ(got, 1);
    CloseHandle(t);
    CHECK_EQ(adx_unlock_all(), 0); /* and no longer ours */
}

/* The Xbox's priority lock only shut others out while its holder ran: the library's vblank
 * thread waits for the next vblank holding it. Every wait releases it and takes the same count
 * back after (the third Deck freeze: the vblank thread asleep holding it, the game waiting). */
static void released_while_waiting(void)
{
    volatile LONG got = 0;
    HANDLE t;
    int held;
    adx_lock();
    adx_lock();
    held = adx_wait_begin(); /* as a kernel wait does */
    CHECK_EQ(held, 2);
    t = CreateThread(NULL, 0, try_take, (void *)&got, 0, NULL);
    CHECK(WaitForSingleObject(t, 5000) == WAIT_OBJECT_0); /* another thread gets in meanwhile */
    CHECK_EQ(got, 1);
    CloseHandle(t);
    adx_wait_end(held);
    CHECK_EQ(adx_unlock_all(), 2); /* back with the same count */
    CHECK_EQ(adx_wait_begin(), 0); /* not held: nothing to release */
    adx_wait_end(0);
}

static void excludes_other_threads(void)
{
    HANDLE t[4];
    g_inside = g_overlaps = g_total = 0;
    for (int i = 0; i < 4; i++)
        t[i] = CreateThread(NULL, 0, contender, NULL, 0, NULL);
    WaitForMultipleObjects(4, t, TRUE, INFINITE);
    for (int i = 0; i < 4; i++)
        CloseHandle(t[i]);
    CHECK_EQ(g_overlaps, 0);
    CHECK_EQ(g_total, 4 * 20000);
}

/* Issue 4: a Windows PC froze like issue 2 (game thread at priority 15 in 0x144260, the spinner
 * running), so since 0.6.2 the real lock is the default on Windows too, not only under Wine.
 * It must stay one switch away: [Audio] AudioLock=0 in rejet.ini, or REJET_ADXLOCK=0, which
 * wins over the ini so a tester can try either without editing it. */
static void on_by_default_with_a_way_back(void)
{
    CHECK_EQ(adx_lock_choose(NULL, -1), 1); /* nothing set: ReJet's lock, on Windows too */
    CHECK_EQ(adx_lock_choose(NULL, 0), 0);  /* AudioLock=0: the game's original */
    CHECK_EQ(adx_lock_choose(NULL, 1), 1);
    CHECK_EQ(adx_lock_choose("0", -1), 0); /* REJET_ADXLOCK=0 */
    CHECK_EQ(adx_lock_choose("0", 1), 0);  /* the environment wins over the ini */
    CHECK_EQ(adx_lock_choose("1", 0), 1);
}

/* A Steam Deck froze (2026-12-23) because the library's other locks still let a second thread in: each must be
 * replaced too, the enter and the leave together, or the count goes wrong. */
static void every_lock_is_replaced(void)
{
    static const unsigned at[] = {0x13BB50, 0x13BB90, 0x144260, 0x13CF20, 0x13CF40, 0x143FA0, 0x143FC0, 0x1429C0,
                                 0x1403C0};
    for (unsigned i = 0; i < sizeof at / sizeof at[0]; i++) {
        int found = 0;
        for (unsigned k = 0; k < g_adx_lock_patch_count; k++)
            found += (unsigned)g_adx_lock_patches[k].address == at[i];
        CHECK_EQ(found, 1);
    }
}

/* It froze again: the game's own calls that change a stream need the lock too, each once. */
static void every_stream_call_is_locked(void)
{
    static const unsigned at[] = {0x13B150, 0x13B530, 0x13B630, 0x13B730, 0x13B960};
    CHECK_EQ(g_adx_call_patch_count, sizeof at / sizeof at[0]);
    for (unsigned i = 0; i < sizeof at / sizeof at[0]; i++) {
        int found = 0;
        for (unsigned k = 0; k < g_adx_call_patch_count; k++)
            found += (unsigned)g_adx_call_patches[k].address == at[i];
        CHECK_EQ(found, 1);
    }
}

void test_adx_lock(void)
{
    every_lock_is_replaced();
    every_stream_call_is_locked();
    on_by_default_with_a_way_back();
    nesting_and_unlock_all();
    unlock_from_another_thread();
    released_while_waiting();
    excludes_other_threads();
}
