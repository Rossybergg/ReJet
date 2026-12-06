/* User settings: rejet.ini next to ReJet.exe. Every option defaults to the original
 * behaviour, except where noted; environment variables (REJET_*) used for debugging still
 * override where they exist. The in-game ReJet menu (ui/menu.c) changes them and saves them
 * back, so they are kept between sessions. */
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

/* Game language index (docs/SUBSYSTEMS.md): what the console's language setting maps to. */
enum { GAME_LANG_JAPANESE = 0, GAME_LANG_ENGLISH = 1, GAME_LANG_FRENCH = 2, GAME_LANG_GERMAN = 3, GAME_LANG_SPANISH = 4, GAME_LANG_ITALIAN = 5 };

enum { ASPECT_4_3, ASPECT_16_10, ASPECT_16_9, ASPECT_21_9, ASPECT_COUNT };

/* Width / height of an aspect setting. */
float settings_aspect_ratio(int aspect);

typedef struct Settings {
    /* [Display] */
    int width, height; /* render resolution (default 1280x960; the Xbox renders 640x480) */
    int window_height; /* window height in Windows' scaled pixels (default 960; the aspect's shape, fitted to the screen) */
    int aspect;        /* ASPECT_*: 4:3 is the original; wider ones are Hor+ (more visible at the sides) */
    int vsync;         /* 1 = also wait for the monitor's refresh when presenting (default 0: the emulated
                          vblank already paces the game at 60 Hz, and the extra wait could halve the frame rate) */
    int fullscreen;    /* 1 = borderless window over the whole monitor */
    int anisotropy;    /* texture filtering: 1 = as the game asks (default), 2-16 = anisotropic */
    int show_fps;      /* frame-rate counter in the corner */
    int antialiasing;  /* MSAA samples: 1 = off (default, as the Xbox), 2, 4 or 8 */
    int hud_style;     /* 0 = Classic (the game's own HUD), 1 = ReJet (our HUD, docs/HUD.md) */
    int boost_trails;  /* 1 = the boost's half-opacity speed trails (the Xbox's); 0 = the plain scene (default, the user's choice) */
    /* [Audio] */
    int volume;             /* master volume in percent (default 100) */
    int mute_in_background; /* silent while another program has the focus */
    /* [Console] */
    int language;  /* GAME_LANG_* (default English); the console always runs at 60 Hz (PAL60) */
} Settings;

extern Settings g_settings;

/* 1 when rejet.ini had no display settings yet (the first start): loader.c then picks defaults for
 * the machine, such as the Steam Deck preset. */
extern int g_settings_fresh;

/* The Steam Deck preset: its own 1280 x 800 (16:10) screen in full screen, so nothing is scaled;
 * no anti-aliasing (the most graphics time, and a 7-inch screen hides jagged edges); 2x texture
 * filtering (nearly free, keeps roads sharp); boost trails off. VSync stays as the default. */
void settings_steam_deck(Settings *s);

/* Load rejet.ini (missing keys keep their defaults). Called once at startup. */
void settings_load(void);

/* Write the current settings back to rejet.ini. */
void settings_save(void);

/* [Game] Folder: where the game's files are (the folder with default.xbe), or "" if not set up. */
void settings_game_folder(WCHAR *out, unsigned cap);
void settings_set_game_folder(const WCHAR *folder);
