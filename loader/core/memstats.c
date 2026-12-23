/* Memory counters (memstats.h). One `memory:` line a minute, and one for each area once it has settled, so the same
 * area can be compared between visits: tools/memory_tour.py does that. The walk over the address space takes a
 * millisecond or so, so it runs on the watchdog's thread (loader.c), never the game's. */
#include "memstats.h"

#include <psapi.h>

#include "kernel.h"

#define EVERY_S 60
#define SETTLE_S 10 /* after an area's files are opened: loaded, drawn and its textures uploaded */

volatile LONG g_mem[MEM_COUNT];
static volatile LONG g_stage = -1, g_area_wait;

void memstats_area(int stage)
{
    InterlockedExchange(&g_stage, stage);
    InterlockedExchange(&g_area_wait, SETTLE_S);
}

static unsigned mb(SIZE_T bytes)
{
    return (unsigned)(bytes >> 20);
}

static void report(const char *why)
{
    MEMORY_BASIC_INFORMATION m;
    PROCESS_MEMORY_COUNTERS_EX pmc;
    SIZE_T free_bytes = 0, largest = 0;
    const char *p = NULL;
    memset(&pmc, 0, sizeof pmc);
    GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&pmc, sizeof pmc);
    while (VirtualQuery(p, &m, sizeof m)) {
        const char *next = (const char *)m.BaseAddress + m.RegionSize;
        if (m.State == MEM_FREE) {
            free_bytes += m.RegionSize;
            if (m.RegionSize > largest)
                largest = m.RegionSize;
        }
        if (next <= p) /* the top of the address space */
            break;
        p = next;
    }
    log_printf("memory: %s, stage %02ld: in use %u MB, address space free %u MB (largest %u MB); resources %ld made "
               "(%u MB), %ld finished with (%u MB); textures %ld (%u MB)\n",
               why, g_stage, mb(pmc.PrivateUsage), mb(free_bytes), mb(largest), g_mem[MEM_CREATED],
               mb((ULONG)g_mem[MEM_CREATED_BYTES]), g_mem[MEM_DONE], mb((ULONG)g_mem[MEM_DONE_BYTES]), g_mem[MEM_TEX],
               mb((ULONG)g_mem[MEM_TEX_BYTES]));
}

void memstats_tick(void)
{
    static unsigned seconds; /* one caller: the watchdog's thread */
    if (g_area_wait > 0 && InterlockedDecrement(&g_area_wait) == 0)
        report("area");
    if (++seconds % EVERY_S == 0)
        report("minute");
}
