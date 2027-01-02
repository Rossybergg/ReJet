/* Achievements: the list, what each needs, and their file (achkit.h; docs/ACHIEVEMENTS.md). Pure, for the tests. */
#include "achkit.h"
#include <stddef.h>
#include "hudkit.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Keys never change once released: they are what achievements.ini remembers. */
static const AchDef DEFS[] = {
    /* every tag in each city area (2-15), in the order the story first goes there (each area's first mission:
     * docs/SUBSYSTEMS.md), as the page lists them (the user, 2026-12-17) */
    {"tags_dogenzaka_hill", ACH_AREA_TAGS, 4, 0, "King of the Hill", "Spray every tag in Dogenzaka Hill."},
    {"tags_shibuya_terminal", ACH_AREA_TAGS, 2, 0, "Shibuya Takeover", "Spray every tag in Shibuya Terminal."},
    {"tags_chuo_street", ACH_AREA_TAGS, 3, 0, "Chuo Makeover", "Spray every tag in Chuo Street."},
    {"tags_rokkaku_dai", ACH_AREA_TAGS, 6, 0, "New Heights", "Spray every tag in Rokkaku-Dai Heights."},
    {"tags_99th_street", ACH_AREA_TAGS, 11, 0, "99 Problems", "Spray every tag in 99th Street."},
    {"tags_sewage_facility", ACH_AREA_TAGS, 7, 0, "Underground Artist", "Spray every tag in Tokyo Underground Sewage Facility."},
    {"tags_sewage_bottom", ACH_AREA_TAGS, 9, 0, "Rock Bottom", "Spray every tag in Bottom of the Sewage Facility."},
    {"tags_hikage_street", ACH_AREA_TAGS, 5, 0, "Out of the Shadows", "Spray every tag in Hikage Street."},
    {"tags_kibogaoka_hill", ACH_AREA_TAGS, 8, 0, "A Splash of Colour", "Spray every tag in Kibogaoka Hill."},
    {"tags_skyscraper_district", ACH_AREA_TAGS, 15, 0, "Above It All", "Spray every tag in Skyscraper District and Pharaoh Park."},
    {"tags_highway_zero", ACH_AREA_TAGS, 14, 0, "Road Work", "Spray every tag in Highway Zero."},
    {"tags_expo_stadium", ACH_AREA_TAGS, 13, 0, "Work in Progress", "Spray every tag in Future Site of Rokkaku Expo Stadium."},
    {"tags_dinosaurian_square", ACH_AREA_TAGS, 12, 0, "Jurassic Art", "Spray every tag in Sky Dinosaurian Square."},
    {"tags_fortified_zone", ACH_AREA_TAGS, 10, 0, "No Trespassing", "Spray every tag in Fortified Residential Zone."},
    {"tags_all", ACH_ALL_TAGS, 0, ACH_CITY_AREAS, "All City", "Spray every tag across all 14 areas of Tokyo-to."},
    /* every soul in each area that has some (the game's table gives area 13 none) */
    {"souls_dogenzaka_hill", ACH_AREA_SOULS, 4, 0, "Uphill Struggle", "Collect every Graffiti Soul in Dogenzaka Hill."},
    {"souls_shibuya_terminal", ACH_AREA_SOULS, 2, 0, "The Soul of Shibuya", "Collect every Graffiti Soul in Shibuya Terminal."},
    {"souls_chuo_street", ACH_AREA_SOULS, 3, 0, "Hidden in Plain Sight", "Collect every Graffiti Soul in Chuo Street."},
    {"souls_rokkaku_dai", ACH_AREA_SOULS, 6, 0, "High Spirits", "Collect every Graffiti Soul in Rokkaku-Dai Heights."},
    {"souls_99th_street", ACH_AREA_SOULS, 11, 0, "99 Secrets", "Collect every Graffiti Soul in 99th Street."},
    {"souls_sewage_facility", ACH_AREA_SOULS, 7, 0, "Beneath the Surface", "Collect every Graffiti Soul in Tokyo Underground Sewage Facility."},
    {"souls_sewage_bottom", ACH_AREA_SOULS, 9, 0, "Soul Searching", "Collect every Graffiti Soul in Bottom of the Sewage Facility."},
    {"souls_hikage_street", ACH_AREA_SOULS, 5, 0, "Street Secrets", "Collect every Graffiti Soul in Hikage Street."},
    {"souls_kibogaoka_hill", ACH_AREA_SOULS, 8, 0, "Lost and Found", "Collect every Graffiti Soul in Kibogaoka Hill."},
    {"souls_skyscraper_district", ACH_AREA_SOULS, 15, 0, "Stairway to Heaven", "Collect every Graffiti Soul in Skyscraper District and Pharaoh Park."},
    {"souls_highway_zero", ACH_AREA_SOULS, 14, 0, "The Road Less Travelled", "Collect every Graffiti Soul in Highway Zero."},
    {"souls_dinosaurian_square", ACH_AREA_SOULS, 12, 0, "Buried Treasure", "Collect every Graffiti Soul in Sky Dinosaurian Square."},
    {"souls_fortified_zone", ACH_AREA_SOULS, 10, 0, "Restricted Access", "Collect every Graffiti Soul in Fortified Residential Zone."},
    {"souls_first", ACH_SOULS, 0, 1, "Got Soul?", "Collect your first Graffiti Soul."},
    {"souls_50", ACH_SOULS, 0, 50, "Soul Survivor", "Collect 50 Graffiti Souls."},
    {"souls_all", ACH_SOULS, 0, 0, "Heart and Soul", "Collect every Graffiti Soul in Tokyo-to."},
    /* each character you unlock, by their bit; none for Corn (1), Gum (2) and Yo-yo (6), who are there from the start
     * (the user, 2026-12-14: what's yours from the start isn't an achievement); then all of them */
    {"char_beat", ACH_CHARACTER, 0, 0, "Back to the Beat", "Recruit Beat to the GGs."},
    {"char_combo", ACH_CHARACTER, 3, 0, "The Perfect Combo", "Recruit Combo to the GGs."},
    {"char_rhyth", ACH_CHARACTER, 4, 0, "Find Your Rhyth", "Recruit Rhyth to the GGs."},
    {"char_soda", ACH_CHARACTER, 5, 0, "Pop the Top", "Recruit Soda to the GGs."},
    {"char_nt3000", ACH_CHARACTER, 7, 0, "System Online", "Unlock NT-3000 as a playable character."},
    {"char_garam", ACH_CHARACTER, 8, 0, "Feel the Heat", "Recruit Garam to the GGs."},
    {"char_boogie", ACH_CHARACTER, 9, 0, "Boogie Nights", "Recruit Boogie to the GGs."},
    {"char_cube", ACH_CHARACTER, 10, 0, "Think Outside the Cube", "Recruit Cube to the GGs."},
    {"char_love_shockers", ACH_CHARACTER, 11, 0, "Love at First Fright", "Unlock Love Shockers as playable characters."},
    {"char_poison_jam", ACH_CHARACTER, 12, 0, "Toxic Friends", "Unlock Poison Jam as playable characters."},
    {"char_noise_tank", ACH_CHARACTER, 13, 0, "Make Some Noise", "Unlock Noise Tank as a playable character."},
    {"char_immortals", ACH_CHARACTER, 14, 0, "Legends Never Die", "Unlock Immortals as playable characters."},
    {"char_doom_riders", ACH_CHARACTER, 15, 0, "Ride or Die", "Unlock Doom Riders as playable characters."},
    {"char_rapid_99", ACH_CHARACTER, 16, 0, "Rapid Response", "Unlock Rapid 99 as playable characters."},
    {"char_pots", ACH_CHARACTER, 17, 0, "Who Let the Dog Out?", "Unlock Pots as a playable character."},
    {"char_gouji", ACH_CHARACTER, 18, 0, "The Man Behind It All", "Unlock Gouji as a playable character."},
    {"char_roboy", ACH_CHARACTER, 19, 0, "Robot Rock", "Unlock Roboy as a playable character."},
    {"char_clutch", ACH_CHARACTER, 20, 0, "Coming in Clutch", "Recruit Clutch to the GGs."},
    {"char_jazz", ACH_CHARACTER, 21, 0, "All That Jazz", "Recruit Jazz to the GGs."},
    {"char_akumu", ACH_CHARACTER, 22, 0, "The Devil You Know", "Unlock A.KU.MU as a playable character."},
    {"char_zero_beat", ACH_CHARACTER, 23, 0, "Absolute Zero", "Unlock Zero Beat as a playable character."},
    {"crew_all", ACH_CHARACTERS_N, 0, ACH_CHARACTERS, "Everyone's Here", "Unlock all 24 playable characters."},
    /* the story's chapters */
    {"chapter_1", ACH_CHAPTER, 1, 0, "Welcome to Tokyo-to", "Complete Chapter 1."},
    {"chapter_2", ACH_CHAPTER, 2, 0, "Making a Name", "Complete Chapter 2."},
    {"chapter_3", ACH_CHAPTER, 3, 0, "Taking Back the Streets", "Complete Chapter 3."},
    {"chapter_4", ACH_CHAPTER, 4, 0, "Turning Up the Heat", "Complete Chapter 4."},
    {"chapter_5", ACH_CHAPTER, 5, 0, "No Turning Back", "Complete Chapter 5."},
    {"chapter_6", ACH_CHAPTER, 6, 0, "Against the System", "Complete Chapter 6."},
    {"chapter_7", ACH_CHAPTER, 7, 0, "The City Is Ours", "Complete Chapter 7."},
    {"chapter_8", ACH_CHAPTER, 8, 0, "One Last Ride", "Complete Chapter 8."},
    {"chapter_9", ACH_CHAPTER, 9, 0, "The Future Is Now", "Complete the main story of Jet Set Radio Future."},
    /* skill */
    {"combo_x8", ACH_COMBO_MULT, 0, 8, "8 Ball", "Reach an x8 multiplier in a single combo."}, /* "Maxed Out" until x16 was
                                                                                         * seen (2026-12-17) */
    {"combo_x16", ACH_COMBO_MULT, 0, 16, "Maxed Out", "Reach the top x16 multiplier in a single combo."},
    {"combo_20_tricks", ACH_COMBO_TRICKS, 0, 20, "Smooth Operator", "Perform 20 tricks in a single combo."},
    {"combo_50_tricks", ACH_COMBO_TRICKS, 0, 50, "Fifty-Fifty", "Perform 50 tricks in a single combo."}, /* the user's
                                                                       * combos reached 35, 48, 49 and 52 (2026-12-22) */
    /* for the crazy combos some players pull off (the user, 2026-12-22) */
    {"combo_100_tricks", ACH_COMBO_TRICKS, 0, 100, "Triple Digits", "Perform 100 tricks in a single combo."},
    {"combo_250_tricks", ACH_COMBO_TRICKS, 0, 250, "Chain Reaction", "Perform 250 tricks in a single combo."},
    {"combo_500_tricks", ACH_COMBO_TRICKS, 0, 500, "Never Touch Down", "Perform 500 tricks in a single combo."},
    {"combo_50k", ACH_COMBO_POINTS, 0, 50000, "Style Points", "Score 50,000 points in a single combo."},
    {"combo_250k", ACH_COMBO_POINTS, 0, 250000, "Jet Set Legend", "Score 250,000 points in a single combo."},
    {"race_no_boost", ACH_RACE_NO_BOOST, 0, 0, "Running on Empty", "Win a race without boosting."},
};
#define NDEFS ((int)(sizeof DEFS / sizeof DEFS[0]))
typedef char ach_fits[NDEFS <= (int)sizeof(((AchState *)0)->unlocked) ? 1 : -1];

