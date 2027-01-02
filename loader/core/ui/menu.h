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
/* "Press Start" over the title's views of the city, in place of the game's words. 0: draw the game's. */
int menu_demo_draw(void);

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

/* The player select (ui/gamemenus.c reads it and draws the emblems, menu.c the rest). Places on the screen are in the
 * game's 640x480 pixels, which a wide screen stretches sideways. */
#define SKATER_STATS 7
typedef struct SkaterViews {
    float big[4], side[4]; /* where the game's two 3D views go: left, top, right, bottom */
    float shape[2];        /* their widths over their heights, as seen */
    float stretch;         /* how much wider than 4:3 the screen is */
} SkaterViews;
typedef struct SkaterScreen {
    int sel;                   /* the chosen one's place in the list */
    int next;                  /* the next there is to pick: the game steps over the ones still locked */
    const char *name[3];       /* the one before, the chosen one, the next, in capitals */
    float stat[SKATER_STATS];  /* 0 to 1 */
    int chosen, busy, can_go_back;
} SkaterScreen;
typedef struct SkaterEmblem {
    float x, y;  /* its middle */
    float w, h;  /* the room it has: it's drawn as large as fits, in 480ths of the screen's height */
    float turn;  /* anticlockwise, in radians */
    DWORD colour;
} SkaterEmblem;
int menu_skater_views(SkaterViews *v); /* 0 if the game's own should be drawn */
int menu_skater_draw(const SkaterScreen *k, SkaterEmblem out[3]);

/* The map (ui/gamemenus.c). Areas are numbered as the game's map does: 0 to 13, and the Garage. */
#define MAP_GARAGE 22
#define MAP_LABELS 24
#define MAP_MARKS 32
typedef struct MapPlace {
    float scale, dx, dy; /* how the game's 3D map goes on ReJet's page (d3d_own_paint) */
    float list_x; /* the left of the list beside it, from the middle, in heights of the screen */
    float line_x, line_y; /* its outline's thickness, of half the screen */
} MapPlace;
typedef struct MapScreen {
    int here, city;             /* the area; the whole city is showing */
    int counts, souls_all, souls, tags, percent;
    int souls_total, souls_here, tags_here; /* how many there are; 0 if not known */
    int can_change;             /* L R shows the other map */
    int n, list[5], enabled[5]; /* what there is to do: 0 skater, 1 save, 2 notebook, 3 back to the game, 4 restart, 5 start (a briefing), 6 graffiti */
    int choice;
    int kind; /* what kind of mission it is: 1 + VS Mode's (City Rush, Ball Hog, Flag, Graffiti Wars, Tagger's Tag), 0 if unknown */
    const char *news; /* what there is to do now, or NULL: it scrolls under the area's name */
    int labels;
    struct { int area; float x, y; } label[MAP_LABELS]; /* pixels */
    int marks; /* souls, people, targets and the player: labels keep off them */
    struct { float x, y; } mark[MAP_MARKS];
} MapScreen;
int menu_map_back(MapPlace *p, int page); /* where the map goes, and `page` draws the page under it; 0 if the game's own should be drawn */
int menu_map_front(const MapScreen *m);

#define NOTEBOOK_LINES 6
typedef struct NotebookScreen {
    int area, arrows;
    char text[NOTEBOOK_LINES][80]; /* the graffiti, then the street challenges */
    int done[NOTEBOOK_LINES];
} NotebookScreen;
int menu_notebook_draw(const NotebookScreen *b);

#define GRID_SLOTS 24 /* four across */
typedef struct GridScreen {
    int sel;
    const char *name[GRID_SLOTS]; /* NULL: not met yet */
    int open[GRID_SLOTS];         /* can be picked */
} GridScreen;
int menu_grid_draw(const GridScreen *k, SkaterEmblem out[GRID_SLOTS + 1]); /* the last is the chosen one's, large */

