/* Which render target Boost trails off treats as the boost's small one (loader/core/d3d/boost.c). */
#include "test.h"
#include "d3d/boost.h"

void test_boost(void)
{
    CHECK(boost_small_target(0, 1, 128, 128));  /* boosting, trails off */
    CHECK(!boost_small_target(1, 1, 128, 128)); /* trails on: the game's own effect */
    CHECK(!boost_small_target(0, 1, 512, 512));
    /* The graffiti editor's canvas below size L is 128x128 too: it went invisible while every 128x128
     * target was taken for the boost's (2026-12-13). */
    CHECK(!boost_small_target(0, 0, 128, 128));
}
