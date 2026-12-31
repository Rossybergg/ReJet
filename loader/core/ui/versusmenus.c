/* Based on ReJet (https://github.com/Rossybergg/ReJet). HUD and menu designs by the ReJet project.
 * This code is GPL-3.0 with additional terms (LICENSE-ADDITIONAL-TERMS.md): keep this notice. ReJet's artwork,
 * and its designs recreated other than through this code, are not open source (ASSETS-LICENSE.md). */

/* ReJet's VS Mode setup and character select (docs/SUBSYSTEMS.md, "VS Mode's menus"; drawn by ui/menu.c).
 *
 * The game still runs them: ReJet wraps their draw methods (vtable slots), as ui/gamemenus.c does. The setup is one
 * object with one draw method. The character select draws nothing itself but its question: its background, cells,
 * players' panels and names are objects of their own, which draw nothing while ReJet's page is up. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>

#include "d3d/d3d.h"
#include "disc.h"
#include "kernel.h"
#include "settings.h"
#include "ui/menu.h"
#include "ui/versusmenus.h"

#define GAME_OBJECTS GA(0x236580u) /* to the game's objects by number, from +0x98 */
#define LANGUAGE GA(0x258818u)
#define STAGE_NAMES GA(0x234050u) /* 9 for each language */
#define SETUP_REFRESH ((void(__fastcall *)(void *))(UINT_PTR)GA(0x138D30u)) /* works out its open stages and pads */
#define OBJ_VERSUS 0x1DEB         /* which page is up, at +0x44 */
#define OBJ_SELECT 0x128A         /* the character select */
#define TEXTURES GA(0x259038u)    /* the game's textures by handle */
#define TEXTURE_OF ((int(__fastcall *)(void *, void *, unsigned))(UINT_PTR)GA(0x6E980u)) /* its place in this table, or -1 */
#define FIVE_SIZES ((int(*)(void))(UINT_PTR)GA(0x135F40u)) /* -1 in Graffiti Wars, which uses every size of graffiti; else 0 */
#define TEXTURE_TABLE GA(0x26B828u)
#define TEXTURE_COUNT GA(0x26B830u)
#define SHEET_OF ((unsigned(__cdecl *)(unsigned, unsigned, unsigned, unsigned))(UINT_PTR)GA(0x25C10u))
#define OWN_DESIGNS GA(0x265458u) /* the handles of the players' own designs: 5 for each of the 4 */
#define PRESET_AT GA(0x233310u)   /* on the sheet of the game's designs: where each size's first is, */
#define PRESET_STEP GA(0x233338u) /* how far to the next */
#define PRESET_SIZE GA(0x2332C0u) /* and, for each size, its pixels and its part of the sheet */
#define AT(p, off) (*(int *)((unsigned char *)(p) + (off)))
#define FAT(p, off) (*(float *)((unsigned char *)(p) + (off)))

enum { PAGE_SETUP = 1, PAGE_SELECT = 2, PAGE_GRAFFITI = 3 };
enum { GRAFFITI_CHOOSING = 5, GRAFFITI_DONE = 7, GRAFFITI_LAST = 8, GRAFFITI_NO_PAD = 9, GRAFFITI_PLAYER = 0x38, GRAFFITI_PICKED = 0x30 };
enum { SETUP_RUNNING = 7, SETUP_NO_PADS = 10, SELECT_CHOOSING = 2, SELECT_ASKING = 3, SELECT_LEAVING = 4, SELECT_NO_PAD = 10 };
enum { PAUSE_CLOSING = 5, PAUSE_NO_PAD = 7 };
enum { CELL = 0x28, CELL_FACE = 0xE8, CELL_OPEN = 0xF0, STATS = 7 };

typedef void(__fastcall *DrawFn)(void *self, void *edx_unused, int pass);
static DrawFn g_setup, g_select, g_panel, g_name, g_part, g_pause, g_count, g_graffiti, g_retry;
static void(__fastcall *g_result)(void *self, void *edx_unused);
static const char *g_skater[4]; /* who each player last picked */

static unsigned char *object(int number)
{
    const unsigned char *objects = *(unsigned char *const *)(UINT_PTR)GAME_OBJECTS;
    return objects ? *(unsigned char *const *)(objects + 0x98 + number * 4) : NULL;
}

static int page_up(void)
{
    const unsigned char *o = object(OBJ_VERSUS);
    return o ? AT(o, 0x44) : 0;
}

