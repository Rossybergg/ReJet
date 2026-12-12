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

/* 1 to replace the library's priority lock: the default everywhere (Wine since 0.6.0, Windows
 * since 0.6.2). REJET_ADXLOCK (env, NULL if unset) wins, then [Audio] AudioLock in rejet.ini
 * (ini, -1 if unset); 0 in either keeps the game's original lock. */
int adx_lock_choose(const char *env, int ini);
int adx_lock_wanted(void);

/* The patches hle_apply makes when adx_lock_wanted(). */
#include "hle.h"
extern const HlePatch g_adx_lock_patches[];
extern const unsigned g_adx_lock_patch_count;