/* The Garage's menus (ui/garagemenus.c). Each returns 0 if the game's own page should be drawn. */
enum { GARAGE_HOME, GARAGE_SYSTEM, GARAGE_GRAFFITI, GARAGE_RUN, GARAGE_RAILS };
int menu_garage_rail(int page, int sel, unsigned open); /* a row of tiles; bit i of `open`: tile i can be chosen */
int menu_garage_options(int row, int vibration, float music, float effects); /* the volumes 0 to 1 */
#define PRACTICE_LESSONS 13
int menu_garage_practice(int sel, const int state[PRACTICE_LESSONS]); /* 0 new, 1 done, else locked */
#define PICK_SIZES 5 /* SS, S, M, L and XL */
typedef struct PickPage {
    int page;                 /* the size being changed; PICK_SIZES: the player's own graffiti */
    int choosing;             /* 0 the size, 1 a design, 2 asked if it's the one */
    int no;                   /* the answer under the cursor */
    int x, y, sheet, sheets;  /* the design under the cursor; x -1 and 7 turn an own sheet */
    unsigned char have[28];   /* the designs on the sheet that can be chosen */
    unsigned char tag[28];    /* own ones: the size they're for */
    int in_use;               /* the one being sprayed, or -1 */
    int saving;               /* the editor's: choosing where to save; SAVE_... while there's a message */
    int editing;              /* choosing the one to edit */
    int shown, drawn;         /* the size of the design on show, or -1; the game has drawn it where menu_garage_pick_place says */
    const char *name, *shown_name; /* the game's names for the one under the cursor and the one on show */
    const void *picture;      /* away from the Garage there's no wall behind: the page has its own, with this texture's */
    float picture_u, picture_v; /* top left corner as the design */
} PickPage;
enum { SAVE_NO, SAVE_CHOOSING, SAVE_BUSY, SAVE_CANT_LOAD, SAVE_FULL };
int menu_garage_pick(const PickPage *p);
int menu_pick_ready(void); /* it can be drawn now: ask before hiding the game's own */

/* The graffiti editor's own pages, over the game's canvas and scenery. */
#define EDIT_TOOLS 7 /* on the dock; then the lettering's */
#define EDIT_LETTER_TOOLS 8
#define EDIT_SLOTS 15
enum { EDIT_SPRAY, EDIT_ERASER, EDIT_ZOOM, EDIT_STAMP, EDIT_LETTERING, EDIT_ERASE_ALL, EDIT_SAVE,
       EDIT_WRITE, EDIT_FONTS, EDIT_MOVE, EDIT_SIZE, EDIT_TURN, EDIT_VIEW, EDIT_DESIGN, EDIT_DELETE };
typedef struct {
    int sizes;                /* choosing the size of a new one; its tiles are this far in: */
    float in;
    int size, old;            /* 0 to 4; it was saved before */
    int tool, in_use;         /* the tool under the cursor, and whether it's being used */
    int asked, no;            /* a question (1 leave, 2 erase all, 3 save) and the answer under the cursor */
    int written;              /* letters on the canvas: with none, only EDIT_WRITE can be used */
    const unsigned char *palette; /* 16 x 8 colours, 3 bytes each */
    int colour_x, colour_y, nib, stamp, zoom, view; /* nib 0 to 4, zoom 0 to 2, view 1 to 7 */
    DWORD colour;
    float keyboard;           /* how far up it is */
    int page, row, col;       /* the key under the cursor */
    int key[4][18];           /* the game's codes for the keys */
    int slot, letter[EDIT_SLOTS]; /* the slot written to, and the letters as places in the game's sheet, or -1 */
    int chosen;               /* the letter being changed; below 0 all of them (-2 the English, -1 the Japanese ones for EDIT_FONTS) */
    int font, design;         /* the chosen letter's */
} EditorPage;
int menu_versus_ready(void); /* the disc's pictures for VS Mode's pages could be read */
/* VS Mode's setup page: step 0 the mode, 1 the mission, 2 the stage, 3 who plays (4: enough have joined). */
typedef struct {
    int step, mode, mission, stage;
    unsigned open;       /* bit i: the mission can be played on stage i */
    int joined[4], pad[4]; /* each player's; a controller is connected */
    int team, teams;     /* the teams, and whether there's a choice of them */
    const char *place;   /* the stage's name, as the game writes it ("$n" for a new line) */
} VersusSetup;
int menu_versus_setup(const VersusSetup *v);
#define VERSUS_CELLS 24
typedef struct {
    struct { float x, y; int face, open; } cell[VERSUS_CELLS]; /* its place in the diamond, in tiles from the middle; its skater */
    struct { int on, com, cell, done; float stat[7]; const char *name; } player[4];
    int asking, answer; /* the question before the match: 0 OK, 1 NO, 2 GRAFFITI */
} VersusSelect;
int menu_versus_select(const VersusSelect *v);
typedef struct {
    const void *texture;   /* the game's, or NULL */
    float u0, v0, u1, v1;  /* the part of it to show; `pixels`: from its corner, u1 x v1 of them */
    int pixels;
} VersusPicture;
enum { WALL_OK, WALL_SIZE, WALL_DESIGN, WALL_READY };
typedef struct {
    struct {
        int on, at, size, own;  /* playing; which box they're on; the size they're changing, SS to XL; to one they made */
        int number, none;       /* the design, or -1; they have made none */
        const char *name;       /* their skater's */
        VersusPicture picture[5];
    } player[4];
    int sizes;                  /* only Graffiti Wars uses all five: 5, or 1 (SS) */
} VersusGraffiti;
int menu_versus_graffiti(const VersusGraffiti *v);
/* A match's pause, or what to do after it: choice 0 again, 1 back (to the game, or to the title after it), 2 the setup. */
int menu_versus_pause(int over, int choice);
/* The countdown to a race or match: `at` 0..3 is 3, 2, 1 or GO; its brightness and how much bigger it is, 0 to 1. */
/* What the game says at the end of a race, match or mission (and FINAL LAP), on ReJet's HUD: its own number for the words, how far
 * the bar and the words are in (0..1), and the object it's drawn for. 0 if ReJet's HUD is off or it has no such words. */
