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
#define AT(p, off) (*(int *)((unsigned char *)(p) + (off)))
#define FAT(p, off) (*(float *)((unsigned char *)(p) + (off)))

enum { PAGE_SETUP = 1, PAGE_SELECT = 2 };
enum { SETUP_RUNNING = 7, SETUP_NO_PADS = 10, SELECT_CHOOSING = 2, SELECT_ASKING = 3, SELECT_LEAVING = 4, SELECT_NO_PAD = 10 };
enum { PAUSE_CLOSING = 5, PAUSE_NO_PAD = 7 };
enum { CELL = 0x28, CELL_FACE = 0xE8, CELL_OPEN = 0xF0, STATS = 7 };

typedef void(__fastcall *DrawFn)(void *self, void *edx_unused, int pass);
static DrawFn g_setup, g_select, g_panel, g_name, g_part, g_pause, g_count;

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
    if (page_up() == PAGE_SETUP && AT(self, 0x3B4) && AT(self, 0x2B0) != SETUP_NO_PADS && ours()) {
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
        if (menu_versus_setup(&v))
            return;
    }
    g_setup(self, edx, pass);
}

/* Whether ReJet's character select is up, in the place of all the game's parts of it. */
static int selecting(void)
{
    const unsigned char *o = object(OBJ_SELECT);
    const int state = o ? AT(o, 0x98) : 0;
    return o && page_up() == PAGE_SELECT && AT(o, 0x4C8) && (state == SELECT_CHOOSING || state == SELECT_ASKING || state == SELECT_LEAVING) && ours();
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
                    v.player[i].name = NAMES[face];
                    for (int j = 0; j < STATS && stats; j++)
                        v.player[i].stat[j] = stats[face * STATS + j];
                }
            }
        }
        v.asking = AT(self, 0x98) == SELECT_ASKING;
        v.answer = AT(self, 0x4E0);
        if (menu_versus_select(&v))
            return;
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

/* A match's pause menu, and the same after it (0x98: 1). */
static void __fastcall pause_draw(void *self, void *edx, int pass)
{
    const int state = AT(self, 0xF0), moving = state == 4; /* on its way to the next choice, at 0xD8 */
    if (state != PAUSE_NO_PAD && ours() && (state > PAUSE_CLOSING || menu_versus_pause(AT(self, 0x98) == 1, AT(self, moving ? 0xD8 : 0xD4))))
        return;
    g_pause(self, edx, pass);
}

/* 3, 2, 1, GO before a race or a match, on ReJet's HUD; the same object also shows other words (0x58), left to the game. */
static void __fastcall count_draw(void *self, void *edx, int pass)
{
    if (AT(self, 0x58) == 0 && AT(self, 0xB0) != 5 && (pass == 0 || pass == 8) &&
        menu_countdown(AT(self, 0xAC), &FAT(self, 0x8C), &FAT(self, 0x9C), AT(self, 0xB0) == 4))
        return;
    g_count(self, edx, pass);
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