#define STADIUM 32 /* the Future Site of Rokkaku Expo Stadium's stage */

int achkit_count(void) { return NDEFS; }
const AchDef *achkit_def(int i) { return i >= 0 && i < NDEFS ? &DEFS[i] : 0; }

/* The game's English names by character bit (0x221630; its internal names at 0x1F5B90 are the same order: Bis is
 * Rhyth, YoyoB NT-3000, Sugar Boogie, TypeA Roboy, TypeB A.KU.MU). */
static const char *const CHARACTER[ACH_CHARACTERS] = {
    "Beat",      "Corn",      "Gum",         "Combo",          "Rhyth",       "Soda",
    "Yo-yo",     "NT-3000",   "Garam",       "Boogie",         "Cube",        "Love Shockers",
    "Poison Jam", "Noise Tank", "Immortals", "Doom Riders",    "Rapid 99",    "Pots",
    "Gouji",     "Roboy",     "Clutch",      "Jazz",           "A.KU.MU",     "Zero Beat",
};
/* Who joins in the story; the rest come with Jet ranks in Test Runs after it (walkthroughs agree; docs/ACHIEVEMENTS.md) */
static const unsigned STORY_CHARACTERS = 1u << 0 | 1u << 1 | 1u << 2 | 1u << 3 | 1u << 4 | 1u << 5 | 1u << 6 | 1u << 8 |
                                         1u << 9 | 1u << 10 | 1u << 20 | 1u << 21;

