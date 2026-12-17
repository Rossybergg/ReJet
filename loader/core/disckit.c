/* The pure part of disc.h (tested): the running disc's table, and looking addresses up in it. */
#include <stddef.h>

#include "disc.h"

static const DiscInfo *g_disc;
void (*g_disc_missing)(unsigned pal); /* disc.c logs them */

void disc_select(const DiscInfo *disc)
{
    g_disc = disc && disc->map ? disc : NULL;
}

const DiscInfo *disc_current(void)
{
    return g_disc ? g_disc : &g_discs[0];
}

unsigned disc_lookup(const DiscAddr *map, unsigned count, unsigned pal)
{
    unsigned lo = 0, hi = count;
    while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        if (map[mid].pal < pal)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo < count && map[lo].pal == pal ? map[lo].here : 0;
}

unsigned disc_addr(unsigned pal)
{
    unsigned here;
    if (!g_disc)
        return pal;
    here = disc_lookup(g_disc->map, g_disc->count, pal);
    if (here)
        return here;
    if (g_disc_missing)
        g_disc_missing(pal);
    return pal;
}
