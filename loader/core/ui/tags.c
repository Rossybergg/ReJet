/* Based on ReJet (https://github.com/Rossybergg/ReJet). HUD and menu designs by the ReJet project.
 * This code is GPL-3.0 with additional terms (LICENSE-ADDITIONAL-TERMS.md): keep this notice. ReJet's artwork,
 * and its designs recreated other than through this code, are not open source (ASSETS-LICENSE.md). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <stdio.h>
#include <stdlib.h>

#include "d3d/tex.h"
#include "disc.h"
#include "kernel.h"
#include "ui/graffiti.h"
#include "ui/graffkit.h"
#include "ui/menu.h"
#include "ui/tags.h"
#include "xbox/xbox_d3d.h"

#define PROGRESS ((void *)(UINT_PTR)GA(0x1F5C50u))
#define TEXTURES ((void *)(UINT_PTR)GA(0x259038u))
#define TEXTURE_OF ((int(__fastcall *)(void *, void *, unsigned))(UINT_PTR)GA(0x6E980u)) /* its place in the table, or -1 */
#define TEXTURE_TABLE GA(0x26B828u)
#define TEXTURE_COUNT GA(0x26B830u)
/* What each player sprays, by player, size and kind of game (0 the story): the design, and whether it's their own. */
typedef int(__fastcall *GetFn)(void *, void *, int, int, int);
typedef void(__fastcall *SetFn)(void *, void *, int, int, int, int);
#define DESIGN_SET ((SetFn)(UINT_PTR)GA(0x3AF30u))
#define DESIGN_GET ((GetFn)(UINT_PTR)GA(0x3AF60u))
#define OWN_SET ((SetFn)(UINT_PTR)GA(0x3AF80u))
#define OWN_GET ((GetFn)(UINT_PTR)GA(0x3AFB0u))
#define SHEET_SMALL 0x102u /* SS to L */
#define SHEET_XL 0x103u
#define DXT3_1024 0x0AA10E00u /* the sheets' format: DXT3, 1024 x 1024, one level */
#define FORMAT_BITS 0x0FFFFF00u

static const XD3DPixelContainer *sheet_texture(int size)
{
    const int n = TEXTURE_OF(TEXTURES, NULL, size == 4 ? SHEET_XL : SHEET_SMALL);
    const XD3DPixelContainer *const *table = *(const XD3DPixelContainer *const *const *)(UINT_PTR)TEXTURE_TABLE;
    const XD3DPixelContainer *t = n >= 0 && n < *(const int *)(UINT_PTR)TEXTURE_COUNT && table ? table[n] : NULL;
    return t && (t->Format & FORMAT_BITS) == DXT3_1024 && !t->Size && t->Resource.Data ? t : NULL;
}

static unsigned char *sheet(int size)
{
    const XD3DPixelContainer *t = sheet_texture(size);
    return t ? (unsigned char *)(UINT_PTR)t->Resource.Data : NULL;
}

int tags_ready(void)
{
    return sheet(0) != NULL && sheet(4) != NULL;
}

int tags_now(int size, int *own)
{
    const int design = DESIGN_GET(PROGRESS, NULL, 0, size, 0);
    *own = OWN_GET(PROGRESS, NULL, 0, size, 0) != 0;
    return *own ? design + 1 : design - size * TAG_PRESETS;
}

/* The game's design as walls show it, from the player's disc. */
static unsigned char *preset_wall(int size, int design, size_t *len)
{
    WCHAR path[MAX_PATH];
    swprintf(path, MAX_PATH, L"%ls\\Media\\Mark\\TEX\\grf_%d_%02d.prs", io_disc_dir(), size, design + 1);
    return graffiti_read_file(path, len);
}

