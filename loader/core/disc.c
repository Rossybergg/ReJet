/* Which disc is running (disc.h); the tables and lookups are in disckit.c. */
#include <string.h>

#include "disc.h"
#include "env.h"
#include "kernel.h"
#include "xboxkrnl_impl.h"

extern void (*g_disc_missing)(unsigned pal);

static void missing(unsigned pal)
{
    static unsigned n;
    if (n++ < 20)
        log_printf("disc: no %s address for PAL 0x%06X (a bug: tools/loader/gen_disc_maps.py)\n", disc_current()->name,
                   pal);
}

static unsigned g_title_id = 0x49470018u;

unsigned disc_title_id(void)
{
    return g_title_id;
}

/* The XBE header's certificate address (0x118, against the base at 0x104), then its title ID (+8). */
static void read_title_id(const unsigned char *xbe, unsigned long size)
{
    unsigned base, cert, id;
    if (size < 0x120)
        return;
    memcpy(&base, xbe + 0x104, 4);
    memcpy(&cert, xbe + 0x118, 4);
    if (cert < base || cert - base > size - 12)
        return;
    memcpy(&id, xbe + (cert - base) + 8, 4);
    g_title_id = id;
}

const DiscInfo *disc_find(const unsigned char *xbe_file, unsigned long xbe_size)
{
    unsigned char digest[20];
    g_disc_missing = missing;
    sha1_digest(xbe_file, xbe_size, digest);
    for (unsigned i = 0; i < g_disc_count; i++)
        if (!memcmp(digest, g_discs[i].xbe_sha1, sizeof digest)) {
            if (g_discs[i].experimental && !env_flag("REJET_OTHERDISCS"))
                return NULL;
            read_title_id(xbe_file, xbe_size);
            return &g_discs[i];
        }
    return NULL;
}
