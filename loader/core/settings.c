/* User settings (see settings.h). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <wchar.h>

#include "kernel.h"
#include "settings.h"

/* Named fields: a field added to Settings must never shift the others' defaults (alpha 4 shipped
 * builds where it did: Japanese, volume 0 and the HUD-edges experiment on in a fresh install). */
Settings g_settings = {
    .width = 1280, .height = 960, .window_height = 960, .aspect = ASPECT_4_3,
    .vsync = 0, /* host vsync off: the emulated vblank paces the game */
    .fullscreen = 0, .anisotropy = 1, .show_fps = 0, .antialiasing = 1, .hud_style = 0,
    .ach_popups = 1, .ach_sound = 1, .hud_size = 100, .rumble = 100, .camera = 0, .camera_speed = 1, .other_pads = 1, .game_buttons = 1, .title_menu = 1, .volume = 100, .music_volume = 100, .effects_volume = 100, .mute_in_background = 0, .radio = 0, .radio_shuffle = 1, .now_playing = 1,
    .language = GAME_LANG_ENGLISH,
};

int g_settings_fresh;

static WCHAR g_path[MAX_PATH]; /* rejet.ini, or REJET_INI */

/* 800: the Steam Deck's screen at 16:10 (1280 x 800), and 1200 a 1920 x 1200 monitor's. */
const int SETTINGS_RENDER_H[SETTINGS_SIZE_COUNT] = {480, 720, 800, 960, 1080, 1200, 1440, 1600, 2160};
const int SETTINGS_WINDOW_H[SETTINGS_SIZE_COUNT] = {480, 600, 720, 800, 840, 960, 1080, 1200, 1440};

static int game_language(int ui_lang)
{
    switch (ui_lang) {
    case LANG_JAPANESE: return GAME_LANG_JAPANESE;
    case LANG_FRENCH: return GAME_LANG_FRENCH;
    case LANG_GERMAN: return GAME_LANG_GERMAN;
    case LANG_SPANISH: return GAME_LANG_SPANISH;
    case LANG_ITALIAN: return GAME_LANG_ITALIAN;
    default: return GAME_LANG_ENGLISH;
    }
}

void settings_recommended(Settings *s, const Machine *m)
{
    float shape = m->screen_h > 0 ? (float)m->screen_w / (float)m->screen_h : 16.0f / 9.0f;
    int best = 0;
    for (int a = 1; a < ASPECT_COUNT; a++) /* the closest shape ReJet has */
        if (fabsf(settings_aspect_ratio(a) - shape) < fabsf(settings_aspect_ratio(best) - shape))
            best = a;
    s->aspect = best;
    s->height = m->screen_h >= 240 ? m->screen_h : 960;
    s->width = ((int)(s->height * settings_aspect_ratio(best) + 0.5f) + 1) & ~1;
    s->window_height = SETTINGS_WINDOW_H[0];
    for (int i = 0; i < SETTINGS_SIZE_COUNT; i++) /* the largest window that fits comfortably */
        if (SETTINGS_WINDOW_H[i] <= m->scaled_h * 4 / 5)
            s->window_height = SETTINGS_WINDOW_H[i];
    s->fullscreen = 1;
    s->title_menu = 1;
    s->hud_style = 2; /* the ReJet HUD (the user, 2026-12-13) */
    s->draw_distance = 1;
    s->ach_popups = 1;
    s->ach_sound = 1;
    s->now_playing = 1;
    s->anisotropy = 16;
    s->antialiasing = 4;
    s->language = game_language(m->ui_lang);
    if (m->steam_deck) { /* its own screen, docked or not, and frame rate first */
        s->aspect = ASPECT_16_10;
        s->width = 1280;
        s->height = 800;
        s->window_height = 800;
        s->antialiasing = 1;
        s->anisotropy = 2;
        s->draw_distance = 0; /* Far tanks the Deck's frame rate, Nearby drops frames on a quick turn (user, 2026-12-14) */
    }
}

void settings_original(Settings *s)
{
    s->aspect = ASPECT_4_3;
    s->width = ((int)(s->height * settings_aspect_ratio(ASPECT_4_3) + 0.5f) + 1) & ~1;
    s->hud_style = 0;
    s->title_menu = 0;
    s->draw_distance = 0;
    s->high_frame_rate = 0;
    s->ach_popups = 0; /* achievements still unlock, quietly: the menu lists them */
    s->ach_sound = 0;
    s->radio = 0;
    s->now_playing = 0;
    s->game_buttons = 0;
    s->rumble = 100; /* as the game asks */
    s->camera = 0;   /* the right stick only looks around standing still */
    s->anisotropy = 1;
    s->antialiasing = 1;
}

