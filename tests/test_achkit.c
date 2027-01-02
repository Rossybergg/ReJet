/* Achievements (loader/core/ui/achkit.c): what unlocks them, and their file. Invented tables, not the game's. */
#include "test.h"
#include "../loader/core/ui/achkit.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

static int find(const char *key)
{
    for (int i = 0; i < achkit_count(); i++)
        if (!strcmp(achkit_def(i)->key, key))
            return i;
    return -1;
}

static int has(const int *out, int n, const char *key)
{
    for (int i = 0; i < n; i++)
        if (out[i] == find(key))
            return 1;
    return 0;
}

/* The repository's loader/res, from the tests' place (build/loader/rejet_tests.exe). */
static void res_path(char *out, int cap, const char *name)
{
    char exe[MAX_PATH], *slash;
    GetModuleFileNameA(NULL, exe, sizeof exe);
    for (int up = 0; up < 3 && (slash = strrchr(exe, '\\')) != NULL; up++)
        *slash = 0;
    snprintf(out, cap, "%s\\loader\\res\\%s", exe, name);
}

/* Every achievement has its icon: listed in rejet.rc as ACH_<its key> and there on disk (the menu falls back to the
 * trophy without one, which nobody would notice). */
static void icons(void)
{
    char rcpath[MAX_PATH], line[256], rel[MAX_PATH], png[MAX_PATH], *rc = NULL;
    FILE *f;
    long len = 0;
    res_path(rcpath, sizeof rcpath, "rejet.rc");
    f = fopen(rcpath, "rb");
    CHECK(f != NULL);
    if (!f)
        return;
    fseek(f, 0, SEEK_END);
    len = ftell(f);
    fseek(f, 0, SEEK_SET);
    rc = (char *)calloc(1, (size_t)len + 1);
    if (rc)
        fread(rc, 1, (size_t)len, f);
    fclose(f);
    CHECK(rc != NULL);
    for (int i = 0; rc && i < achkit_count(); i++) {
        const char *key = achkit_def(i)->key;
        char upper[64];
        int n = 0;
        for (; key[n] && n < 63; n++)
            upper[n] = (char)(key[n] >= 'a' && key[n] <= 'z' ? key[n] - 32 : key[n]);
        upper[n] = 0;
        snprintf(line, sizeof line, "ACH_%s RCDATA \"hud/ach/%s.png\"", upper, key);
        CHECK(strstr(rc, line) != NULL);
        snprintf(rel, sizeof rel, "hud\\ach\\%s.png", key);
        res_path(png, sizeof png, rel);
        CHECK(GetFileAttributesA(png) != INVALID_FILE_ATTRIBUTES);
    }
    free(rc);
}