const char *achkit_character_name(int id) { return id >= 0 && id < ACH_CHARACTERS ? CHARACTER[id] : 0; }
int achkit_character_in_story(int id) { return id >= 0 && id < ACH_CHARACTERS && (STORY_CHARACTERS >> id & 1); }

/* The game's own mapping (0x1F5928): (stage / 10 % 10) * 10 + stage % 10 indexes it; these are its entries. */
int achkit_area_of_stage(int stage)
{
    if (stage == 0)
        return 1;
    if (stage >= 10 && stage <= 13)
        return stage - 8; /* 2-5 */
    if (stage >= 20 && stage <= 24)
        return stage - 14; /* 6-10 */
    if (stage >= 30 && stage <= 34)
        return stage - 19; /* 11-15 */
    return -1;
}

int achkit_stage_of_area(int area)
{
    if (area >= 2 && area <= 5)
        return area + 8;
    if (area >= 6 && area <= 10)
        return area + 14;
    if (area >= 11 && area <= 15)
        return area + 19;
    return -1;
}

void achkit_text(int i, char *name, int nc, char *desc, int dc)
{
    const AchDef *d = achkit_def(i);
    name[0] = desc[0] = 0;
    if (!d)
        return;
    snprintf(name, nc, "%s", d->title);
    snprintf(desc, dc, "%s", d->desc);
}