static int ours(void) /* our lettering is English */
{
    return AT(LANGUAGE, 0) == 1 && menu_versus_ready();
}

static void __fastcall setup_draw(void *self, void *edx, int pass)
{
    if (page_up() == PAGE_SETUP && AT(self, 0x3B4) && ours()) {
        VersusSetup v = {0};
        SETUP_REFRESH(self); /* the game does this as it draws: without the open stages its search for one never ends */
        v.step = AT(self, 0x44);
        v.mode = AT(self, 0x4C);
        v.mission = AT(self, 0x50);
        v.stage = AT(self, 0x54);
        v.open = (unsigned)AT(self, 0x60);
        v.team = AT(self, 0x5C);
        v.teams = AT(self, 0x58) > 2 && v.mode == 0 && v.mission != 0;
        for (int i = 0; i < 4; i++) {
            v.pad[i] = AT(self, 0x298 + 4 * i) != 0;
            v.joined[i] = AT(self, 0x3B8 + 4 * i) != 0;
        }
        if (v.stage >= 0 && v.stage < 9)
            v.place = ((const char *const *)(UINT_PTR)STAGE_NAMES)[9 + v.stage];
        if (menu_versus_setup(&v)) {
            if (AT(self, 0x2B0) == SETUP_NO_PADS)
                menu_message(MESSAGE_LOST, -1);
            return;
        }
    }
    g_setup(self, edx, pass);
}

/* Whether ReJet's character select is up, in the place of all the game's parts of it. */
static int selecting(void)
{
    const unsigned char *o = object(OBJ_SELECT);
    const int state = o ? AT(o, 0x98) : 0;
    return o && page_up() == PAGE_SELECT && AT(o, 0x4C8) && (state == SELECT_CHOOSING || state == SELECT_ASKING || state == SELECT_LEAVING || state == SELECT_NO_PAD) && ours();
}

/* The cells' places, in cells from the middle: the game's are points on its screen. */
static void cell_places(const unsigned char *o, VersusSelect *v)
{
    const float *at = *(const float *const *)(o + 0x4A8);
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    if (!at)
        return;
    for (int i = 0; i < VERSUS_CELLS; i++) {
        x0 = fminf(x0, at[3 * i]), x1 = fmaxf(x1, at[3 * i]);
        y0 = fminf(y0, at[3 * i + 1]), y1 = fmaxf(y1, at[3 * i + 1]);
    }
    for (int i = 0; i < VERSUS_CELLS && x1 > x0 && y1 > y0; i++) { /* it's seven each way; the game's heights go up */
        v->cell[i].x = roundf(6 * (at[3 * i] - x0) / (x1 - x0)) - 3;
        v->cell[i].y = 3 - roundf(6 * (at[3 * i + 1] - y0) / (y1 - y0));
    }
}

static void __fastcall select_draw(void *self, void *edx, int pass)
{
    static const char *const NAMES[VERSUS_CELLS] = {"Beat", "Gum", "Corn", "Combo", "Boogie", "Garam", "Rhyth", "Cube", "Yoyo", "Soda", "Clutch", "Jazz",
        "Poison Jam", "Rapid 99", "Immortals", "Noise Tank", "Doom Riders", "Love Shockers", "Pots", "Zero Beat", "Roboy", "NT-3000", "Gouji", "A.KU.MU"};
    if (selecting()) {
        VersusSelect v = {0};
        cell_places(self, &v);
        for (int i = 0; i < VERSUS_CELLS; i++) {
            v.cell[i].face = AT(self, CELL_FACE + CELL * i);
            v.cell[i].open = AT(self, CELL_OPEN + CELL * i) != 0;
        }
        for (int i = 0; i < 4; i++) {
            const unsigned char *panel = object(AT(self, 0x4E4 + 4 * i));
            v.player[i].cell = -1;
            if (!AT(self, 0x4E4 + 4 * i) || !panel || !AT(panel, 0x54))
                continue;
            v.player[i].on = 1;
            v.player[i].cell = AT(panel, 0x4C);
            v.player[i].done = AT(panel, 0x50) != 0;
            v.player[i].com = AT(self, 0x510 + 4 * i) != 0;
            if (v.player[i].cell >= 0 && v.player[i].cell < VERSUS_CELLS) {
                const int face = v.cell[v.player[i].cell].face;
                const float *stats = *(const float *const *)(panel + 0x88);
                if (face >= 0 && face < VERSUS_CELLS) {
                    v.player[i].name = g_skater[i] = NAMES[face];
                    for (int j = 0; j < STATS && stats; j++)
                        v.player[i].stat[j] = stats[face * STATS + j];
                }
            }
        }
        v.asking = AT(self, 0x98) == SELECT_ASKING;
        v.answer = AT(self, 0x4E0);
        if (menu_versus_select(&v)) {
            if (AT(self, 0x98) == SELECT_NO_PAD)
                menu_message(MESSAGE_LOST, AT(self, 0x4CC));
            return;
        }
    }
    g_select(self, edx, pass);
}

