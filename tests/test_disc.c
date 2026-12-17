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
