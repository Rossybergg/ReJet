/* Settings (loader/core/settings.c), on a temporary rejet.ini (REJET_INI). */
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include "settings.h"
#include "test.h"

static void write_ini(const WCHAR *path, const char *text)
{
    FILE *f = _wfopen(path, L"w");
    if (f) {
        fputs(text, f);
        fclose(f);
    }
}

/* Players edit rejet.ini by hand and old versions leave keys behind: values out of range are
 * clamped, missing keys keep the defaults, and what is saved loads back the same. */
static void load_clamp_and_round_trip(void)
{
    WCHAR dir[MAX_PATH], path[MAX_PATH], folder[MAX_PATH];
    const Settings defaults = g_settings;
    Settings saved;
    GetTempPathW(MAX_PATH, dir);
    swprintf(path, MAX_PATH, L"%srejet_test.ini", dir);
    SetEnvironmentVariableW(L"REJET_INI", path);
    write_ini(path, "[Display]\nHeight=99999\nAnisotropy=0\nAspect=2\n[Game]\nHudSize=400\n[Audio]\nVolume=-5\n[Old]\nPAL60=1\n");
    settings_load();
    CHECK_EQ(g_settings.height, 4320);   /* clamped */
    CHECK_EQ(g_settings.anisotropy, 1);  /* clamped */
    CHECK_EQ(g_settings.aspect, ASPECT_16_9);
    CHECK_EQ(g_settings.volume, 0);
    CHECK_EQ(g_settings.hud_size, 150); /* clamped */
    CHECK_EQ(g_settings.vsync, defaults.vsync); /* missing: the default */
    CHECK_EQ(g_settings.language, defaults.language);
    CHECK_EQ(g_settings.music_volume, 100); /* a settings file from before they existed: as loud as it was */
    CHECK_EQ(g_settings.effects_volume, 100);
    CHECK_EQ(defaults.hud_size, 100); /* a fresh install: the HUD at its designed size */
    CHECK_EQ(defaults.other_pads, 1); /* PlayStation and D-Input pads work out of the box */
    CHECK_EQ(defaults.pad_icons, 0);  /* with their own buttons shown */
    CHECK_EQ(defaults.rumble, 100);   /* and rumble as the game asks */
    CHECK_EQ(defaults.camera, 0);     /* the right-stick camera off until chosen; normal speed, not inverted */
    CHECK_EQ(defaults.camera_speed, 1);
    CHECK_EQ(defaults.camera_recentre, 0); /* never moves the camera by itself */
    CHECK_EQ(defaults.camera_invert_x + defaults.camera_invert_y, 0);
    g_settings.height = 1440;
    g_settings.show_fps = 1;
    CHECK_EQ(defaults.title_menu, 1); /* the ReJet title menu, the original one choice away */
    g_settings.music_volume = 40;
    g_settings.effects_volume = 0;
    g_settings.hud_size = 70;
    g_settings.title_menu = 0;
    settings_save();
    saved = g_settings;
    g_settings = defaults;
    settings_load();
    CHECK(memcmp(&g_settings, &saved, sizeof saved) == 0);
    g_settings = defaults; /* 0.12's volume for the player's own songs becomes the music's, if they were playing */
    write_ini(path, "[Audio]\nMyMusic=1\nMyMusicVolume=60\n");
    settings_load();
    CHECK_EQ(g_settings.music_volume, 60);
    g_settings = defaults;
    write_ini(path, "[Audio]\nMyMusic=0\nMyMusicVolume=60\n");
    settings_load();
    CHECK_EQ(g_settings.music_volume, 100);
    g_settings = defaults;
    write_ini(path, "[Audio]\nMyMusic=1\nMyMusicVolume=60\nMusicVolume=80\n");
    settings_load();
    CHECK_EQ(g_settings.music_volume, 80);
    settings_set_game_folder(L"D:\\Games\\JSRF");
    settings_game_folder(folder, MAX_PATH);
    CHECK(wcscmp(folder, L"D:\\Games\\JSRF") == 0);
    g_settings = defaults; /* on "Use original settings" since before 0.12: its new options stay off */
    write_ini(path, "[Display]\nHeight=960\nHud=0\n[Game]\nAchievementPopups=0\nAchievementSound=0\n");
    settings_load();
    CHECK_EQ(g_settings.title_menu + g_settings.game_buttons + g_settings.now_playing, 0);
    g_settings = defaults; /* the Classic HUD alone doesn't say that */
    write_ini(path, "[Display]\nHeight=960\nHud=0\n");
    settings_load();
    CHECK_EQ(g_settings.title_menu + g_settings.game_buttons + g_settings.now_playing, 3);
    g_settings = defaults;
    SetEnvironmentVariableW(L"REJET_INI", NULL);
    DeleteFileW(path);
}

/* A first start gets the recommended settings for the machine (loader.c), only then, so a
 * player's own choices are never overwritten; what's saved loads back (issue 2: a Steam Deck
 * rendering a 1280x960 window on its 800-high screen ran at 42 fps; its own resolution, 60). */
