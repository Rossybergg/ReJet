/* Address to entry number, open addressing (ptrmap.h). Pure: tests/test_ptrmap.c. */
#include "ptrmap.h"

#include <stddef.h>

static unsigned home(const void *key)
{
    unsigned h = (unsigned)(size_t)key;
    h ^= h >> 13;
    h *= 0x9E3779B1u;
    return (h >> 8) % PTRMAP_SLOTS;
}

/* The slot holding the key, or the empty one where it would go. */
static unsigned slot_for(const PtrMap *m, const void *key)
{
    unsigned k = home(key);
    while (m->slot[k] && m->key[m->slot[k] - 1] != key)
        k = (k + 1) % PTRMAP_SLOTS;
    return k;
}

int ptrmap_find(const PtrMap *m, const void *key)
{
    return (int)m->slot[slot_for(m, key)] - 1;
}

int ptrmap_add(PtrMap *m, const void *key)
{
    unsigned e;
    if (m->nfreed)
        e = m->freed[--m->nfreed];
    else if (m->used < PTRMAP_MAX)
        e = m->used++;
    else
        return -1;
    m->key[e] = key;
    m->slot[slot_for(m, key)] = (unsigned short)(e + 1);
    return (int)e;
}

int ptrmap_remove(PtrMap *m, const void *key)
{
    unsigned hole = slot_for(m, key), k = hole;
    int e = (int)m->slot[hole] - 1;
    if (e < 0)
        return -1;
    /* close the gap: a later entry of the run moves back into it unless its home is after the gap */
    for (;;) {
        unsigned from_home;
        k = (k + 1) % PTRMAP_SLOTS;
        if (!m->slot[k])
            break;
        from_home = (k + PTRMAP_SLOTS - home(m->key[m->slot[k] - 1])) % PTRMAP_SLOTS;
        if (from_home >= (k + PTRMAP_SLOTS - hole) % PTRMAP_SLOTS) {
            m->slot[hole] = m->slot[k];
            hole = k;
        }
    }
    m->slot[hole] = 0;
    m->key[e] = NULL;
    m->freed[m->nfreed++] = (unsigned short)e;
    return e;
}
