/* CRI ADX's lock, made a real lock under Wine / Proton (adx_lock.c). */
#pragma once

/* The library's lock and unlock (0x13BB50, 0x13BB90, reached through its callback pointers) and
 * "release it completely" (0x144260, which returns how many times it released; 0x144280 then
 * takes it that many times again). Same count as the original: its holder may nest, and an
 * unlock from any thread counts. */
void __cdecl adx_lock(void);
void __cdecl adx_unlock(void);
int __cdecl adx_unlock_all(void);

/* For the freeze dump: who holds the lock, its count, and how many unlocks came from another
 * thread. Nothing if the lock isn't in use. */
void adx_lock_log(void);

/* 1 to replace the library's priority lock: under Wine (Proton), or REJET_ADXLOCK=1 to test it
 * on Windows (=0 keeps the original under Wine). */
int adx_lock_wanted(void);

/* The patches hle_apply makes when adx_lock_wanted(). */
#include "hle.h"
extern const HlePatch g_adx_lock_patches[];
extern const unsigned g_adx_lock_patch_count;
