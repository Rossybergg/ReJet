/* disc.h: the tables of where our PAL addresses are on other discs. */
#include <string.h>

#include "test.h"
#include "../loader/core/disc.h"

void test_disc(void)
{
    static const DiscAddr t[] = {{0x11000, 0x11000}, {0x1F5C50, 0x1EF990}, {0x221630, 0x21A000}};
    CHECK(disc_lookup(t, 3, 0x11000) == 0x11000);
    CHECK(disc_lookup(t, 3, 0x1F5C50) == 0x1EF990);
    CHECK(disc_lookup(t, 3, 0x221630) == 0x21A000);
    CHECK(disc_lookup(t, 3, 0x1F5C51) == 0); /* absent */
    CHECK(disc_lookup(t, 3, 0x10000) == 0);
    CHECK(disc_lookup(t, 3, 0x300000) == 0);
    CHECK(disc_lookup(t, 0, 0x11000) == 0);

    { /* the title ID from an XBE header's certificate, which names the disc's save folder (UDATA\<title ID>) */
        static unsigned char xbe[0x200];
        unsigned base = 0x10000, cert = base + 0x180, us = 0x5345000Au;
        memcpy(xbe, "XBEH", 4);
        memcpy(xbe + 0x104, &base, 4);
        memcpy(xbe + 0x118, &cert, 4);
        memcpy(xbe + 0x188, &us, 4);
        CHECK(disc_xbe_title_id(xbe, sizeof xbe) == 0x5345000Au);
        CHECK(disc_xbe_title_id(xbe, 0x18A) == 0); /* the certificate cut off */
        CHECK(disc_xbe_title_id(xbe, 0x100) == 0);
        cert = base - 4;
        memcpy(xbe + 0x118, &cert, 4);
        CHECK(disc_xbe_title_id(xbe, sizeof xbe) == 0); /* before the header */
        memcpy(xbe, "MZ\0\0", 4);
        CHECK(disc_xbe_title_id(xbe, sizeof xbe) == 0); /* not an XBE */
        CHECK(disc_title_id() == 0x49470018u); /* PAL's until a disc is found */
        disc_set_title_id(0);
        CHECK(disc_title_id() == 0x49470018u); /* 0 is no title */
        CHECK(!strcmp(disc_label(), "PAL, title 49470018"));
        disc_set_title_id(us);
        CHECK(disc_title_id() == us);
        disc_set_title_id(0x49470018u);
    }

    /* The generated tables: PAL first and as written; every other one sorted, inside the image, and complete */
    CHECK(g_disc_count >= 2);
    CHECK(!g_discs[0].map && !g_discs[0].experimental);
    for (unsigned d = 1; d < g_disc_count; d++) {
        const DiscInfo *disc = &g_discs[d];
        int sorted = 1, inside = 1;
        CHECK(disc->map && disc->count > 100);
        CHECK(disc->count == g_discs[1].count); /* the same addresses for every disc */
        for (unsigned i = 0; i < disc->count; i++) {
            if (i && disc->map[i].pal <= disc->map[i - 1].pal)
                sorted = 0;
            if (disc->map[i].here < 0x11000 || disc->map[i].here >= 0x300000)
                inside = 0;
        }
        CHECK(sorted);
        CHECK(inside);
        CHECK(memcmp(disc->xbe_sha1, g_discs[0].xbe_sha1, 20) != 0);
    }
}
