/* Draw distance: the zone tests (loader/core/popin.c), on invented box-shaped zones. */
#include <stdint.h>
#include <string.h>

#include "popin.h"
#include "test.h"

/* An axis-aligned box from lo to hi as the game's six planes: a point on each face, normals outward. */
static void box(PopinVolume *v, const float lo[3], const float hi[3])
{
    for (int a = 0; a < 3; a++) {
        for (int k = 0; k < 3; k++) {
            float mid = (lo[k] + hi[k]) / 2;
            v->point[a * 2][k] = v->point[a * 2 + 1][k] = mid;
            v->normal[a * 2][k] = v->normal[a * 2 + 1][k] = 0;
        }
        v->point[a * 2][a] = lo[a];
        v->normal[a * 2][a] = -1; /* outward, as the game's */
        v->point[a * 2 + 1][a] = hi[a];
        v->normal[a * 2 + 1][a] = 1;
    }
}

typedef struct {
    unsigned char rec[POPIN_ZONE_SIZE];
} Zone;

static void zone(Zone *z, PopinVolume *sub, uint32_t *groups, uint32_t ngroups, const float lo[3], const float hi[3])
{
    uint32_t v;
    memset(z, 0, sizeof *z);
    box((PopinVolume *)z->rec, lo, hi);
    box(sub, lo, hi); /* one sub-volume, the whole zone */
    v = (uint32_t)(uintptr_t)sub;
    memcpy(z->rec + 0x90, &v, 4);
    v = 1;
    memcpy(z->rec + 0x94, &v, 4);
    v = (uint32_t)(uintptr_t)groups;
    memcpy(z->rec + 0x98, &v, 4);
    memcpy(z->rec + 0x9C, &ngroups, 4);
}

void test_popin(void)
{
    static const float lo[3] = {0, 0, 0}, hi[3] = {100, 50, 100};
    PopinVolume v;
    box(&v, lo, hi);
    {
        float in[3] = {50, 10, 50}, out[3] = {120, 10, 50};
        CHECK(popin_inside(&v, in, 0));
        CHECK(!popin_inside(&v, out, 0));
        CHECK(popin_inside(&v, out, 25)); /* 20 beyond the face: within a margin of 25 */
        CHECK(!popin_inside(&v, out, 10));
    }
    {
        float in[3] = {50, 10, 50}, out[3] = {120, 10, 50};
        CHECK(popin_outside(&v, in) <= 0);
        CHECK(popin_outside(&v, out) > 19.9f && popin_outside(&v, out) < 20.1f); /* 20 past the x face */
    }
    CHECK_EQ(popin_zone_count(0), 0);
    CHECK_EQ(popin_zone_count(1), 3);
    CHECK_EQ(popin_zone_count(2), 6);
    {
        PopinItemRange o = popin_item_range(0), n = popin_item_range(1), f = popin_item_range(2);
        CHECK(o.limit == 500.0f && o.fade_start == 450.0f); /* the game's own */
        CHECK(n.limit == 750.0f && f.limit == 1000.0f);
        CHECK(f.fade_start > 899.0f && f.fade_start < 901.0f);
        CHECK((f.limit - f.fade_start) * f.scale > 0.999f && (f.limit - f.fade_start) * f.scale < 1.001f); /* reaches 1 */
    }
    {
        /* two zones side by side in x; the camera in the first, 10 from the second */
        static Zone zones[2];
        static PopinVolume subs[2];
        static uint32_t ga[] = {3, 40}, gb[] = {7, 255, 999}; /* 999: past the mask, ignored */
        static const float lo2[3] = {100, 0, 0}, hi2[3] = {200, 50, 100};
        unsigned long mask[POPIN_GROUPS / 32] = {0};
        float eye[3] = {90, 10, 50};
        zone(&zones[0], &subs[0], ga, 2, lo, hi);
        zone(&zones[1], &subs[1], gb, 3, lo2, hi2);
        CHECK_EQ(popin_add_nearby(mask, zones[0].rec, 2, eye, 0), 1); /* the game's rule: only its own zone */
        CHECK(mask[0] & (1ul << 3));
        CHECK(!(mask[0] & (1ul << 7)));
        CHECK_EQ(popin_add_nearby(mask, zones[0].rec, 2, eye, 20), 2); /* with room: the neighbour too */
        CHECK(mask[0] & (1ul << 7));
        CHECK(mask[7] & (1ul << 31)); /* group 255 */
    }
    {
        /* four zones in a row along x, 100 wide; the camera in the first: the nearest 2 are it and the next */
        static Zone zones[4];
        static PopinVolume subs[4];
        static uint32_t g[4][1] = {{1}, {2}, {3}, {4}};
        unsigned long mask[POPIN_GROUPS / 32] = {0};
        float eye[3] = {50, 10, 50}, dist[2] = {-1, -1};
        for (int i = 0; i < 4; i++) {
            float zl[3] = {100.0f * i, 0, 0}, zh[3] = {100.0f * i + 100, 50, 100};
            zone(&zones[3 - i], &subs[3 - i], g[i], 1, zl, zh); /* stored far first: the order mustn't matter */
        }
        CHECK_EQ(popin_add_nearest(mask, zones[0].rec, 4, eye, 2, dist, 2), 2);
        CHECK_EQ(mask[0], (1ul << 1) | (1ul << 2));
        CHECK(dist[0] == 0);
        CHECK(dist[1] > 49.9f && dist[1] < 50.1f); /* 50 to the next zone's face */
        CHECK_EQ(popin_add_nearest(mask, zones[0].rec, 4, eye, 0, NULL, 0), 0); /* Original: none */
        CHECK_EQ(mask[0], (1ul << 1) | (1ul << 2)); /* and nothing added (it read and wrote pd[-1]) */
        CHECK_EQ(popin_add_nearest(mask, zones[0].rec, 4, eye, -3, dist, 2), 0);
        CHECK_EQ(mask[0], (1ul << 1) | (1ul << 2));
    }
}
