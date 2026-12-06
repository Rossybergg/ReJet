#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>

#include "platform.h"

int platform_is_steam_deck(int wine, const char *steamdeck_env, int screen_w, int screen_h)
{
    if (!wine)
        return 0;
    if (steamdeck_env && strcmp(steamdeck_env, "1") == 0)
        return 1;
    return screen_w == 1280 && screen_h == 800;
}

const Platform *platform_get(void)
{
    static Platform p;
    static int done;
    if (!done) {
        /* Wine's ntdll exports these; Windows' doesn't. */
        typedef const char *(__cdecl * WineVersionFn)(void);
        typedef void(__cdecl * WineHostFn)(const char **sysname, const char **release);
        HMODULE nt = GetModuleHandleW(L"ntdll");
        WineVersionFn ver = (WineVersionFn)(void *)GetProcAddress(nt, "wine_get_version");
        WineHostFn host = (WineHostFn)(void *)GetProcAddress(nt, "wine_get_host_version");
        char env[8] = "";
        done = 1;
        if (ver) {
            const char *v = ver();
            snprintf(p.wine, sizeof p.wine, "%s", v && *v ? v : "?");
        }
        if (host) {
            const char *sys = NULL, *rel = NULL;
            host(&sys, &rel);
            if (sys)
                snprintf(p.host, sizeof p.host, "%s", sys);
        }
        GetEnvironmentVariableA("SteamDeck", env, sizeof env);
        p.steam_deck = platform_is_steam_deck(p.wine[0] != 0, env, GetSystemMetrics(SM_CXSCREEN),
                                              GetSystemMetrics(SM_CYSCREEN));
    }
    return &p;
}

void platform_machine(Machine *m)
{
    DEVMODEW dm;
    memset(&dm, 0, sizeof dm);
    dm.dmSize = sizeof dm;
    memset(m, 0, sizeof *m);
    if (EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &dm)) { /* real pixels, always */
        m->screen_w = (int)dm.dmPelsWidth;
        m->screen_h = (int)dm.dmPelsHeight;
    }
    /* Not DPI aware: scaled pixels and 96 dpi; aware: real pixels and the real dpi. */
    m->scaled_h = MulDiv(GetSystemMetrics(SM_CYSCREEN), 96, (int)GetDpiForSystem());
    m->steam_deck = platform_get()->steam_deck;
    m->ui_lang = PRIMARYLANGID(GetUserDefaultUILanguage());
}
