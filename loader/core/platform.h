/* Where ReJet is running: Windows, or Wine / Proton (on Linux, a Steam Deck or macOS). ReJet is a
 * Windows program and Proton mostly behaves like Windows, but not everywhere (it ignores CPU sets
 * and most thread priorities), so the log names it and a few defaults change on a Steam Deck. */
#pragma once

#include "settings.h"

typedef struct Platform {
    char wine[32];  /* Wine's version ("9.0"), or "" on Windows */
    char host[32];  /* the system under Wine ("Linux"), or "" */
    int steam_deck; /* 1 on a Steam Deck (platform_is_steam_deck) */
} Platform;

/* Detected once, on first use. */
const Platform *platform_get(void);

/* A Steam Deck: Wine, and Steam's SteamDeck=1 in the environment, or the Deck's own 1280x800
 * screen when Steam isn't the launcher. Pure, for the tests. */
int platform_is_steam_deck(int wine, const char *steamdeck_env, int screen_w, int screen_h);

/* The machine for settings_recommended: the primary display's mode and its height in Windows'
 * scaled pixels (right whether or not the process is DPI aware yet), Steam Deck, and Windows'
 * display language. */
void platform_machine(Machine *m);