static void recommended_on_first_start(void)
{
    WCHAR dir[MAX_PATH], path[MAX_PATH];
    const Settings defaults = g_settings;
    const Machine deck = {1280, 800, 800, 1, LANG_ENGLISH};
    GetTempPathW(MAX_PATH, dir);
    swprintf(path, MAX_PATH, L"%srejet_test_first.ini", dir);
    SetEnvironmentVariableW(L"REJET_INI", path);
    write_ini(path, "[Game]\nFolder=D:\\Games\\JSRF\n"); /* setup has run, nothing else */
    settings_load();
    CHECK_EQ(g_settings_fresh, 1);
    settings_recommended(&g_settings, &deck);
    settings_save();
    g_settings = defaults;
    settings_load();
    CHECK_EQ(g_settings_fresh, 0); /* the next start keeps the player's settings */
    CHECK_EQ(g_settings.height, 800);
    CHECK_EQ(g_settings.aspect, ASPECT_16_10);
    CHECK_EQ(g_settings.fullscreen, 1);
    g_settings = defaults;
    SetEnvironmentVariableW(L"REJET_INI", NULL);
    DeleteFileW(path);
}

/* What the first start picks: the display's own resolution and shape in full screen, ReJet's
 * enhancements on, Windows' language if the game has it; the Deck its own lighter set. */
static void recommended_for_machines(void)
{
    static const struct {
        Machine m;
        int width, height, aspect, window_height, aa, aniso, language;
    } CASES[] = {
        {{2560, 1440, 1440, 0, LANG_ENGLISH}, 2560, 1440, ASPECT_16_9, 1080, 4, 16, GAME_LANG_ENGLISH},
        {{3840, 2160, 1440, 0, LANG_FRENCH}, 3840, 2160, ASPECT_16_9, 1080, 4, 16, GAME_LANG_FRENCH}, /* 150% */
        {{1920, 1200, 1200, 0, LANG_GERMAN}, 1920, 1200, ASPECT_16_10, 960, 4, 16, GAME_LANG_GERMAN},
        {{1366, 768, 768, 0, LANG_DUTCH}, 1366, 768, ASPECT_16_9, 600, 4, 16, GAME_LANG_ENGLISH}, /* native, no game Dutch */
        {{3440, 1440, 1440, 0, LANG_JAPANESE}, 3360, 1440, ASPECT_21_9, 1080, 4, 16, GAME_LANG_JAPANESE},
        {{1600, 1200, 1200, 0, LANG_ITALIAN}, 1600, 1200, ASPECT_4_3, 960, 4, 16, GAME_LANG_ITALIAN},
        {{1280, 800, 800, 1, LANG_SPANISH}, 1280, 800, ASPECT_16_10, 800, 1, 2, GAME_LANG_SPANISH}, /* Steam Deck */
        {{2560, 1440, 1440, 1, LANG_ENGLISH}, 1280, 800, ASPECT_16_10, 800, 1, 2, GAME_LANG_ENGLISH}, /* docked */
    };
    const Settings defaults = g_settings;
    for (size_t i = 0; i < sizeof CASES / sizeof CASES[0]; i++) {
        g_settings = defaults;
        settings_recommended(&g_settings, &CASES[i].m);
        CHECK_EQ(g_settings.width, CASES[i].width);
        CHECK_EQ(g_settings.height, CASES[i].height);
        CHECK_EQ(g_settings.aspect, CASES[i].aspect);
        CHECK_EQ(g_settings.window_height, CASES[i].window_height);
        CHECK_EQ(g_settings.antialiasing, CASES[i].aa);
        CHECK_EQ(g_settings.anisotropy, CASES[i].aniso);
        CHECK_EQ(g_settings.language, CASES[i].language);
        CHECK_EQ(g_settings.fullscreen, 1);
        CHECK_EQ(g_settings.camera, 0); /* the right-stick camera stays the player's choice (the user, 2026-12-15) */
        CHECK_EQ(g_settings.hud_style, 2); /* the ReJet HUD (Velocity design) since 2026-12-13 */
        CHECK_EQ(g_settings.draw_distance, CASES[i].m.steam_deck ? 0 : 1); /* off on the Deck: too costly there */
        CHECK_EQ(g_settings.vsync, defaults.vsync); /* unchanged: ReJet paces frames itself */
        CHECK_EQ(g_settings.high_frame_rate, 0); /* experimental: only when it's asked for (the user, 2027-01-02) */
        CHECK_EQ(g_settings.ach_popups, 1);
        CHECK_EQ(g_settings.ach_sound, 1);
    }
    /* and the original look is one switch away, keeping the resolution */
    g_settings.rumble = 0;
    g_settings.camera = 1;
    g_settings.high_frame_rate = 1;
    settings_original(&g_settings);
    CHECK_EQ(g_settings.aspect, ASPECT_4_3);
    CHECK_EQ(g_settings.height, 800); /* the docked Deck case before */
    CHECK_EQ(g_settings.hud_style, 0);
    CHECK_EQ(g_settings.draw_distance, 0);
    CHECK_EQ(g_settings.high_frame_rate, 0);
    CHECK_EQ(g_settings.game_buttons, 0); /* the game's own Xbox buttons */
    CHECK_EQ(g_settings.ach_popups, 0); /* the original has no achievement banners */
    CHECK_EQ(g_settings.ach_sound, 0);  /* nor their sound */
    CHECK_EQ(g_settings.rumble, 100);   /* the Xbox rumbled as the game asked */
    CHECK_EQ(g_settings.camera, 0);     /* and its right stick only looked around standing still */
    CHECK_EQ(g_settings.antialiasing, 1);
    CHECK_EQ(g_settings.anisotropy, 1);
    g_settings = defaults;
}

void test_settings(void)
{
    load_clamp_and_round_trip();
    recommended_on_first_start();
    recommended_for_machines();
}