static int popcount(unsigned v)
{
    int n = 0;
    for (; v; v &= v - 1)
        n++;
    return n;
}

/* Souls owned and in all, in `area` (-1: anywhere). */
static void souls(const AchSnapshot *s, int area, int *got, int *all)
{
    *got = *all = 0;
    if (!s || !s->soul_area)
        return;
    for (int i = 0; i < ACH_SOULS_MAX; i++) {
        int a = s->soul_area[i];
        if (a < 0 || (area >= 0 && a != area))
            continue;
        (*all)++;
        if (s->graffiti[i >> 5] >> (i & 31) & 1)
            (*got)++;
    }
}

/* A chapter is finished once the game's chapter count has moved past it, so its ending has been won (the user,
 * 2026-12-14): 0x54300 adds one as each chapter ends. Nine chapters are listed but the count stops at 9, where the
 * staff roll starts: that ends the story, and so chapters 8 and 9 together. The count is right as soon as a save is
 * loaded. The mission, used until 2026-12-29, isn't: it's 0 until a story mission starts (the chapters unlocked late),
 * and the game sets it back to 0 after the ending's save (0x7DAB0: "The Future Is Now" never unlocked). */
static int chapter_done(const AchSnapshot *s, int chapter)
{
    return s->chapter > chapter || s->chapter >= ACH_STORY_DONE;
}

static int areas_tagged(const AchState *st)
{
    int n = 0;
    for (int a = 2; a <= 15; a++)
        n += st->tags_total[a] > 0 && st->tags_done[a] >= st->tags_total[a];
    return n;
}

void achkit_progress(int i, const AchState *st, const AchSnapshot *s, int *cur, int *goal)
{
    const AchDef *d = achkit_def(i);
    int have = s && s->have_save;
    *cur = *goal = 0;
    if (!d)
        return;
    switch (d->kind) {
    case ACH_AREA_TAGS:
        *cur = st->tags_done[d->arg];
        *goal = st->tags_total[d->arg];
        break;
    case ACH_ALL_TAGS:
        *cur = areas_tagged(st);
        *goal = d->goal;
        break;
    case ACH_AREA_SOULS:
        if (have)
            souls(s, d->arg, cur, goal);
        break;
    case ACH_SOULS: {
        int all;
        if (!have)
            break;
        souls(s, -1, cur, &all);
        *goal = d->goal ? d->goal : all;
        break;
    }
    case ACH_CHARACTER:
        if (have)
            *cur = (int)(s->characters >> d->arg & 1), *goal = 1;
        break;
    case ACH_CHARACTERS_N:
        if (have)
            *cur = popcount(s->characters & ((1u << ACH_CHARACTERS) - 1)), *goal = d->goal;
        break;
    case ACH_CHAPTER:
        if (have)
            *cur = chapter_done(s, d->arg), *goal = 1;
        break;
    case ACH_COMBO_MULT:
    case ACH_COMBO_TRICKS:
    case ACH_COMBO_POINTS:
    case ACH_RACE_NO_BOOST:
        break; /* earned in one go: no progress to show */
    }
    if (*goal && *cur > *goal)
        *cur = *goal;
}