static void __fastcall panel_draw(void *self, void *edx, int pass)
{
    if (pass == 7 || !selecting()) /* 7 only sets how near it is */
        g_panel(self, edx, pass);
}

static void __fastcall name_draw(void *self, void *edx, int pass)
{
    if (pass == 7 || !selecting())
        g_name(self, edx, pass);
}

static void __fastcall part_draw(void *self, void *edx, int pass)
{
    if (pass == 7 || !selecting())
        g_part(self, edx, pass);
}

/* What a player would spray in size s: one they made, or one of the game's, small on a sheet of them all. */
static VersusPicture graffiti_picture(const unsigned char *o, int i, int s)
{
    const int own = AT(o, 0x62C + GRAFFITI_PICKED * i + 4 * s), preset = AT(o, 0x644 + GRAFFITI_PICKED * i + 4 * s);
    const float *size = (const float *)(UINT_PTR)PRESET_SIZE + 4 * s, *at = (const float *)(UINT_PTR)PRESET_AT + 2 * s,
                *by = (const float *)(UINT_PTR)PRESET_STEP + 2 * s;
    VersusPicture p = {0};
    int n;
    if (own < 0 && preset < 0)
        return p;
    n = TEXTURE_OF((void *)(UINT_PTR)TEXTURES, NULL, own >= 0 ? ((const unsigned *)(UINT_PTR)OWN_DESIGNS)[5 * i + s] : SHEET_OF(0x12, 1, 1, 4));
    if (n >= 0 && n < AT(TEXTURE_COUNT, 0) && AT(TEXTURE_TABLE, 0))
        p.texture = (*(const void *const *const *)(UINT_PTR)TEXTURE_TABLE)[n];
    p.pixels = own >= 0;
    if (p.pixels)
        p.u1 = size[0], p.v1 = size[1];
    else {
        p.u0 = at[0] + by[0] * (float)preset, p.v0 = at[1] + by[1] * (float)preset;
        p.u1 = p.u0 + size[2], p.v1 = p.v0 + size[3];
    }
    return p;
}

static void __fastcall graffiti_draw(void *self, void *edx, int pass)
{
    const int state = AT(self, 0x64);
    if (pass == 9 && page_up() == PAGE_GRAFFITI && (state == GRAFFITI_CHOOSING || (state >= GRAFFITI_DONE && state <= GRAFFITI_NO_PAD)) && ours()) {
        VersusGraffiti v = {0};
        v.sizes = FIVE_SIZES() == -1 ? 5 : 1;
        for (int i = 0; i < 4; i++) {
            const unsigned char *p = (const unsigned char *)self + GRAFFITI_PLAYER * i;
            const int at = AT(p, 0x54C), label = AT(p, 0x560), number = AT(p, 0x558);
            if (AT(p, 0x55C) < 0 || label < 0 || label > 9)
                continue;
            v.player[i].on = 1;
            v.player[i].at = at == 6 ? WALL_READY : at == 4 ? WALL_DESIGN : at == 2 ? WALL_SIZE : WALL_OK;
            v.player[i].own = label > 4;
            v.player[i].size = label % 5;
            v.player[i].number = label > 4 ? number : AT(self, 0x644 + GRAFFITI_PICKED * i + 4 * label);
            v.player[i].none = label > 4 && !AT(self, 0x8C);
            v.player[i].name = g_skater[i];
            for (int s = 0; s < v.sizes; s++)
                v.player[i].picture[s] = graffiti_picture(self, i, s);
        }
        if (menu_versus_graffiti(&v)) {
            if (state == GRAFFITI_NO_PAD)
                menu_message(MESSAGE_LOST, AT(self, 0x5C));
            return;
        }
    }
    g_flat_page = 1;
    g_graffiti(self, edx, pass);
    g_flat_page = 0;
}

