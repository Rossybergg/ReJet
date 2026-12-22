/* Less building pop-in, the game side (popin.h). FUN_0006B1C0 (thiscall, this 0x212408, one argument: the camera's
 * position) picks the zone holding the camera and sets its scenery groups in the mask at 0x212410, which the draw
 * passes (0x6BEF0, 0x6C140, 0x6C2D0, 0x6CBB0) read. Its 11 callers (every camera) are pointed at select_zone below,
 * which runs the game's own choice unchanged and then, with Graphics > Draw distance above Original, adds the groups
 * of the zones near the camera. The game's code is not changed: only where its calls go. */
#include <windows.h>

#include "d3d/d3d.h"
#include "kernel.h"
#include "popin.h"
#include "settings.h"
#include "disc.h"

#define SELECT_ZONE GA(0x0006B1C0u)
#define ZONE_PICKER GA(0x00212408u) /* the object: +4 the zone table (+4 zones, +8 count), +8 the 256-bit group mask */

static const DWORD CALL_SITES[] = {PA(0x1E221), PA(0x245B9), PA(0x50BB0), PA(0x50FE3), PA(0x51235), PA(0x51645),
                                   PA(0x51938), PA(0x51DC2), PA(0x7C072), PA(0xA3B14), PA(0xBF2C8)};

typedef void(__fastcall *SelectFn)(void *self, void *edx_unused, const float *eye);

static const unsigned char *g_table; /* the zone table last logged */
static int bits(const unsigned long *m)
{
    int n = 0;
    for (int i = 0; i < POPIN_GROUPS / 32; i++)
        for (unsigned long v = m[i]; v; v &= v - 1)
            n++;
    return n;
}

static void __fastcall select_zone(unsigned char *self, void *edx, const float *eye)
{
    ((SelectFn)(UINT_PTR)SELECT_ZONE)(self, edx, eye); /* the game's own choice */
    if (g_settings.draw_distance <= 0 || (UINT_PTR)self != ZONE_PICKER || !eye)
        return;
    {
        const unsigned char *table = *(const unsigned char *const *)(self + 4);
        const unsigned char *zones;
        unsigned count;
        unsigned long *mask = (unsigned long *)(self + 8);
        static ULONG logged;
        int before;
        if (!table)
            return;
        zones = *(const unsigned char *const *)(table + 4);
        count = *(const unsigned *)(table + 8);
        if (!zones || !count || count > 4096)
            return;
        if (table != g_table) {
            const PopinVolume *v = (const PopinVolume *)zones;
            g_table = table;
            log_printf("popin: %u zones; the first's normal length %.3f (frame %lu)\n", count,
                       (double)(v->normal[0][0] * v->normal[0][0] + v->normal[0][1] * v->normal[0][1] +
                                v->normal[0][2] * v->normal[0][2]), d3d_frame());
        }
        before = bits(mask);
        if (d3d_frame() - logged >= 300) { /* our test with no room must pick what the game did */
            unsigned long own[POPIN_GROUPS / 32] = {0};
            float dist[6] = {0};
            int same = 1, added;
            popin_add_nearby(own, zones, count, eye, 0);
            for (int i = 0; i < POPIN_GROUPS / 32; i++)
                same &= own[i] == mask[i];
            logged = d3d_frame();
            added = popin_add_nearest(mask, zones, count, eye, popin_zone_count(g_settings.draw_distance), dist, 6);
            log_printf("popin: draw distance %d: %d nearest zones (%.1f %.1f %.1f %.1f %.1f %.1f away), groups %d -> %d, "
                       "%s the game's pick (frame %lu)\n", g_settings.draw_distance, added, (double)dist[0],
                       (double)dist[1], (double)dist[2], (double)dist[3], (double)dist[4], (double)dist[5], before,
                       bits(mask), same ? "matches" : "DIFFERS FROM", d3d_frame());
        } else {
            popin_add_nearest(mask, zones, count, eye, popin_zone_count(g_settings.draw_distance), NULL, 0);
        }
    }
}

/* Items: FUN_00043EC0 (stdcall, one argument: where it writes the item's alpha) reads its range from three constants
 * that other code shares. For its own calls only, ReJet sets them to the setting's range and puts the game's back. */
#define ITEM_IN_RANGE GA(0x00043EC0u)
#define ITEM_FAR GA(0x001CB2E8u)
#define ITEM_FADE_START GA(0x001CB2E4u)
#define ITEM_FADE_SCALE GA(0x001CB2E0u)
static const DWORD ITEM_SITES[] = {PA(0x447D2), PA(0x44820), PA(0x44862), PA(0x448B0), PA(0x448F2), PA(0x44939), PA(0x44BCF), PA(0x44D69)};

typedef int(__stdcall *ItemInRangeFn)(float *alpha);

static int __stdcall item_in_range(float *alpha)
{
    float *limit = (float *)(UINT_PTR)ITEM_FAR, *start = (float *)(UINT_PTR)ITEM_FADE_START,
          *scale = (float *)(UINT_PTR)ITEM_FADE_SCALE;
    float old_limit = *limit, old_start = *start, old_scale = *scale;
    PopinItemRange r;
    int in;
    if (g_settings.draw_distance <= 0)
        return ((ItemInRangeFn)(UINT_PTR)ITEM_IN_RANGE)(alpha);
    r = popin_item_range(g_settings.draw_distance);
    *limit = r.limit;
    *start = r.fade_start;
    *scale = r.scale;
    in = ((ItemInRangeFn)(UINT_PTR)ITEM_IN_RANGE)(alpha);
    *limit = old_limit;
    *start = old_start;
    *scale = old_scale;
    return in;
}

static int redirect(const DWORD *sites, size_t count, DWORD target, void *to, const char *what)
{
    int n = 0;
    for (size_t i = 0; i < count; i++) {
        DWORD at = GA(sites[i]);
        unsigned char *site = (unsigned char *)(UINT_PTR)at;
        LONG rel;
        memcpy(&rel, site + 1, 4);
        if (site[0] != 0xE8 || at + 5 + (DWORD)rel != target) {
            log_printf("popin: call at %08lX isn't to the %s; left alone\n", at, what);
            continue;
        }
        rel = (LONG)((DWORD)(UINT_PTR)to - (at + 5));
        memcpy(site + 1, &rel, 4);
        n++;
    }
    return n;
}

int popin_install(void)
{
    int n = redirect(CALL_SITES, sizeof CALL_SITES / sizeof CALL_SITES[0], SELECT_ZONE, (void *)select_zone,
                     "zone picker"),
        items;
    if (*(const float *)(UINT_PTR)ITEM_FAR != 500.0f || *(const float *)(UINT_PTR)ITEM_FADE_START != 450.0f) {
        log_printf("popin: the item range constants aren't as expected; items keep the game's range\n");
        items = 0;
    } else {
        items = redirect(ITEM_SITES, sizeof ITEM_SITES / sizeof ITEM_SITES[0], ITEM_IN_RANGE, (void *)item_in_range,
                         "item range check");
    }
    log_printf("popin: %d zone picks and %d item range checks go through ReJet (Graphics > Draw distance)\n", n, items);
    return n + items;
}
