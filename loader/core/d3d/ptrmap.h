/* A fixed-size map from an address to an entry number: the texture cache's lookup (tex.c). It hands out the entry
 * numbers itself, 0 to PTRMAP_MAX - 1, and gives a removed one to a later address. Zeroed is empty. */
#pragma once

#define PTRMAP_MAX 4096
#define PTRMAP_SLOTS (PTRMAP_MAX * 2)

typedef struct PtrMap {
    const void *key[PTRMAP_MAX];       /* by entry; NULL = free */
    unsigned short slot[PTRMAP_SLOTS]; /* entry + 1, 0 = empty */
    unsigned short freed[PTRMAP_MAX];  /* entries to hand out again */
    unsigned used, nfreed;             /* entries ever handed out, and how many of those are free */
} PtrMap;

int ptrmap_find(const PtrMap *m, const void *key);   /* its entry, or -1 */
int ptrmap_add(PtrMap *m, const void *key);          /* a new entry for a key that isn't in; -1 when full */
int ptrmap_remove(PtrMap *m, const void *key);       /* the entry it had, or -1 */