/* A match's pause menu, and the same after it (0x98: 1). */
static void __fastcall pause_draw(void *self, void *edx, int pass)
{
    const int state = AT(self, 0xF0), moving = state == 4; /* on its way to the next choice, at 0xD8 */
    if (ours() && (state > PAUSE_CLOSING /* without a controller: the message is up instead */ || menu_versus_pause(AT(self, 0x98) == 1, AT(self, moving ? 0xD8 : 0xD4))))
        return;
    g_pause(self, edx, pass);
}

/* 3, 2, 1, GO before a race or a match, on ReJet's HUD; the same object also says GO! and OK! in the lessons (0x58: 1, 2),
 * which come up where the words at the end of a match do. */
static void __fastcall count_draw(void *self, void *edx, int pass)
{
    if (AT(self, 0x58) == 0 && AT(self, 0xB0) != 5 && (pass == 0 || pass == 8) &&
        menu_countdown(AT(self, 0xAC), &FAT(self, 0x8C), &FAT(self, 0x9C), AT(self, 0xB0) == 4))
        return;
    if (AT(self, 0x58) >= 1 && AT(self, 0x58) <= 2 && AT(self, 0xB0) != 5 && (pass == 0 || pass == 8) &&
        menu_result(MENU_RESULT_LESSON + AT(self, 0x58) - 1, FAT(self, 0x8C), FAT(self, 0x8C), self))
        return;
    g_count(self, edx, pass);
}

/* FINISH, YOU WIN, YOU LOSE, FINAL LAP...: the words at 0x54, the bar behind them at 0x90, how far they're in at 0x74. */
static void __fastcall result_draw(void *self, void *edx)
{
    if (AT(LANGUAGE, 0) != 1 || !menu_result(AT(self, 0x54), FAT(self, 0x90), FAT(self, 0x74), self))
        g_result(self, edx);
}

/* After a lost mission: try again (1) or leave (0), kept by the object that asks (at 0x24). The tutorials, missions 9
 * to 12, leave for the Garage. */
static void __fastcall retry_draw(void *self, void *edx, int pass)
{
    const void *asks = *(void *const *)((const unsigned char *)self + 0x24);
    const int mission = AT(self, 0x5C);
    if (asks && (pass == 0 || pass == 8) && ours() && menu_retry(AT(asks, 0xE0) == 1, mission >= 9 && mission <= 12))
        return;
    g_retry(self, edx, pass);
}

void versusmenus_install(void)
{
    const struct { DWORD slot, method; void *ours, **game; } w[] = {
        {GA(0x1E440Cu), GA(0x13ACE0u), (void *)setup_draw, (void **)&g_setup},
        {GA(0x1CE12Cu), GA(0x718E0u), (void *)select_draw, (void **)&g_select},
        {GA(0x1DC77Cu), GA(0x11A390u), (void *)panel_draw, (void **)&g_panel},
        {GA(0x1DC7BCu), GA(0x11AA40u), (void *)name_draw, (void **)&g_name},
        {GA(0x1CE0E4u), GA(0x71470u), (void *)part_draw, (void **)&g_part},
        {GA(0x1CE614u), GA(0x7A450u), (void *)pause_draw, (void **)&g_pause},
        {GA(0x1D6184u), GA(0x10F180u), (void *)count_draw, (void **)&g_count},
        {GA(0x1E411Cu), GA(0x135580u), (void *)graffiti_draw, (void **)&g_graffiti},
        {GA(0x1D62ACu), GA(0x1100A0u), (void *)retry_draw, (void **)&g_retry},
        {GA(0x226390u), GA(0xFDDB0u), (void *)result_draw, (void **)&g_result},
    };
    DWORD old;
    if (g_setup)
        return;
    for (int i = 0; i < (int)(sizeof w / sizeof w[0]); i++)
        if (*(DWORD *)(UINT_PTR)w[i].slot != w[i].method) {
            log_printf("versusmenus: VS Mode's menus aren't where expected; they stay as they are\n");
            return;
        }
    for (int i = 0; i < (int)(sizeof w / sizeof w[0]); i++) {
        void **slot = (void **)(UINT_PTR)w[i].slot;
        *w[i].game = *slot;
        VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &old);
        *slot = w[i].ours;
        VirtualProtect(slot, sizeof *slot, old, &old);
    }
}
