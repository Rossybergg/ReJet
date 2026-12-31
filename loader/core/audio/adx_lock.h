/* CRI ADX's lock, made a real lock (adx_lock.c). */
#pragma once

/* The library's lock and unlock (0x13BB50, 0x13BB90, reached through its callback pointers) and
 * "release it completely" (0x144260, which returns how many times it released; 0x144280 then
 * takes it that many times again). Same count as the original: its holder may nest, and an
 * unlock from any thread counts. */
void __cdecl adx_lock(void);
void __cdecl adx_unlock(void);
int __cdecl adx_unlock_all(void);

/* Around every wait an Xbox thread makes (kernel waits and sleeps, critical sections, suspending
 * itself, the vblank wait): the Xbox's priority lock only shut others out while its holder ran,
 * and the library holds it across waits (its vblank thread waits for the next vblank holding
 * it). adx_wait_begin releases the lock if this thread holds it and returns the count, which
 * adx_wait_end takes back. Both do nothing when the thread doesn't hold it (always on Windows,
 * where the lock isn't replaced). */
int adx_wait_begin(void);
void adx_wait_end(int count);

/* For the freeze dump: who holds the lock, its count, and how many unlocks came from another
 * thread. Nothing if the lock isn't in use. */
void adx_lock_log(void);

/* For the music watchdog (loader.c): how far CRI ADX's threads have counted, its "busy" flags and its open files. */
void adx_state_log(void);

/* 1 to replace the library's priority lock: the default everywhere (Wine since 0.6.0, Windows
 * since 0.6.2). REJET_ADXLOCK (env, NULL if unset) wins, then [Audio] AudioLock in rejet.ini
 * (ini, -1 if unset); 0 in either keeps the game's original lock. */
int adx_lock_choose(const char *env, int ini);
int adx_lock_wanted(void);

/* The patches hle_apply makes when adx_lock_wanted(). */
#include "hle.h"
extern const HlePatch g_adx_lock_patches[];

/* The game's calls that change a stream, locked. Prepare copies the originals' first bytes: before they're patched. */
int adx_calls_prepare(int lock); /* 0: no memory, leave them alone */
extern const HlePatch g_adx_call_patches[];
extern const unsigned g_adx_call_patch_count;

/* The stress test's part on the game's thread, once a frame (REJET_ADXSTRESS). */
void adx_stress_frame(void);
void adx_stress_close(void);

/* Is this thread in the middle of CRI ADX's vblank turn? */
int adx_in_turn(void);
extern const unsigned g_adx_lock_patch_count;
