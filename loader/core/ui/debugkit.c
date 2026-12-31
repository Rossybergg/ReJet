#include <wchar.h>
#include "ui/debugkit.h"

int debugkit_unlock(DebugUnlock *u, int input)
{
    static const int pad[] = {DK_LB, DK_RB, DK_LB, DK_RB, DK_Y};
    static const char keys[] = "rejet";
    int done = 0;
    if (input >= DK_LB) {
        u->pad = input == pad[u->pad] ? u->pad + 1 : input == pad[0];
        if (u->pad == (int)(sizeof pad / sizeof *pad)) {
            u->pad = 0;
            done = 1;
        }
    }
    else {
        if (input >= 'A' && input <= 'Z')
            input += 'a' - 'A';
        u->keys = input == keys[u->keys] ? u->keys + 1 : input == keys[0];
        if (u->keys == (int)(sizeof keys - 1)) {
            u->keys = 0;
            done = 1;
        }
    }
    return done;
}

int debugkit_mission_file(unsigned long packed)
{
    unsigned long hi = packed >> 16, lo = packed & 0xFFFF;
    return (int)((hi / 10 % 10) * 1000 + (hi % 10) * 100 + (lo / 10 % 10) * 10 + lo % 10);
}

unsigned long debugkit_mission_packed(int file)
{
    return (unsigned long)(file / 100) << 16 | (unsigned long)(100 + file % 100);
}

int debugkit_tour(const char *list, int *out, int cap)
{
    int n = 0;
    for (;;) {
        int file = 0, digits = 0;
        for (; *list >= '0' && *list <= '9' && digits < 5; list++, digits++)
            file = file * 10 + (*list - '0');
        if (!digits || file <= 0 || file > 9999 || n == cap || (*list && *list != ','))
            return 0;
        out[n++] = file;
        if (!*list++)
            return n;
    }
}

int debugkit_blocks_save(const wchar_t *host, const wchar_t *udata, unsigned long access, unsigned long disposition,
                         unsigned long options)
{
    const unsigned long writes = 0x40000000u /* GENERIC_WRITE */ | 0x10000000u /* GENERIC_ALL */ | 0x2 | 0x4 | 0x10 |
                                 0x100 /* write data, append, EA, attributes */ | 0x10000u /* DELETE */;
    size_t n;
    if (!host || !udata || !*udata)
        return 0;
    n = wcslen(udata);
    if (_wcsnicmp(host, udata, n))
        return 0;
    if (options & 0x1000) /* FILE_DELETE_ON_CLOSE */
        return 1;
    if (options & 1) /* FILE_DIRECTORY_FILE: a new folder (a save slot), or one opened to be deleted with all that's in it,
                      * which is how the game clears up after a save that was refused */
        return disposition == 2 || (access & (0x10000u | 0x10000000u));
    return (access & writes) || disposition == 0 || disposition == 2 || disposition == 4 || disposition == 5;
}

int debugkit_jump_ready(unsigned long mission, unsigned long state, unsigned long stable_frames, int other_flow_recent)
{
    return (mission >> 16) >= 1 && state >= 15 && !(state >= 93 && state <= 118) && stable_frames >= 30 && !other_flow_recent;
}

int debugkit_areas(const int *files, const unsigned long *sizes, int n, DebugArea *out, int cap)
{
    int na = 0;
    for (int i = 0; i < n; i++) {
        int k;
        if (sizes[i] < 1024)
            continue;
        for (k = 0; k < na && out[k].size != sizes[i]; k++)
            ;
        if (k == na) {
            if (na == cap)
                continue;
            out[na].size = sizes[i];
            out[na].first = files[i];
            out[na].count = 0;
            na++;
        }
        out[k].count++;
        if (files[i] < out[k].first)
            out[k].first = files[i];
    }
    for (int i = 0; i < na;) { /* drop the lone ones (one-off missions), keep the order of the rest */
        if (out[i].count < 2) {
            for (int j = i; j + 1 < na; j++)
                out[j] = out[j + 1];
            na--;
        }
        else
            i++;
    }
    for (int i = 1; i < na; i++) /* by first mission (insertion sort: a few dozen) */
        for (int j = i; j > 0 && out[j].first < out[j - 1].first; j--) {
            DebugArea t = out[j];
            out[j] = out[j - 1];
            out[j - 1] = t;
        }
    return na;
}

int debugkit_known_stage(int first_mission)
{
    /* each confirmed with the area jump (2026-12-13): the first mission, then the stage the HUD saw load */
    static const int known[][2] = {{100, 0},   {110, 12},  {120, 10},  {230, 11},  {240, 20},
                                        {250, 30},  {360, 21},  {370, 23},  {450, 13},  {460, 22},
                                        {470, 34},  {480, 33},  {510, 32},  {660, 31},  {750, 24},
                                        {2600, 50}, {2610, 51}, {2620, 52}};
    for (unsigned i = 0; i < sizeof known / sizeof *known; i++)
        if (known[i][0] == first_mission)
            return known[i][1];
    return -1;
}

DebugPlayerFix debugkit_player_fix(int health, int health_max, int cans, int cans_max, int want_health, int want_cans,
                                   int no_damage)
{
    DebugPlayerFix fix = {0, 0, 0, 0};
    if ((want_health || no_damage) && health >= 0 && health_max > 0 && health < health_max) {
        fix.set_health = 1;
        fix.health = health_max;
    }
    if (want_cans && cans >= 0 && cans_max > 0 && cans < cans_max) {
        fix.set_cans = 1;
        fix.cans = cans_max;
    }
    return fix;
}

int debugkit_request_due(unsigned long asked, unsigned long done, unsigned long now)
{
    return asked && done != asked && now - asked < DEBUG_REQUEST_FRAMES;
}