int tags_use(int size, int design, int own)
{
    unsigned char *to = size >= 0 && size < GRAFF_SIZES && tags_ready() ? sheet(size) : NULL, *wall;
    size_t len = 0;
    int ok;
    if (!to || design < (own ? 1 : 0) || design >= (own ? GRAFF_MAX_SLOTS + 1 : TAG_PRESETS))
        return 0;
    wall = own ? graffiti_wall(design, size, &len) : preset_wall(size, design, &len);
    ok = wall && graffkit_sheet_put(to, size, wall, len);
    free(wall);
    if (!ok)
        return 0;
    tex_forget(sheet_texture(size)); /* drawn from its new contents at once */
    DESIGN_SET(PROGRESS, NULL, 0, size, own ? design - 1 : design + size * TAG_PRESETS, 0);
    OWN_SET(PROGRESS, NULL, 0, size, own != 0, 0);
    log_printf("graffiti: size %d now sprays %s %d\n", size, own ? "the player's design" : "design", own ? design : design + 1);
    return 1;
}

/* ------------------------------------------------------------------ the page */

#define OWNED ((int(__fastcall *)(void *, void *, int, int))(UINT_PTR)GA(0x3A9F0u)) /* a design of the game's: size, number */
#define GRAFFITI_NAMES GA(0x22D9D8u)
#define DXT3_1024X256 0x08A10E29u
enum { ACROSS = 7, DOWN = 4, SHEET = ACROSS * DOWN, SHEETS = GRAFF_MAX_SLOTS / SHEET, REPEAT_AFTER = 15, REPEAT = 6 };
enum { SOUND_CHOOSE = 0, SOUND_BACK = 2, SOUND_MOVE = 3, SOUND_CHANGE = 8 };

static struct {
    int page, choosing, no, x, y, sheet; /* as PickPage */
    int dir, held;
    unsigned char size_of[GRAFF_MAX_SLOTS]; /* the player's own: 1 + the size, or 0 */
} g;

/* The design on show, in a texture of its own: XL's shape, with the others in its corner. */
static __declspec(align(128)) unsigned char g_pixels[1024 * 256];
static XD3DPixelContainer g_picture = {{0x00040001u, 0, 0}, DXT3_1024X256, 0};
static int g_shown = -1, g_shown_ok;

static int show(int size, int design, int own)
{
    const int id = size << 16 | own << 12 | design;
    unsigned w, h;
    unsigned char *wall;
    size_t len = 0;
    if (id == g_shown)
        return g_shown_ok;
    g_shown = id;
    wall = own ? graffiti_wall(design, size, &len) : preset_wall(size, design, &len);
    graffkit_design_size(size, &w, &h);
    g_shown_ok = wall && len == w * h;
    memset(g_pixels, 0, sizeof g_pixels);
    for (unsigned y = 0; g_shown_ok && y < h / 4; y++)
        memcpy(g_pixels + y * 4096, wall + y * w * 4, w * 4);
    free(wall);
    g_picture.Resource.Data = (uint32_t)(UINT_PTR)g_pixels;
    tex_forget(&g_picture);
    return g_shown_ok;
}

void tags_page_open(void)
{
    static GraffDesign own[GRAFF_MAX_DESIGNS];
    const int n = graffiti_designs(own, GRAFF_MAX_DESIGNS);
    memset(&g, 0, sizeof g);
    g.dir = -1; /* whatever opened it is let go first */
    for (int i = 0; i < n; i++)
        if (own[i].number >= 1 && own[i].number <= GRAFF_MAX_SLOTS)
            g.size_of[own[i].number - 1] = (unsigned char)(own[i].size + 1);
    g_shown = -1; /* one may have been redrawn since */
}

/* The size and design under the cursor: 0 if it can't be chosen. */
static int under(int *size, int *design, int *own)
{
    const int at = g.y * ACROSS + g.x;
    *own = g.page == PICK_SIZES;
    if (!g.choosing || g.x < 0 || g.x >= ACROSS)
        return 0;
    if (*own) {
        *size = g.size_of[g.sheet * SHEET + at] - 1;
        *design = g.sheet * SHEET + at + 1;
        return *size >= 0;
    }
    *size = g.page;
    *design = at;
    return OWNED(PROGRESS, NULL, g.page, at);
}