float settings_aspect_ratio(int aspect)
{
    static const float r[ASPECT_COUNT] = {4.0f / 3.0f, 16.0f / 10.0f, 16.0f / 9.0f, 21.0f / 9.0f};
    return aspect >= 0 && aspect < ASPECT_COUNT ? r[aspect] : r[0];
}

/* rejet.ini's names for BindAct's actions: PadButton numbers in [Buttons], virtual-key codes in [Keys] */
static const WCHAR *const BIND_INI[ACT_COUNT] = {
    L"Jump", L"Boost", L"Trick1", L"Trick2", L"Spray", L"Camera", L"Shuffle", L"Map", L"Screenshot", L"PhotoMode",
    L"Forward", L"Backward", L"Left", L"Right", L"LookUp", L"LookDown", L"LookLeft", L"LookRight"};

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

void settings_load(void)
{
    WCHAR *slash;
    DWORD n = GetModuleFileNameW(NULL, g_path, MAX_PATH);
    Settings *s = &g_settings;

    if (!n || n >= MAX_PATH || !(slash = wcsrchr(g_path, L'\\'))) {
        g_path[0] = 0;
        return;
    }
    wcscpy_s(slash + 1, MAX_PATH - (slash + 1 - g_path), L"rejet.ini");
    { /* REJET_INI=<file>: another settings file */
        WCHAR alt[MAX_PATH];
        DWORD k = GetEnvironmentVariableW(L"REJET_INI", alt, MAX_PATH);
        if (k && k < MAX_PATH)
            GetFullPathNameW(alt, MAX_PATH, g_path, NULL);
    }

    g_settings_fresh = GetPrivateProfileIntW(L"Display", L"Height", -1, g_path) == -1;
#define GET(section, key, field, lo, hi) \
    s->field = clampi((int)GetPrivateProfileIntW(L##section, L##key, s->field, g_path), lo, hi)
    GET("Display", "Width", width, 320, 7680);
    GET("Display", "Height", height, 240, 4320);
    GET("Display", "WindowHeight", window_height, 240, 4320);
    GET("Display", "Aspect", aspect, 0, ASPECT_COUNT - 1);
    GET("Display", "VSync", vsync, 0, 1);
    GET("Display", "Fullscreen", fullscreen, 0, 1);
    GET("Display", "Anisotropy", anisotropy, 1, 16);
    GET("Display", "ShowFPS", show_fps, 0, 1);
    GET("Display", "Antialiasing", antialiasing, 1, 8);
    GET("Display", "Hud", hud_style, 0, 2);
    GET("Display", "DrawDistance", draw_distance, 0, 2);
    GET("Display", "HighFrameRate", high_frame_rate, 0, 1);
    GET("Game", "AchievementPopups", ach_popups, 0, 1);
    GET("Game", "AchievementSound", ach_sound, 0, 1);
    if (!g_settings_fresh && !s->hud_style && !s->ach_popups && !s->ach_sound &&
        GetPrivateProfileIntW(L"Game", L"TitleMenu", -1, g_path) == -1) /* a file from before 0.12, on "Use original settings": */
        s->title_menu = s->game_buttons = s->now_playing = 0;           /* what is new since stays off too */
    GET("Game", "HudSize", hud_size, 50, 150);
    GET("Game", "TitleMenu", title_menu, 0, 1);
    GET("Game", "Rumble", rumble, 0, 100);
    GET("Game", "Camera", camera, 0, 1);
    GET("Game", "CameraSpeed", camera_speed, 0, 2);
    GET("Game", "CameraRecentre", camera_recentre, 0, 1);
    GET("Game", "CameraInvertX", camera_invert_x, 0, 1);
    GET("Game", "CameraInvertY", camera_invert_y, 0, 1);
    GET("Input", "OtherControllers", other_pads, 0, 1);
    GET("Input", "ButtonIcons", pad_icons, 0, 4);
    GET("Input", "GameButtons", game_buttons, 0, 1);
    bind_defaults(&s->binds);
    for (int i = 0; i < ACT_COUNT; i++) {
        if (i < ACT_PAD_COUNT)
            s->binds.pad[i] = (unsigned char)clampi((int)GetPrivateProfileIntW(L"Buttons", BIND_INI[i], s->binds.pad[i], g_path), 0, 255);
        if (i != ACT_SCREENSHOT && i != ACT_PHOTO)
            s->binds.key[i] = (unsigned char)clampi((int)GetPrivateProfileIntW(L"Keys", BIND_INI[i], s->binds.key[i], g_path), 0, 255);
    }
    bind_check(&s->binds);
    GET("Audio", "Volume", volume, 0, 100);
    GET("Audio", "EffectsVolume", effects_volume, 0, 100);
    GET("Audio", "MuteInBackground", mute_in_background, 0, 1);
    GET("Audio", "MyMusic", radio, 0, 1);
    if (s->radio) /* 0.12 had a volume for the player's own songs alone */
        GET("Audio", "MyMusicVolume", music_volume, 0, 100);
    GET("Audio", "MusicVolume", music_volume, 0, 100);
    GET("Audio", "MyMusicShuffle", radio_shuffle, 0, 1);
    GET("Audio", "NowPlaying", now_playing, 0, 1);
    GET("Console", "Language", language, GAME_LANG_JAPANESE, GAME_LANG_ITALIAN);
#undef GET
    log_printf("settings: %dx%d (window height %d%s), vsync %d, anisotropy %d, language %d\n", s->width, s->height,
               s->window_height, s->fullscreen ? ", full screen" : "", s->vsync, s->anisotropy, s->language);
}

void settings_save(void)
{
    const Settings *s = &g_settings;
    if (!g_path[0])
        return;
#define PUT(section, key, field)                                                \
    do {                                                                        \
        WCHAR v[16];                                                            \
        swprintf(v, 16, L"%d", s->field);                                       \
        WritePrivateProfileStringW(L##section, L##key, v, g_path);              \
    } while (0)
    PUT("Display", "Width", width);
    PUT("Display", "Height", height);
    PUT("Display", "WindowHeight", window_height);
    PUT("Display", "Aspect", aspect);
    PUT("Display", "VSync", vsync);
    PUT("Display", "Fullscreen", fullscreen);
    PUT("Display", "Anisotropy", anisotropy);
    PUT("Display", "ShowFPS", show_fps);
    PUT("Display", "Antialiasing", antialiasing);
    PUT("Display", "Hud", hud_style);
    PUT("Display", "DrawDistance", draw_distance);
    PUT("Display", "HighFrameRate", high_frame_rate);
    PUT("Game", "AchievementPopups", ach_popups);
    PUT("Game", "AchievementSound", ach_sound);
    PUT("Game", "HudSize", hud_size);
    PUT("Game", "TitleMenu", title_menu);
    PUT("Game", "Rumble", rumble);
    PUT("Game", "Camera", camera);
    PUT("Game", "CameraSpeed", camera_speed);
    PUT("Game", "CameraRecentre", camera_recentre);
    PUT("Game", "CameraInvertX", camera_invert_x);
    PUT("Game", "CameraInvertY", camera_invert_y);
    PUT("Input", "OtherControllers", other_pads);
    PUT("Input", "ButtonIcons", pad_icons);
    PUT("Input", "GameButtons", game_buttons);
    for (int i = 0; i < ACT_COUNT; i++) {
        WCHAR v[8];
        if (i < ACT_PAD_COUNT) {
            swprintf(v, 8, L"%d", s->binds.pad[i]);
            WritePrivateProfileStringW(L"Buttons", BIND_INI[i], v, g_path);
        }
        if (i != ACT_SCREENSHOT && i != ACT_PHOTO) { /* 0: none */
            swprintf(v, 8, L"%d", s->binds.key[i]);
            WritePrivateProfileStringW(L"Keys", BIND_INI[i], v, g_path);
        }
    }
    PUT("Audio", "Volume", volume);
    PUT("Audio", "MusicVolume", music_volume);
    PUT("Audio", "EffectsVolume", effects_volume);
    PUT("Audio", "MuteInBackground", mute_in_background);
    PUT("Audio", "MyMusic", radio);
    PUT("Audio", "MyMusicShuffle", radio_shuffle);
    PUT("Audio", "NowPlaying", now_playing);
    PUT("Console", "Language", language);
#undef PUT
}

void settings_game_folder(WCHAR *out, unsigned cap)
{
    out[0] = 0;
    if (g_path[0])
        GetPrivateProfileStringW(L"Game", L"Folder", L"", out, cap, g_path);
}

void settings_file_beside(const WCHAR *name, WCHAR *out, unsigned cap)
{
    const WCHAR *slash = wcsrchr(g_path, L'\\');
    out[0] = 0;
    if (slash && (unsigned)(slash + 1 - g_path) + wcslen(name) < cap) {
        wmemcpy(out, g_path, (size_t)(slash + 1 - g_path));
        wcscpy_s(out + (slash + 1 - g_path), cap - (unsigned)(slash + 1 - g_path), name);
    }
}

int settings_audio_lock(void)
{
    return g_path[0] ? (int)GetPrivateProfileIntW(L"Audio", L"AudioLock", -1, g_path) : -1;
}

void settings_set_game_folder(const WCHAR *folder)
{
    if (g_path[0])
        WritePrivateProfileStringW(L"Game", L"Folder", folder, g_path);
}
