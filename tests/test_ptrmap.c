/* The texture cache's lookup (loader/core/d3d/ptrmap.c): entries used to stay for good, so the cache filled up after
 * about 40 area changes and new textures stopped appearing (2026-12-23). */
#include <string.h>

#include "test.h"
#include "d3d/ptrmap.h"

static PtrMap g_m;

static const void *key(unsigned i)
{
    return (const void *)(size_t)(0x10000u + i * 24); /* headers sit close together, as the heap gives them */
}

void test_ptrmap(void)
{
    static int entry[3 * PTRMAP_MAX]; /* what each key should have, -1 = not in */
    static unsigned char taken[PTRMAP_MAX];
    unsigned seed = 1, in = 0;
    int wrong = 0;
    memset(&g_m, 0, sizeof g_m);
    CHECK_EQ(ptrmap_find(&g_m, key(1)), -1);
    CHECK_EQ(ptrmap_remove(&g_m, key(1)), -1);

    /* full, then one out and another in */
    for (unsigned i = 0; i < PTRMAP_MAX; i++)
        wrong += ptrmap_add(&g_m, key(i)) != (int)i;
    CHECK_EQ(wrong, 0);
    CHECK_EQ(ptrmap_add(&g_m, key(PTRMAP_MAX)), -1);
    CHECK_EQ(ptrmap_remove(&g_m, key(7)), 7);
    CHECK_EQ(ptrmap_find(&g_m, key(7)), -1);
    CHECK_EQ(ptrmap_add(&g_m, key(PTRMAP_MAX)), 7);

    /* many adds and removes in no order: everything in is found, with an entry of its own */
    memset(&g_m, 0, sizeof g_m);
    memset(entry, 0xFF, sizeof entry);
    for (int n = 0; n < 200000; n++) {
        unsigned i;
        seed = seed * 1664525u + 1013904223u;
        i = (seed >> 8) % (3 * PTRMAP_MAX);
        wrong += ptrmap_find(&g_m, key(i)) != entry[i];
        if (entry[i] >= 0) {
            wrong += ptrmap_remove(&g_m, key(i)) != entry[i];
            taken[entry[i]] = 0;
            entry[i] = -1;
            in--;
        }
        else {
            entry[i] = ptrmap_add(&g_m, key(i));
            wrong += (entry[i] < 0) != (in == PTRMAP_MAX);
            if (entry[i] >= 0) {
                wrong += taken[entry[i]];
                taken[entry[i]] = 1;
                in++;
            }
        }
    }
    for (unsigned i = 0; i < 3 * PTRMAP_MAX; i++)
        wrong += ptrmap_find(&g_m, key(i)) != entry[i];
    CHECK_EQ(wrong, 0);
}
