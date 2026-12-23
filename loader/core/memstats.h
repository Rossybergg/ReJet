/* Memory counters: what ReJet holds for the game's graphics, and how full its 32-bit address space is (memstats.c). */
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

enum {
    MEM_CREATED,       /* graphics resources the game asked Direct3D for */
    MEM_CREATED_BYTES, /* their data */
    MEM_DONE,          /* of those, the ones it has finished with (its last Release), which ReJet doesn't free yet */
    MEM_DONE_BYTES,
    MEM_TEX,           /* host textures alive (tex.c's cache) */
    MEM_TEX_BYTES,     /* about: their levels, without the driver's padding */
    MEM_COUNT
};

extern volatile LONG g_mem[MEM_COUNT];

static __inline void mem_add(int id, LONG n)
{
    InterlockedExchangeAdd(&g_mem[id], n);
}

/* The game opened an area's files: its line is logged once the area has settled. Any thread. */
void memstats_area(int stage);
/* Call about once a second, not from the game's thread: logs a `memory:` line every minute and for each area. */
void memstats_tick(void);
