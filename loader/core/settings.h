/* User settings: rejet.ini next to ReJet.exe. The defaults below are the original behaviour; a
 * first start replaces them with the recommended settings for the machine (settings_recommended); environment variables (REJET_*) used for debugging still
 * override where they exist. The in-game ReJet menu (ui/menu.c) changes them and saves them
 * back, so they are kept between sessions. */
#pragma once
#include "input/bindkit.h"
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
    int hud_style;     /* 0 = Classic (the game's own), 1 = Refined (the game's, redrawn), 2 = ReJet (ours; docs/HUD.md) */
    int title_menu;    /* ReJet's versions of the game's menus: 0 = Classic (the game's own), 1 (default) = ReJet */
    int draw_distance; /* scenery beyond the camera's zone: 0 Original (the zone's own list), 1 Nearby zones, 2 Far (popin.h) */
    int high_frame_rate; /* 1 = a picture between every two of the game's frames (d3d/smooth.h); 0 (default) = its own 60 */
    int ach_sound;     /* [Game] 1 = the DJ's "goal" call (the game's own sound) with an unlock; Use original settings: 0 */
    int ach_popups;    /* [Game] 1 = a banner when an achievement unlocks (achievements.c); Use original settings: 0 */
    int hud_size;      /* [Game] the ReJet HUD's size in percent, 50-150 (default 100); split screen's is 80% of it */
    int rumble;        /* [Game] controller rumble in percent of what the game asks, 0 (off) - 100 (default, the original) */
    int camera;        /* [Game] 1 = the right stick turns the camera while skating (camera.c), 0 (default) = the original */
    int camera_speed;  /* [Game] how fast it turns: 0 slow, 1 normal (default), 2 fast */
    int camera_recentre; /* [Game] 1 = the camera swings behind you after 3 s without the right stick; 0 (default) = never */
    int camera_invert_x, camera_invert_y; /* [Game] 1 = turn the other way across / up and down */
    /* [Input] */
    int other_pads;    /* 1 (default) = controllers that aren't XInput too, through SDL (pads.c); read at start-up */
    int pad_icons;     /* button icons: 0 (default) = the controller's own, else PadKind + 1 (padmap.h) */
    int game_buttons;  /* 1 (default) = the game's own button pictures show the controller's buttons too (ui/btnart.c) */
    BindMap binds;     /* [Buttons] and [Keys]: which button and key does what (Controls > Change buttons and keys) */
    /* [Audio] */
    int volume;             /* master volume in percent (default 100) */
    int music_volume;       /* ... of the songs, the game's or the player's, in percent (default 100) */
    int effects_volume;     /* ... of everything else but the recorded speech, which only the master volume changes */
    int mute_in_background; /* silent while another program has the focus */
    int radio;              /* ReJet Radio: the player's own songs instead of the game's (audio/radio.h) */
    int radio_shuffle;      /* ... in any order (default), or by name */
    int now_playing;        /* say which song starts, the game's or the player's */
    /* [Console] */
    int language;  /* GAME_LANG_* (default English); the console always runs at 60 Hz (PAL60) */
} Settings;

extern Settings g_settings;

/* 1 when rejet.ini had no display settings yet (the first start): loader.c then sets up the
 * recommended settings for the machine. */
extern int g_settings_fresh;

/* The render heights and window heights the menu offers (the width follows the aspect). */
#define SETTINGS_SIZE_COUNT 9
extern const int SETTINGS_RENDER_H[SETTINGS_SIZE_COUNT];
extern const int SETTINGS_WINDOW_H[SETTINGS_SIZE_COUNT];

/* What a first start is set up for (loader.c reads it from the system). */
typedef struct Machine {
    int screen_w, screen_h; /* the primary display's mode, in real pixels */
    int scaled_h;           /* its height in Windows' scaled pixels (what window sizes are in) */
    int steam_deck;         /* platform_get()->steam_deck */
    int ui_lang;            /* Windows' display language, a primary LANG_* id */
} Machine;

/* The recommended settings: ReJet's enhancements on (widescreen, the ReJet HUD, sharp textures),
 * full screen at the display's own resolution and shape, and the game in Windows' language if it
 * has it. A Steam Deck gets its own screen (1280x800) without anti-aliasing and with 2x texture
 * filtering: the frame rate matters most there. The original is always one switch away. Pure,
 * for the tests. */
void settings_recommended(Settings *s, const Machine *m);

/* The Xbox's look: 4:3, the Classic HUD, the Xbox's draw distance, no filtering or anti-aliasing. Keeps
 * the resolution, window and full screen, language and audio. */
void settings_original(Settings *s);

/* Load rejet.ini (missing keys keep their defaults). Called once at startup. */
void settings_load(void);

/* Write the current settings back to rejet.ini. */
void settings_save(void);

/* [Game] Folder: where the game's files are (the folder with default.xbe), or "" if not set up. */
void settings_game_folder(WCHAR *out, unsigned cap);
/* A file beside the settings file (rejet.ini, or REJET_INI's): `out` empty if there's none. */
void settings_file_beside(const WCHAR *name, WCHAR *out, unsigned cap);
void settings_set_game_folder(const WCHAR *folder);

/* [Audio] AudioLock: 0 keeps CRI ADX's original lock, 1 ReJet's (audio/adx_lock.c); -1 if not
 * in rejet.ini. Read only, never written: it's there to turn the 0.6.2 freeze fix off. */
int settings_audio_lock(void);
