/* The ReJet menu: an in-game pause menu drawn over the game (settings, bug reports), plus
 * on-screen messages and the frame-rate counter. Opened with F1, or Back on any
 * controller. Settings it changes are saved to rejet.ini at once. */
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

struct IDirect3DDevice9Ex;

/* What the menu needs from the renderer (d3d.c). */
typedef struct MenuHost {
    struct IDirect3DDevice9Ex *dev;
    HWND wnd;
    void (*present)(void);                     /* show the back buffer */
    void (*request_capture)(const char *note); /* bug capture of the next frame, with a note */
    void (*apply_window)(void);                /* window size or full screen changed */
    void (*change_display)(void);              /* resolution or VSync changed (device reset) */
} MenuHost;

/* d3d.c: once the device exists. */
void menu_init(const MenuHost *host);

/* d3d.c, in Swap after screenshots and captures, before Present: opens the menu when asked
 * (then runs it here, the game paused, until it closes), and draws messages and the counter.
 * `frame_draws` (the game's draws this frame) ends the start-up splash once the game shows
 * something. */
void menu_frame(unsigned long frame_draws);

/* Window thread: key and character messages. Returns 1 if the menu used the message. */
int menu_window_message(UINT msg, WPARAM wp);

/* A short on-screen message (printf format), e.g. "Screenshot saved". Any thread. */
void menu_toast(const char *fmt, ...);
void menu_toast_for(unsigned long long ms, const char *fmt, ...); /* shown for `ms` milliseconds */
/* The in-game achievement banner (right side, in the HUD's objective style) with `name` and achievement `icon`'s icon
 * (its place in achkit's list; -1 for the trophy, e.g. several at once); a new one replaces it. */
void menu_ach_banner(const char *name, int icon);

/* The game is about to draw its title (hud.c): has the ReJet title menu drawn under its logo, for its `state`, chosen
 * row and whether there are saves (ui/titlekit.h). Returns 1 if the game's own menu isn't needed. */
int menu_title_draw(int state, int sel, int saves);

enum { FILES_QUIET, FILES_LOADING, FILES_LOADED, FILES_SAVING, FILES_SAVED };
/* What the game's file screen is showing (ui/loadscreens.c reads it, menu.c draws it). */
typedef struct FileScreen {
    int saving;    /* saving, rather than loading */
    int asking;    /* the yes / no question is up */
    int yes;       /* its answer so far */
    int busy;      /* loading, saving, or one of the game's messages is up: no buttons */
    int message;   /* FILES_*: what the game says it is doing */
    int sel;       /* the chosen file, 0 to 2 */
    struct { int used, can_pick, chapter; unsigned seconds; } file[3];
} FileScreen;
/* ReJet's file screen and Now Loading, into the game's frame. Return 0 if the game's own should be drawn. */
int menu_files_draw(const FileScreen *f);
int menu_loading_draw(void);

/* A message shown once the start-up splash ends, under the welcome one ("Steam Deck detected"). */
void menu_start_notice(const char *text);

/* The menu is open (the game is paused). */
int menu_is_open(void);

/* xpp.c: filter the game's view of a controller (Xbox button bits). Returns 1 when the game
 * should see nothing (menu open, or buttons still held after closing it). While Back is held,
 * Start is kept for the menu. */
int menu_filter_pad(unsigned port, unsigned short *buttons);

/* The ReJet logo (premultiplied BGRA), for the setup screen. Returns 0 if there is none. */
int menu_logo(const DWORD **px, UINT *w, UINT *h);
