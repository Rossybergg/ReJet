#include <math.h>
#include <stdint.h>
#include <string.h>

#include "popin.h"

int popin_inside(const PopinVolume *v, const float p[3], float margin)
{
    for (int i = 0; i < 6; i++) {
        float d = (v->point[i][0] - p[0]) * v->normal[i][0] + (v->point[i][1] - p[1]) * v->normal[i][1] +
                  (v->point[i][2] - p[2]) * v->normal[i][2]; /* the game's: (plane point - p) . normal >= 0 */
        if (d < -margin)
            return 0;
    }
    return 1;
}

static uint32_t u32(const unsigned char *p)
{
    uint32_t v;
    memcpy(&v, p, sizeof v);
    return v;
}

int popin_add_nearby(unsigned long mask[POPIN_GROUPS / 32], const unsigned char *zones, unsigned count, const float p[3],
                     float margin)
{
    int matched = 0;
    for (unsigned z = 0; z < count; z++) {
        const unsigned char *zone = zones + (size_t)z * POPIN_ZONE_SIZE;
        const unsigned char *subs = (const unsigned char *)(uintptr_t)u32(zone + 0x90);
        const unsigned char *groups = (const unsigned char *)(uintptr_t)u32(zone + 0x98);
        uint32_t nsub = u32(zone + 0x94), ngroups = u32(zone + 0x9C), s;
        if (!popin_inside((const PopinVolume *)zone, p, margin) || !subs || !groups)
            continue;
        for (s = 0; s < nsub; s++)
            if (popin_inside((const PopinVolume *)(subs + (size_t)s * sizeof(PopinVolume)), p, margin))
                break;
        if (s == nsub)
            continue;
        matched++;
        for (uint32_t g = 0; g < ngroups; g++) {
            uint32_t id = u32(groups + (size_t)g * 4);
            if (id < POPIN_GROUPS)
                mask[id >> 5] |= 1ul << (id & 31);
        }
    }
    return matched;
}

float popin_outside(const PopinVolume *v, const float p[3])
{
    float worst = -1e30f;
    for (int i = 0; i < 6; i++) {
        float d = (p[0] - v->point[i][0]) * v->normal[i][0] + (p[1] - v->point[i][1]) * v->normal[i][1] +
                  (p[2] - v->point[i][2]) * v->normal[i][2]; /* past plane i, along its outward normal */
        if (d > worst)
            worst = d;
    }
    return worst;
}

float popin_zone_distance(const unsigned char *zone, const float p[3])
{
    const unsigned char *subs = (const unsigned char *)(uintptr_t)u32(zone + 0x90);
    uint32_t nsub = u32(zone + 0x94);
    float main, best = 1e30f;
    if (!subs || !nsub || !u32(zone + 0x98) || !u32(zone + 0x9C))
        return -1;
    main = popin_outside((const PopinVolume *)zone, p);
    for (uint32_t s = 0; s < nsub; s++) {
        float d = popin_outside((const PopinVolume *)(subs + (size_t)s * sizeof(PopinVolume)), p);
        if (d < best)
            best = d;
    }
    best = best > main ? best : main;
    return best > 0 ? best : 0;
}

int popin_add_nearest(unsigned long mask[POPIN_GROUPS / 32], const unsigned char *zones, unsigned count, const float p[3],
                      int nearest, float *dist, int nd)
{
    enum { MAXN = 16 };
    int pick[MAXN], n = 0;
    float pd[MAXN];
    if (nearest <= 0) /* none wanted: the insertion below would index pd[-1] (review 2026-12-14) */
        return 0;
    if (nearest > MAXN)
        nearest = MAXN;
    for (unsigned z = 0; z < count; z++) { /* keep the `nearest` closest, sorted */
        float d = popin_zone_distance(zones + (size_t)z * POPIN_ZONE_SIZE, p);
        int i;
        if (d < 0)
            continue;
        if (n == nearest && d >= pd[n - 1])
            continue;
        i = n < nearest ? n++ : n - 1;
        while (i > 0 && pd[i - 1] > d) {
            pd[i] = pd[i - 1];
            pick[i] = pick[i - 1];
            i--;
        }
        pd[i] = d;
        pick[i] = (int)z;
    }
    for (int i = 0; i < n; i++) {
        const unsigned char *zone = zones + (size_t)pick[i] * POPIN_ZONE_SIZE;
        const unsigned char *groups = (const unsigned char *)(uintptr_t)u32(zone + 0x98);
        uint32_t ngroups = u32(zone + 0x9C);
        for (uint32_t g = 0; g < ngroups; g++) {
            uint32_t id = u32(groups + (size_t)g * 4);
            if (id < POPIN_GROUPS)
                mask[id >> 5] |= 1ul << (id & 31);
        }
        if (i < nd)
            dist[i] = pd[i];
    }
    return n;
}

int popin_zone_count(int level)
{
    return level <= 0 ? 0 : level == 1 ? 3 : 6;
}

PopinItemRange popin_item_range(int level)
{
    PopinItemRange r = {500.0f, 450.0f, 0.02f}; /* the game's own (0x1CB2E8, 0x1CB2E4, 0x1CB2E0) */
    if (level > 0) {
        r.limit = level == 1 ? 750.0f : 1000.0f;
        r.fade_start = r.limit * 0.9f;
        r.scale = 1.0f / (r.limit - r.fade_start);
    }
    return r;
}
