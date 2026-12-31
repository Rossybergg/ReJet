/* The debug menu's pure parts (loader/core/ui/debugkit.c). */
#include "test.h"
#include "ui/debugkit.h"

static int feed(DebugUnlock *u, const int *in, int n)
{
    int done = 0;
    for (int i = 0; i < n; i++)
        done = debugkit_unlock(u, in[i]);
    return done;
}

void test_debugkit(void)
{
    DebugUnlock u = {0, 0};
    { /* the unlock */
        static const int pad[] = {DK_LB, DK_RB, DK_LB, DK_RB, DK_Y};
        static const int pad_restart[] = {DK_LB, DK_LB, DK_RB, DK_LB, DK_RB, DK_Y}; /* a slip, then the sequence */
        static const int pad_wrong[] = {DK_LB, DK_RB, DK_LB, DK_RB, DK_OTHER};
        static const int keys[] = {'r', 'e', 'j', 'e', 't'};
        static const int keys_caps[] = {'R', 'E', 'J', 'E', 'T'};
        static const int keys_rre[] = {'r', 'r', 'e', 'j', 'e', 't'};
        CHECK_EQ(feed(&u, pad, 5), 1);
        CHECK_EQ(feed(&u, pad, 4), 0); /* not yet */
        CHECK_EQ(debugkit_unlock(&u, DK_Y), 1);
        CHECK_EQ(feed(&u, pad_restart, 6), 1);
        CHECK_EQ(feed(&u, pad_wrong, 5), 0);
        CHECK_EQ(feed(&u, keys, 5), 1);
        CHECK_EQ(feed(&u, keys_caps, 5), 1);
        CHECK_EQ(feed(&u, keys_rre, 6), 1);
        CHECK_EQ(debugkit_unlock(&u, 'x'), 0);
    }
    /* mission numbers, as seen in play (docs/SUBSYSTEMS.md) */
    CHECK_EQ(debugkit_mission_file(0x0001006Eu), 110);
    CHECK_EQ(debugkit_mission_file(0x00010061u), 197);
    CHECK_EQ(debugkit_mission_file(0x00010064u), 100);
    CHECK_EQ(debugkit_mission_file(0x0000005Au), 90);
    CHECK_EQ(debugkit_mission_file(0x00010078u), 120);
    CHECK_EQ((long long)debugkit_mission_packed(110), 0x0001006E);
    CHECK_EQ((long long)debugkit_mission_packed(120), 0x00010078);
    CHECK_EQ(debugkit_mission_file(debugkit_mission_packed(3412)), 3412);
    { /* saving blocked: writes and creates under the save folder, never reads, nothing elsewhere */
        const wchar_t *u_dir = L"X:\\rejet\\hdd\\Partition1\\UDATA\\";
        const wchar_t *save = L"X:\\rejet\\hdd\\Partition1\\UDATA\\49470018\\ABC\\JSRFDATA.SAV";
        CHECK_EQ(debugkit_blocks_save(save, u_dir, 0x40100080u, 1, 0x60), 1); /* opened to write */
        CHECK_EQ(debugkit_blocks_save(save, u_dir, 0x80100080u, 1, 0x60), 0); /* opened to read */
        CHECK_EQ(debugkit_blocks_save(save, u_dir, 0x80100080u, 3, 0x60), 0); /* open if there, to read */
        CHECK_EQ(debugkit_blocks_save(save, u_dir, 0x80100080u, 5, 0x60), 1); /* replaced */
        CHECK_EQ(debugkit_blocks_save(save, u_dir, 0x80100080u, 2, 0x60), 1); /* created */
        CHECK_EQ(debugkit_blocks_save(save, u_dir, 0x00010000u, 1, 0x60), 1); /* deleted */
        CHECK_EQ(debugkit_blocks_save(L"x:\\REJET\\hdd\\partition1\\udata\\49470018\\SaveMeta.xbx", u_dir, 0x40000000u, 1, 0),
                 1); /* any case */
        CHECK_EQ(debugkit_blocks_save(L"X:\\rejet\\hdd\\Partition1\\UDATA\\49470018", u_dir, 0x00120117u, 3, 0x4021),
                 0); /* the title's folder, opened to list it */
        CHECK_EQ(debugkit_blocks_save(L"X:\\rejet\\hdd\\Partition1\\UDATA\\49470018\\NEW", u_dir, 0x00100001u, 2, 0x21),
                 1); /* a new save slot */
        CHECK_EQ(debugkit_blocks_save(L"X:\\rejet\\hdd\\Partition1\\UDATA\\49470018\\ABC\\", u_dir, 0x00110101u, 1, 0x4021),
                 1); /* a save slot opened to delete it, as after a refused save (the user's design, 2026-12-31) */
        CHECK_EQ(debugkit_blocks_save(save, u_dir, 0x80100080u, 1, 0x1060), 1); /* deleted on closing */
        CHECK_EQ(debugkit_blocks_save(L"X:\\rejet\\hdd\\Partition5\\Media\\x.dat", u_dir, 0x40000000u, 5, 0), 0);
        CHECK_EQ(debugkit_blocks_save(NULL, u_dir, 0x40000000u, 5, 0), 0);
    }
    { /* areas from mission file sizes (made-up sizes; the real ones are the disc's) */
        static const int files[] = {220, 110, 111, 120, 121, 90, 194, 3010, 999, 998};
        static const unsigned long sizes[] = {5000, 5000, 5000, 7000, 7000, 80, 80, 9000, 500, 500};
        DebugArea a[8];
        int n = debugkit_areas(files, sizes, 10, a, 8);
        CHECK_EQ(n, 2); /* the 80-byte scenes, the lone 3010 and the small pair are not areas */
        CHECK_EQ(a[0].first, 110);
        CHECK_EQ(a[0].count, 3);
        CHECK_EQ((long long)a[0].size, 5000);
        CHECK_EQ(a[1].first, 120);
        CHECK_EQ(a[1].count, 2);
        CHECK_EQ(debugkit_areas(files, sizes, 10, a, 1), 1); /* no more than room for */
    }
    CHECK_EQ(debugkit_known_stage(110), 12);
    CHECK_EQ(debugkit_known_stage(250), 30);
    CHECK_EQ(debugkit_known_stage(360), 21);
    CHECK_EQ(debugkit_known_stage(2620), 52);
    CHECK_EQ(debugkit_known_stage(3010), -1);
    /* the area jump waits for play */
    CHECK_EQ(debugkit_jump_ready(0x0001006Eu, 15, 30, 0), 1);
    CHECK_EQ(debugkit_jump_ready(0x0001006Eu, 63, 200, 0), 1);
    CHECK_EQ(debugkit_jump_ready(0x0001006Eu, 15, 29, 0), 0); /* just changed */
    CHECK_EQ(debugkit_jump_ready(0x0001006Eu, 9, 100, 0), 0);  /* still loading */
    CHECK_EQ(debugkit_jump_ready(0x0001006Eu, 95, 100, 0), 0); /* already leaving */
    CHECK_EQ(debugkit_jump_ready(0x0001006Eu, 15, 100, 1), 0); /* another flow object about */
    CHECK_EQ(debugkit_jump_ready(0x0000005Au, 15, 100, 0), 0); /* the title (0090): waits, an exit there froze */

    /* a player tool reaches every player once (split screen filled only the first), and only soon after it's asked */
    CHECK_EQ(debugkit_request_due(500, 0, 500), 1);   /* player 1, the same frame */
    CHECK_EQ(debugkit_request_due(500, 0, 501), 1);   /* player 2, a frame later */
    CHECK_EQ(debugkit_request_due(500, 500, 502), 0); /* done already */
    CHECK_EQ(debugkit_request_due(500, 0, 529), 1);
    CHECK_EQ(debugkit_request_due(500, 0, 530), 0);   /* too late: a player joining afterwards isn't filled */
    CHECK_EQ(debugkit_request_due(0, 0, 10), 0);      /* never asked */

    { /* the player tools: what to write (invented numbers) */
        DebugPlayerFix f = debugkit_player_fix(40, 100, 3, 30, 1, 1, 0);
        CHECK_EQ(f.set_health, 1);
        CHECK_EQ(f.health, 100);
        CHECK_EQ(f.set_cans, 1);
        CHECK_EQ(f.cans, 30);
        f = debugkit_player_fix(40, 100, 3, 30, 0, 0, 1); /* no damage: health only */
        CHECK_EQ(f.set_health, 1);
        CHECK_EQ(f.set_cans, 0);
        f = debugkit_player_fix(100, 100, 30, 30, 1, 1, 1); /* already full: nothing written */
        CHECK_EQ(f.set_health, 0);
        CHECK_EQ(f.set_cans, 0);
        f = debugkit_player_fix(-1, -1, -1, -1, 1, 1, 1); /* no player */
        CHECK_EQ(f.set_health, 0);
        CHECK_EQ(f.set_cans, 0);
        f = debugkit_player_fix(40, 100, 3, 30, 0, 0, 0); /* nothing asked */
        CHECK_EQ(f.set_health, 0);
        CHECK_EQ(f.set_cans, 0);
        f = debugkit_player_fix(40, 0, 3, 0, 1, 1, 0); /* no maximum known: leave it */
        CHECK_EQ(f.set_health, 0);
        CHECK_EQ(f.set_cans, 0);
    }

    { /* REJET_TOUR's list: all of it or nothing, so a slip doesn't quietly tour somewhere else */
        int t[3];
        CHECK_EQ(debugkit_tour("110,230,0100", t, 3), 3);
        CHECK_EQ(t[0], 110);
        CHECK_EQ(t[1], 230);
        CHECK_EQ(t[2], 100);
        CHECK_EQ(debugkit_tour("110", t, 3), 1);
        CHECK_EQ(debugkit_tour("", t, 3), 0);
        CHECK_EQ(debugkit_tour("110,", t, 3), 0);
        CHECK_EQ(debugkit_tour("110;230", t, 3), 0);
        CHECK_EQ(debugkit_tour("12345", t, 3), 0);
        CHECK_EQ(debugkit_tour("1,2,3,4", t, 3), 0); /* more than fit */
    }
}