static void move(int dir)
{
    const int own = g.page == PICK_SIZES, left = own && g.sheet > 0 ? -1 : 0, right = own && g.sheet < SHEETS - 1 ? ACROSS : ACROSS - 1;
    if (!g.choosing) {
        if (dir == TAG_LEFT || dir == TAG_RIGHT)
            g.page = (g.page + (dir == TAG_LEFT ? PICK_SIZES : 1)) % (PICK_SIZES + 1);
    }
    else if (g.choosing == 2) {
        if (dir == TAG_LEFT || dir == TAG_RIGHT)
            g.no = !g.no;
    }
    else if (dir == TAG_UP || dir == TAG_DOWN)
        g.y = (g.y + (dir == TAG_UP ? DOWN - 1 : 1)) % DOWN;
    else if (dir == TAG_LEFT)
        g.x = g.x <= left ? right : g.x - 1;
    else
        g.x = g.x >= right ? left : g.x + 1;
}

int tags_page_step(int dir, int choose, int back, int *sound)
{
    int size, design, own = 0;
    if (!tags_ready())
        return 0;
    if (!dir)
        g.dir = 0;
    else if (g.dir >= 0) {
        g.held = dir == g.dir ? g.held + 1 : 0;
        g.dir = dir;
        if (g.held == 0 || (g.held >= REPEAT_AFTER && (g.held - REPEAT_AFTER) % REPEAT == 0)) {
            move(dir);
            *sound = SOUND_MOVE;
        }
    }
    if (back || (choose && g.choosing == 2 && g.no)) {
        *sound = SOUND_BACK;
        if (g.choosing) {
            g.choosing--;
            return 1;
        }
        g.page = 0; /* it's drawn once before tags_page_open when it next opens */
        return 0;
    }
    if (!choose)
        return 1;
    if (!g.choosing) {
        const int now = g.page < PICK_SIZES ? tags_now(g.page, &own) : 0;
        g.choosing = 1;
        g.x = g.y = g.sheet = 0;
        if (g.page < PICK_SIZES && !own && now >= 0 && now < SHEET) /* on the one in use */
            g.x = now % ACROSS, g.y = now / ACROSS;
        *sound = SOUND_CHOOSE;
    }
    else if (g.choosing == 1 && (g.x < 0 || g.x >= ACROSS)) {
        g.sheet += g.x < 0 ? -1 : 1;
        if (g.sheet == 0 || g.sheet == SHEETS - 1)
            g.x = g.x < 0 ? 0 : ACROSS - 1;
        *sound = SOUND_CHANGE;
    }
    else if (under(&size, &design, &own)) {
        *sound = SOUND_CHOOSE;
        if (g.choosing == 1)
            g.choosing = 2, g.no = 0;
        else {
            tags_use(size, design, own);
            g.choosing = 0;
        }
    }
    return 1;
}

int tags_page(PickPage *p)
{
    int size, design, own = 0, can, now;
    const char *const *names = (const char *const *)(UINT_PTR)GRAFFITI_NAMES;
    memset(p, 0, sizeof *p);
    p->page = g.page;
    p->choosing = g.choosing;
    p->no = g.no;
    p->x = g.x;
    p->y = g.y;
    p->sheet = g.sheet;
    p->sheets = SHEETS;
    p->in_use = p->shown = -1;
    for (int i = 0; i < SHEET; i++)
        if (g.page == PICK_SIZES) {
            const int s = g.size_of[g.sheet * SHEET + i];
            p->have[i] = s != 0;
            p->tag[i] = (unsigned char)(s ? s - 1 : 0);
        }
        else
            p->have[i] = OWNED(PROGRESS, NULL, g.page, i) != 0;
    can = under(&size, &design, &own);
    if (g.page < PICK_SIZES) {
        now = tags_now(g.page, &own);
        if (!own)
            p->in_use = now;
        if (!can) /* what's sprayed now */
            size = g.page, design = now, can = 1;
        else
            own = 0;
        if (g.choosing && g.x >= 0 && g.x < ACROSS)
            p->name = names[g.page * SHEET + g.y * ACROSS + g.x];
    }
    p->picture = &g_picture;
    if (can && show(size, design, own)) {
        unsigned w, h;
        graffkit_design_size(size, &w, &h);
        p->shown = size;
        p->drawn = 1;
        p->picture_u = (float)w / 1024;
        p->picture_v = (float)h / 256;
        p->shown_name = own ? "Your own graffiti" : names[size * SHEET + design];
    }
    return 1;
}
