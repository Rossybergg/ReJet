/* The pure part of disc.h (tested): the running disc's table, and looking addresses up in it. */
#include <stddef.h>
#include <stdio.h>
#include <string.h>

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

static unsigned g_title_id = 0x49470018u;

unsigned disc_title_id(void)
{
    return g_title_id;
}

void disc_set_title_id(unsigned id)
{
    if (id)
        g_title_id = id;
}

/* The XBE header's certificate address (0x118, against the base at 0x104), then its title ID (+8). */
unsigned disc_xbe_title_id(const unsigned char *xbe, unsigned long size)
{
    unsigned base, cert, id;
    if (!xbe || size < 0x120 || memcmp(xbe, "XBEH", 4))
        return 0;
    memcpy(&base, xbe + 0x104, 4);
    memcpy(&cert, xbe + 0x118, 4);
    if (cert < base || cert - base > size - 12)
        return 0;
    memcpy(&id, xbe + (cert - base) + 8, 4);
    return id;
}

const char *disc_label(void)
{
    static char label[48];
    snprintf(label, sizeof label, "%s, title %08X", disc_current()->name, g_title_id);
    return label;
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