void test_achkit(void)
{
    static int soul_area[ACH_SOULS_MAX];
    AchState st;
    AchSnapshot s;
    int out[ACH_MAX], n, cur, goal;
    char name[96], desc[128], file[4096];

    icons();

    /* keys are unique: they are what the file remembers */
    for (int i = 0; i < achkit_count(); i++)
        for (int j = i + 1; j < achkit_count(); j++)
            CHECK(strcmp(achkit_def(i)->key, achkit_def(j)->key) != 0);

    /* stages to the game's area numbers and back */
    CHECK_EQ(achkit_area_of_stage(0), 1);
    CHECK_EQ(achkit_area_of_stage(10), 2);
    CHECK_EQ(achkit_area_of_stage(12), 4);
    CHECK_EQ(achkit_area_of_stage(20), 6);
    CHECK_EQ(achkit_area_of_stage(24), 10);
    CHECK_EQ(achkit_area_of_stage(30), 11);
    CHECK_EQ(achkit_area_of_stage(34), 15);
    CHECK_EQ(achkit_area_of_stage(50), -1); /* a park */
    for (int a = 2; a <= 15; a++)
        CHECK_EQ(achkit_area_of_stage(achkit_stage_of_area(a)), a);

    /* every one has a title and a description (the user's wording), and no two share a title */
    for (int i = 0; i < achkit_count(); i++) {
        char other[96], od[128];
        achkit_text(i, name, sizeof name, desc, sizeof desc);
        CHECK(name[0] && desc[0]);
        CHECK(strlen(desc) < sizeof desc - 1); /* not cut short */
        for (int j = i + 1; j < achkit_count(); j++) {
            achkit_text(j, other, sizeof other, od, sizeof od);
            CHECK(strcmp(name, other));
        }
    }
    achkit_text(find("tags_dogenzaka_hill"), name, sizeof name, desc, sizeof desc);
    CHECK(!strcmp(name, "King of the Hill") && !strcmp(desc, "Spray every tag in Dogenzaka Hill."));
    achkit_text(find("combo_50k"), name, sizeof name, desc, sizeof desc);
    CHECK(!strcmp(name, "Style Points"));
    achkit_text(-1, name, sizeof name, desc, sizeof desc);
    CHECK(!name[0] && !desc[0]);

    /* nothing without a save or a story; an invented soul table: designs 10-12 in area 4, 20 in area 6 */
    for (int i = 0; i < ACH_SOULS_MAX; i++)
        soul_area[i] = -1;
    soul_area[10] = soul_area[11] = soul_area[12] = 4;
    soul_area[20] = 6;
    memset(&st, 0, sizeof st);
    memset(&s, 0, sizeof s);
    s.stage = -1;
    CHECK_EQ(achkit_update(&st, &s, out, ACH_MAX), 0);

    /* a save: the 3 starting characters (no achievement for those), one soul in area 4 */
    s.have_save = 1;
    s.soul_area = soul_area;
    s.characters = 0x46;
    s.graffiti[0] = 1u << 10 | 1u << 1; /* design 1 is a starting one: not a soul */
    s.mission = 110;
    s.chapter = 1;
    n = achkit_update(&st, &s, out, ACH_MAX);
    CHECK_EQ(n, 1); /* the 3 you start with aren't achievements */
    CHECK(has(out, n, "souls_first"));
    achkit_progress(find("souls_dogenzaka_hill"), &st, &s, &cur, &goal);
    CHECK_EQ(cur, 1);
    CHECK_EQ(goal, 3);
    achkit_progress(find("souls_all"), &st, &s, &cur, &goal);
    CHECK_EQ(goal, 4);

    /* the rest of area 4's souls, a fourth character, chapter 1's closing mission: not yet finished */
    s.graffiti[0] |= 1u << 11 | 1u << 12;
    s.characters |= 1u << 9;
    s.mission = 194;
    n = achkit_update(&st, &s, out, ACH_MAX);
    CHECK(has(out, n, "souls_dogenzaka_hill"));
    CHECK(has(out, n, "char_boogie")); /* bit 9 */
    CHECK(!has(out, n, "char_beat"));
    CHECK(!has(out, n, "chapter_1")); /* its ending may not be won yet */
    s.chapter = 2; /* its ending is won: the game counts on */
    n = achkit_update(&st, &s, out, ACH_MAX);
    CHECK(has(out, n, "chapter_1"));
    CHECK(!has(out, n, "chapter_2"));
    CHECK(!has(out, n, "souls_skyscraper_district"));
    CHECK_EQ(achkit_update(&st, &s, out, ACH_MAX), 0); /* once only */
    CHECK(!st.unlocked[find("chapter_2")]);

    /* the game's names for the characters */
    CHECK(!strcmp(achkit_character_name(7), "NT-3000"));
    CHECK(achkit_character_name(24) == 0);
    for (int c = 0; c < ACH_CHARACTERS; c++) { /* every one you unlock has its own; none you start with */
        int found = 0;
        for (int i = 0; i < achkit_count(); i++)
            found += achkit_def(i)->kind == ACH_CHARACTER && achkit_def(i)->arg == c;
        CHECK_EQ(found, c == 1 || c == 2 || c == 6 ? 0 : 1);
    }

    /* bits past 23 aren't characters */
    s.characters = 0xFF000046u;
    achkit_progress(find("crew_all"), &st, &s, &cur, &goal);
    CHECK_EQ(cur, 3);

    /* tags: the HUD's count in a story area; done only when all are, the best count kept */
    s.in_story = 1;
    s.stage = 12;
    s.tags_done = 5, s.tags_total = 16;
    CHECK(!has(out, achkit_update(&st, &s, out, ACH_MAX), "tags_dogenzaka_hill"));
    {
        AchState before = st;
        CHECK(!achkit_changed(&before, &st));
        s.tags_done = 6; /* one more tag: no unlock, but the file must keep it */
        CHECK_EQ(achkit_update(&st, &s, out, ACH_MAX), 0);
        CHECK(achkit_changed(&before, &st));
        s.tags_done = 5;
        st.tags_done[4] = 5;
    }
    s.tags_done = 3; /* a lower count for the same tags (a reload) keeps the best */
    achkit_update(&st, &s, out, ACH_MAX);
    CHECK_EQ(st.tags_done[4], 5);
    s.tags_done = 16;
    n = achkit_update(&st, &s, out, ACH_MAX);
    CHECK(has(out, n, "tags_dogenzaka_hill"));
    CHECK(!has(out, n, "tags_all"));
    achkit_progress(find("tags_all"), &st, &s, &cur, &goal);
    CHECK_EQ(cur, 1);
    CHECK_EQ(goal, 14);
    s.in_story = 0, s.stage = 13, s.tags_done = 9, s.tags_total = 9; /* versus: not counted */
    CHECK(!has(out, achkit_update(&st, &s, out, ACH_MAX), "tags_hikage_street"));
    CHECK_EQ(st.tags_total[5], 0);
    s.in_story = 1, s.tags_total = 0, s.tags_done = 0; /* no count yet */
    CHECK(!has(out, achkit_update(&st, &s, out, ACH_MAX), "tags_hikage_street"));
    s.stage = 50, s.tags_done = s.tags_total = 4; /* a park isn't a city area */
    achkit_update(&st, &s, out, ACH_MAX);
    for (int a = 0; a < ACH_AREAS; a++)
        CHECK(a == 4 || st.tags_total[a] == 0);

    /* the Stadium: its only tag is the save point's, which the game counts as 0 of 0 (found 2027-01-02) */
    s.stage = 32, s.tags_done = s.tags_total = 0, s.save_tags_done = 0, s.save_tags = 1;
    CHECK(!has(out, achkit_update(&st, &s, out, ACH_MAX), "tags_expo_stadium"));
    s.save_tags_done = 1;
    CHECK(has(out, achkit_update(&st, &s, out, ACH_MAX), "tags_expo_stadium"));
    s.stage = 13; /* anywhere else a save point's tag doesn't count */
    CHECK(!has(out, achkit_update(&st, &s, out, ACH_MAX), "tags_hikage_street"));
    CHECK_EQ(st.tags_total[5], 0);
    s.stage = 50, s.save_tags_done = s.save_tags = 0;

    /* skill: in the story only */
    s.in_story = 0, s.combo_mult = 8;
    CHECK(!has(out, achkit_update(&st, &s, out, ACH_MAX), "combo_x8"));
    s.in_story = 1;
    CHECK(has(out, achkit_update(&st, &s, out, ACH_MAX), "combo_x8"));
    CHECK(!st.unlocked[find("combo_x16")]); /* x8 isn't the top: x16 is (Y after x8) */
    s.combo_mult = 16;
    CHECK(has(out, achkit_update(&st, &s, out, ACH_MAX), "combo_x16"));
    s.combo_tricks = 49;
    CHECK(!has(out, achkit_update(&st, &s, out, ACH_MAX), "combo_50_tricks"));
    s.combo_tricks = 50;
    CHECK(has(out, achkit_update(&st, &s, out, ACH_MAX), "combo_50_tricks"));
    CHECK(st.unlocked[find("combo_20_tricks")]); /* 50 counts for 20 too */
    CHECK(!st.unlocked[find("combo_100_tricks")]);
    {
        static const char *const ladder[] = {"combo_100_tricks", "combo_250_tricks", "combo_500_tricks"};
        static const int at[] = {100, 250, 500};
        for (int l = 0; l < 3; l++) {
            s.combo_tricks = at[l] - 1;
            CHECK(!has(out, achkit_update(&st, &s, out, ACH_MAX), ladder[l]));
            s.combo_tricks = at[l];
            CHECK(has(out, achkit_update(&st, &s, out, ACH_MAX), ladder[l]));
            CHECK(achkit_group(find(ladder[l])) == 4);
        }
    }
    s.combo_tricks = 0;
    CHECK(!strcmp(achkit_def(find("combo_x8"))->title, "8 Ball") && !strcmp(achkit_def(find("combo_x16"))->title, "Maxed Out"));
    s.combo_points = 49999;
    CHECK(!has(out, achkit_update(&st, &s, out, ACH_MAX), "combo_50k"));
    s.combo_points = 50000;
    CHECK(has(out, achkit_update(&st, &s, out, ACH_MAX), "combo_50k"));

    /* the file keeps what's unlocked and the tag counts, and skips what it doesn't know */
    {
        AchState back;
        char signed_text[512], edited[4096];
        int len = achkit_write(&st, file, sizeof file);
        CHECK(len > 0);
        CHECK_EQ(achkit_read(&back, file), ACH_FILE_OK);
        CHECK(!memcmp(back.unlocked, st.unlocked, sizeof st.unlocked));
        CHECK_EQ(back.tags_done[4], 16);
        CHECK_EQ(back.tags_total[4], 16);
        CHECK_EQ(achkit_unlocked(&back), achkit_unlocked(&st));
        /* lines it doesn't know are skipped (a newer ReJet's), and counts that can't be right */
        {
            const char *body = "[Achievements]\nfrom_a_newer_rejet=1\nsouls_first=0\ncombo_x8=1\ntags4=20/16\n";
            snprintf(signed_text, sizeof signed_text, "%scheck=%08x\n", body, achkit_check(body));
            CHECK_EQ(achkit_read(&back, signed_text), ACH_FILE_OK);
            CHECK_EQ(achkit_unlocked(&back), 1);
            CHECK(back.unlocked[find("combo_x8")]);
            CHECK_EQ(back.tags_total[4], 0); /* more done than there are: ignored */
        }
        CHECK_EQ(achkit_write(&st, file, 20), -1);

        /* edited by hand (the user, 2026-12-14): not believed; emptied, to be rebuilt from the save */
        achkit_write(&st, file, sizeof file);
        snprintf(edited, sizeof edited, "combo_250k=1\r\n%s", file); /* a line added */
        CHECK_EQ(achkit_read(&back, edited), ACH_FILE_CHANGED);
        CHECK_EQ(achkit_unlocked(&back), 0);
        CHECK_EQ(back.tags_total[4], 0);
        snprintf(edited, sizeof edited, "%s", file);
        {
            char *t = strstr(edited, "tags4=16/16");
            CHECK(t != NULL);
            if (t)
                t[6] = '9'; /* a count changed: tags4=96/16 isn't believed either */
        }
        CHECK_EQ(achkit_read(&back, edited), ACH_FILE_CHANGED);
        snprintf(edited, sizeof edited, "%s", file);
        *strstr(edited, "check=") = 0; /* the checksum taken out */
        CHECK_EQ(achkit_read(&back, edited), ACH_FILE_CHANGED);
        CHECK_EQ(achkit_read(&back, "[Achievements]\ncombo_250k=1\ncheck=12345678\n"), ACH_FILE_CHANGED); /* made up */
        CHECK_EQ(achkit_unlocked(&back), 0);

        /* no file, or an empty one: nothing yet, and nothing wrong */
        CHECK_EQ(achkit_read(&back, ""), ACH_FILE_NONE);
        CHECK_EQ(achkit_read(&back, NULL), ACH_FILE_NONE);
        CHECK_EQ(achkit_read(&back, "\r\n\n  \n"), ACH_FILE_NONE);
        CHECK_EQ(achkit_unlocked(&back), 0);

        /* an editor changing CRLF to LF, or adding blank lines, isn't an edit */
        {
            char lf[4096];
            int o = 0;
            for (const char *p = file; *p && o + 2 < (int)sizeof lf; p++)
                if (*p != '\r') {
                    lf[o++] = *p;
                    if (*p == '\n' && p[1] == 't') /* before the tag lines */
                        lf[o++] = '\n';
                }
            lf[o] = 0;
            CHECK_EQ(achkit_read(&back, lf), ACH_FILE_OK);
            CHECK_EQ(achkit_unlocked(&back), achkit_unlocked(&st));
        }
    }

    /* a race won without boosting (flow states and timer modes as logged in Dogenzaka Hill's race, 2026-12-22) */
    {
        AchRace r = {0};
        AchSnapshot rs;
        memset(&rs, 0, sizeof rs);
        rs.flow_state = 15, rs.race_mode = 3;
        CHECK(!achkit_race(&r, &rs) && r.racing); /* the timer starts: a race */
        rs.flow_state = 109;
        CHECK(!achkit_race(&r, &rs) && r.racing); /* paused: still the same race */
        rs.flow_state = 24, rs.race_mode = 3;
        CHECK(achkit_race(&r, &rs) == 1 && !r.racing); /* won, no boost */
        rs.flow_state = 29, rs.race_mode = 6;
        CHECK(!achkit_race(&r, &rs)); /* once only */

        rs.flow_state = 15, rs.race_mode = 3, rs.boosting = 0;
        achkit_race(&r, &rs);
        rs.boosting = 1;
        achkit_race(&r, &rs);
        rs.boosting = 0, rs.flow_state = 26;
        CHECK(!achkit_race(&r, &rs) && !r.racing); /* won, but boosted */

        rs.flow_state = 15, rs.race_mode = 3;
        achkit_race(&r, &rs);
        rs.flow_state = 21;
        CHECK(!achkit_race(&r, &rs) && !r.racing); /* lost */
        rs.flow_state = 15, rs.race_mode = 3;
        CHECK(!achkit_race(&r, &rs) && r.racing && !r.boosted); /* the retry: a new race */
        rs.flow_state = 8, rs.race_mode = -1;
        CHECK(!achkit_race(&r, &rs) && !r.racing); /* a new mission loading: over, not won */
        rs.flow_state = 24, rs.race_mode = -1;
        CHECK(!achkit_race(&r, &rs)); /* a mission won with no race */

        AchState rst;
        int rout[ACH_MAX];
        memset(&rst, 0, sizeof rst);
        rs.race_clean_win = 1, rs.in_story = 0;
        CHECK(!has(rout, achkit_update(&rst, &rs, rout, ACH_MAX), "race_no_boost")); /* versus: not this */
        rs.in_story = 1;
        CHECK(has(rout, achkit_update(&rst, &rs, rout, ACH_MAX), "race_no_boost"));
        CHECK(achkit_group(find("race_no_boost")) == 4);
    }

    /* the page's groups: every achievement in one, in the order of the tabs */
    {
        int seen[ACH_GROUPS] = {0};
        for (int i = 0; i < achkit_count(); i++) {
            int g = achkit_group(i);
            CHECK(g >= 0 && g < ACH_GROUPS);
            if (g >= 0 && g < ACH_GROUPS)
                seen[g]++;
        }
        for (int g = 0; g < ACH_GROUPS; g++)
            CHECK(seen[g] > 0);
        CHECK(achkit_group(find("tags_all")) == 0);
        CHECK(achkit_group(find("souls_first")) == 1);
        CHECK(achkit_group(find("char_beat")) == 2);
        CHECK(achkit_group(find("crew_all")) == 2);
        CHECK(achkit_group(find("chapter_1")) == 3);
        CHECK(achkit_group(find("combo_x8")) == 4);
        CHECK(achkit_group(find("combo_x16")) == 4);
        /* the areas in the order the story first goes there: Dogenzaka Hill first (the user, 2026-12-17) */
        {
            static const int story[] = {4, 2, 3, 6, 11, 7, 9, 5, 8, 15, 14, 13, 12, 10};
            int t = 0, sl = 0;
            for (int i = 0; i < achkit_count(); i++) {
                const AchDef *d = achkit_def(i);
                if (d->kind == ACH_AREA_TAGS && t < 14)
                    CHECK_EQ(d->arg, story[t++]);
                if (d->kind == ACH_AREA_SOULS) {
                    while (sl < 14 && story[sl] == 13) /* Expo Stadium has no souls */
                        sl++;
                    CHECK(sl < 14 && d->arg == story[sl]);
                    sl++;
                }
            }
            CHECK_EQ(t, 14);
            CHECK(achkit_def(0)->kind == ACH_AREA_TAGS && achkit_def(0)->arg == 4);
        }
        CHECK(achkit_group(-1) == -1);
        CHECK(!strcmp(achkit_group_name(0), "Graffiti") && !strcmp(achkit_group_name(1), "Graffiti Souls"));
        CHECK(!strcmp(achkit_group_name(2), "Characters") && !strcmp(achkit_group_name(4), "Skill"));
        CHECK(!strcmp(achkit_group_name(5), ""));
    }

    /* the trophy wall: 7 tiles in rows of 3 (0 1 2 / 3 4 5 / 6) */
    CHECK(achkit_grid_move(0, 7, 3, 1, 0) == 1);
    CHECK(achkit_grid_move(2, 7, 3, 1, 0) == 2); /* the row's end: no wrap onto the next row */
    CHECK(achkit_grid_move(3, 7, 3, -1, 0) == 3);
    CHECK(achkit_grid_move(6, 7, 3, 1, 0) == 6); /* past the last tile */
    CHECK(achkit_grid_move(1, 7, 3, 0, 1) == 4);
    CHECK(achkit_grid_move(5, 7, 3, 0, 1) == 6); /* down onto the short last row: its last tile */
    CHECK(achkit_grid_move(6, 7, 3, 0, 1) == 6); /* the last row: stays */
    CHECK(achkit_grid_move(4, 7, 3, 0, -1) == 1);
    CHECK(achkit_grid_move(1, 7, 3, 0, -1) == 1); /* the top row: stays */
    CHECK(achkit_grid_move(9, 7, 3, 0, 0) == 0);  /* out of range: the first */
    CHECK(achkit_grid_move(0, 0, 3, 1, 0) == 0);  /* an empty group */

    /* chapters: done once the game's chapter count is past them, whatever the mission says; the staff roll (9) ends
     * the story. Never from versus or Test Runs. */
    {
        AchState c;
        AchSnapshot m;
        int o[ACH_MAX];
        memset(&c, 0, sizeof c);
        memset(&m, 0, sizeof m);
        m.have_save = 1;
        m.characters = 0x46;
        m.soul_area = soul_area;
        m.chapter = 1; /* a new game */
        achkit_update(&c, &m, o, ACH_MAX);
        CHECK(!c.unlocked[find("chapter_1")]);
        m.chapter = 3; /* a chapter 3 save, just loaded: no mission yet (the user's, 2026-12-29) */
        achkit_update(&c, &m, o, ACH_MAX);
        CHECK(c.unlocked[find("chapter_1")] && c.unlocked[find("chapter_2")] && !c.unlocked[find("chapter_3")]);
        m.mission = 994; /* the closing scenes alone don't end the story */
        m.chapter = 8;
        achkit_update(&c, &m, o, ACH_MAX);
        CHECK(c.unlocked[find("chapter_7")] && !c.unlocked[find("chapter_8")] && !c.unlocked[find("chapter_9")]);
        memset(&c, 0, sizeof c);
        m.mission = 0; /* a finished game's save: the game clears the mission and keeps the count */
        m.chapter = 9;
        achkit_update(&c, &m, o, ACH_MAX);
        CHECK(c.unlocked[find("chapter_1")] && c.unlocked[find("chapter_8")] && c.unlocked[find("chapter_9")]);
        m.chapter = 1;
        memset(&c, 0, sizeof c);
        m.mission = 3010; /* a Test Run */
        achkit_update(&c, &m, o, ACH_MAX);
        CHECK(!c.unlocked[find("chapter_1")]);
    }
}