static int done(int i, const AchState *st, const AchSnapshot *s)
{
    const AchDef *d = &DEFS[i];
    int cur, goal;
    switch (d->kind) {
    case ACH_RACE_NO_BOOST:
        return s->race_clean_win;
    case ACH_COMBO_MULT:
        return s->combo_mult >= d->goal;
    case ACH_COMBO_TRICKS:
        return s->combo_tricks >= d->goal;
    case ACH_COMBO_POINTS:
        return s->combo_points >= d->goal;
    default:
        achkit_progress(i, st, s, &cur, &goal);
        return goal > 0 && cur >= goal;
    }
}

int achkit_race(AchRace *r, const AchSnapshot *s)
{
    int won = s->flow_state >= 24 && s->flow_state <= 29, lost = s->flow_state >= 20 && s->flow_state <= 23;
    if (s->race_mode == 3 && !r->racing && !won && !lost) {
        r->racing = 1;
        r->boosted = 0;
    }
    if (!r->racing)
        return 0;
    if (s->boosting && !won)
        r->boosted = 1;
    if (won || lost || s->flow_state < 15) { /* its end, or a new mission loading (an area jump) */
        int clean = won && !r->boosted;
        r->racing = 0;
        return clean;
    }
    return 0;
}

int achkit_update(AchState *st, const AchSnapshot *s, int *out, int cap)
{
    int n = 0, area, tags, tags_done;
    if (!s)
        return 0;
    tags = s->tags_total, tags_done = s->tags_done;
    if (s->stage == STADIUM && tags == 0) /* its only tag is the save point's, which the game doesn't count */
        tags = s->save_tags, tags_done = s->save_tags_done;
    if (s->in_story && (area = achkit_area_of_stage(s->stage)) >= 2 && tags > 0 &&
        tags_done >= 0 && tags_done <= tags && tags < 1000) {
        if (st->tags_total[area] != tags) { /* a new count (another visit can have other tags) */
            st->tags_total[area] = (short)tags;
            st->tags_done[area] = (short)tags_done;
        } else if (tags_done > st->tags_done[area])
            st->tags_done[area] = (short)tags_done;
    }
    for (int i = 0; i < NDEFS; i++) {
        if (st->unlocked[i])
            continue;
        if (!s->in_story && DEFS[i].kind >= ACH_COMBO_MULT)
            continue; /* skill counts in the story only (versus and test runs are other rules) */
        if (done(i, st, s)) {
            st->unlocked[i] = 1;
            if (n < cap)
                out[n] = i;
            n++;
        }
    }
    return n;
}

int achkit_changed(const AchState *a, const AchState *b)
{
    return memcmp(a->unlocked, b->unlocked, sizeof a->unlocked) || memcmp(a->tags_done, b->tags_done, sizeof a->tags_done) ||
           memcmp(a->tags_total, b->tags_total, sizeof a->tags_total);
}

int achkit_unlocked(const AchState *st)
{
    int n = 0;
    for (int i = 0; i < NDEFS; i++)
        n += st->unlocked[i] != 0;
    return n;
}

/* FNV-1a over a fixed opening and each line, so a file can't be copied from another program's format. */
unsigned achkit_check(const char *text)
{
    unsigned h = 2166136261u;
    for (const char *p = "ReJet achievements 1\n"; *p; p++)
        h = (h ^ (unsigned char)*p) * 16777619u;
    for (const char *p = text; p && *p;) {
        const char *e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        while (len && (p[len - 1] == '\r' || p[len - 1] == ' ' || p[len - 1] == '\t'))
            len--;
        if (len >= 6 && !strncmp(p, "check=", 6))
            break;
        if (len) {
            for (size_t k = 0; k < len; k++)
                h = (h ^ (unsigned char)p[k]) * 16777619u;
            h = (h ^ (unsigned char)'\n') * 16777619u;
        }
        p = e ? e + 1 : 0;
    }
    return h;
}