int menu_result(int kind, float bar, float words, const void *whose);
#define MENU_RESULT_LESSON 0x100 /* menu_result's kind for a lesson's GO, and OK after it */
/* The arrow and sign that show the way to another area, on ReJet's HUD: how far the arrow is turned (65536 all the way
 * round, 0 straight ahead), how far it's in (0..1), the area in the map's order, and the object it's drawn for. 0 if
 * ReJet's HUD is off or the area has no name here. */
int menu_travel(int turn, float in, int area, const void *whose);
/* A speech bubble in ReJet's look, into the game's frame; 0 if it can't be drawn now. */
struct HudTalk;
int menu_talk_box(const struct HudTalk *talk);
/* The icon over someone you can talk to, where d3d_dropped_place says. NULL only asks whether it can be drawn now. */
int menu_talk_icon(const float *place);
/* The same by a graffiti spot, with the design's size in it: 0 to 4, SS to XL. */
int menu_size_icon(const float *place, int size);
/* The same on a save point, asking for Start. */
int menu_start_icon(const float *place);
/* One of the game's yes / no questions (its words, in English), and whether NO is under the cursor. One it asks in a
 * speech bubble goes under the bubble. */
int menu_question(const char *asks, int no);
/* One of the game's messages, on a band over everything; port 0 to 3 is the controller that's lost, -1 any. */
enum { MESSAGE_LOST, MESSAGE_LOST_START, MESSAGE_CANT_LOAD, MESSAGE_SAVING, MESSAGE_CANT_SAVE, MESSAGE_LOADED, MESSAGE_SAVED,
       MESSAGE_NO_GRAFFITI, MESSAGE_FULL, MESSAGE_KINDS };
int menu_message(int kind, int port);
int menu_scores_ready(void); /* the match's score boxes can be ReJet's */
/* The choice after a lost mission: have another go, or leave. */
int menu_retry(int again, int to_garage);
int menu_countdown(int at, const float bright[4], const float grow[4], int leaving);
int menu_editor_ready(void); /* the disc's pictures could be read */
void menu_editor(const EditorPage *p);
/* Where a design of a size goes on the game's 640 x 480 screen; returns how much wider than square its pixels are shown. */
float menu_garage_pick_place(int size, float *x, float *y, float *height);
int menu_garage_sound(int track, int number, int tracks, int playing, const char *title, const char *artist); /* the game's words, "$n" between lines */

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
/* A picture built into rejet.dll, premultiplied BGRA (malloc'd), or NULL. */
DWORD *menu_picture(const WCHAR *name, UINT *w, UINT *h);