int achkit_read(AchState *st, const char *text)
{
    int any = 0, checked = 0;
    unsigned want = 0;
    memset(st, 0, sizeof *st);
    for (const char *p = text; p && *p;) {
        const char *e = strchr(p, '\n'), *eq;
        int len = e ? (int)(e - p) : (int)strlen(p);
        char line[128];
        if (len > 0 && len < (int)sizeof line) {
            memcpy(line, p, (size_t)len);
            line[len] = 0;
            while (len && (line[len - 1] == '\r' || line[len - 1] == ' ' || line[len - 1] == '\t'))
                line[--len] = 0;
            if (len)
                any = 1;
            if (!strncmp(line, "check=", 6)) {
                checked = sscanf(line + 6, "%x", &want) == 1;
                break;
            }
            if ((eq = strchr(line, '=')) != 0) {
                int k = (int)(eq - line), a, dn, tt;
                if (sscanf(line, "tags%d=%d/%d", &a, &dn, &tt) == 3 && a >= 0 && a < ACH_AREAS && tt > 0 && tt < 1000 &&
                    dn >= 0 && dn <= tt) {
                    st->tags_done[a] = (short)dn;
                    st->tags_total[a] = (short)tt;
                } else if (atoi(eq + 1) == 1) {
                    for (int i = 0; i < NDEFS; i++)
                        if ((int)strlen(DEFS[i].key) == k && !strncmp(DEFS[i].key, line, (size_t)k))
                            st->unlocked[i] = 1;
                }
            }
        }
        else if (len >= (int)sizeof line)
            any = 1; /* a line too long for the file ReJet writes */
        p = e ? e + 1 : 0;
    }
    if (!any)
        return ACH_FILE_NONE;
    if (!checked || want != achkit_check(text)) {
        memset(st, 0, sizeof *st);
        return ACH_FILE_CHANGED;
    }
    return ACH_FILE_OK;
}

int achkit_write(const AchState *st, char *out, int cap)
{
    int o = snprintf(out, (size_t)cap, "[Achievements]\r\n");
    for (int i = 0; i < NDEFS && o >= 0 && o < cap; i++)
        if (st->unlocked[i])
            o += snprintf(out + o, (size_t)(cap - o), "%s=1\r\n", DEFS[i].key);
    for (int a = 0; a < ACH_AREAS && o >= 0 && o < cap; a++)
        if (st->tags_total[a] > 0)
            o += snprintf(out + o, (size_t)(cap - o), "tags%d=%d/%d\r\n", a, st->tags_done[a], st->tags_total[a]);
    if (o >= 0 && o < cap)
        o += snprintf(out + o, (size_t)(cap - o), "check=%08x\r\n", achkit_check(out));
    return o >= 0 && o < cap ? o : -1;
}

int achkit_group(int i)
{
    const AchDef *d = achkit_def(i);
    if (!d)
        return -1;
    switch (d->kind) {
    case ACH_AREA_TAGS:
    case ACH_ALL_TAGS: return 0;
    case ACH_AREA_SOULS:
    case ACH_SOULS: return 1;
    case ACH_CHARACTER:
    case ACH_CHARACTERS_N: return 2;
    case ACH_CHAPTER: return 3;
    default: return 4;
    }
}

const char *achkit_group_name(int group)
{
    static const char *const names[ACH_GROUPS] = {"Graffiti", "Graffiti Souls", "Characters", "Story", "Skill"};
    return group >= 0 && group < ACH_GROUPS ? names[group] : "";
}

int achkit_grid_move(int idx, int count, int cols, int dx, int dy)
{
    int col, to;
    if (count <= 0 || cols <= 0)
        return 0;
    if (idx < 0 || idx >= count)
        idx = 0;
    col = idx % cols;
    if (dx) {
        to = idx + dx;
        if (col + dx < 0 || col + dx >= cols || to < 0 || to >= count)
            return idx; /* the row's end */
        return to;
    }
    if (dy < 0)
        return idx - cols >= 0 ? idx - cols : idx;
    if (dy > 0) {
        if (idx + cols < count)
            return idx + cols;
        return idx / cols < (count - 1) / cols ? count - 1 : idx; /* a shorter last row: its last tile */
    }
    return idx;
}
