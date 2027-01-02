/* Based on ReJet (https://github.com/Rossybergg/ReJet). HUD and menu designs by the ReJet project.
 * This code is GPL-3.0 with additional terms (LICENSE-ADDITIONAL-TERMS.md): keep this notice. ReJet's artwork,
 * and its designs recreated other than through this code, are not open source (ASSETS-LICENSE.md). */

/* ReJet's player select and map (docs/SUBSYSTEMS.md, "The player select and the map"; drawn by ui/menu.c).
 *
 * The game still runs it: ReJet wraps its draw methods (vtable slots), as ui/loadscreens.c does. Two objects draw the
 * skaters: 0x12AD (vtable 0x1CB800) from the side into a texture, and 0x12AE (vtable 0x1CB840) the main view straight
 * onto the screen, then that texture as a leaning picture (its corners at 0x1FFD60). ReJet gives both its own places
 * and shapes while they draw. The third (vtable 0x1DC970) draws the page round them with the names, emblems and stats:
 * ReJet's page goes there instead, and then the game's own emblem models, placed on it. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <string.h>

#include "d3d/d3d.h"
#include "disc.h"
#include "kernel.h"
#include "settings.h"
#include "ui/achievements.h"
#include "ui/gamemenus.h"
#include "ui/hud.h"
#include "ui/menu.h"
#include "ui/tags.h"

#define GAME_OBJECTS GA(0x236580u) /* the game's objects by number, from +0x98; its flags from +0x7868 */
#define FLAG_FROM_MAP 0x1B0        /* the select was opened from the map: B goes back */
#define LANGUAGE GA(0x258818u)
#define RENDERER GA(0x25860Cu)
#define CAMERAS GA(0x1FF090u)
#define DEFAULT_CAMERA GA(0x1FF304u)
#define MATRICES GA(0x26B4C4u) /* the matrix stack: its top */
#define NAME_OF GA(0x221FE8u)  /* for each skater, their name's place in the list */
#define NAMES GA(0x2217F8u)    /* the lists, by language */
#define SIDE_CORNERS GA(0x1FFD60u)
#define AT(p, off) (*(int *)((unsigned char *)(p) + (off)))
#define FAT(p, off) (*(float *)((unsigned char *)(p) + (off)))

enum { SKATERS = 24, STATE_CHOOSING = 3, STATE_MESSAGE = 5, STATE_CHOSEN = 6, PASS_SCENE = 0x13, PASS_PICTURE = 0x14 };

typedef void(__fastcall *DrawFn)(void *self, void *edx_unused, int pass);
typedef void(__fastcall *Fn)(void *self, void *edx_unused);
typedef void(__fastcall *Fn1)(void *self, void *edx_unused, int a);
typedef void(__fastcall *Fn2)(void *self, void *edx_unused, int a, int b);
static DrawFn g_side, g_main, g_select;

static int ours(void) /* our lettering is English */
{
    return g_settings.title_menu && AT(LANGUAGE, 0) == 1;
}

/* The angle (0x10000 a turn) whose half has this tangent. */
static int angle_of(float tangent)
{
    return (int)(atanf(tangent) * 2 * 65536 / 6.2831853f + 0.5f);
}

static float tangent_of(int angle)
{
    return tanf((float)angle * 6.2831853f / 65536 / 2);
}

static void __fastcall side_draw(void *self, void *edx, int pass)
{
    SkaterViews v;
    if (pass == PASS_SCENE && AT(self, 0x98) && ours() && menu_skater_views(&v)) {
        const int angle = AT(self, 0x74);
        AT(self, 0x74) = angle_of(tangent_of(angle) * 0.6f);
        d3d_own_view(v.shape[1]); /* its square texture is shown this much wider */
        g_side(self, edx, pass);
        d3d_own_view(0);
        AT(self, 0x74) = angle;
        return;
    }
    g_side(self, edx, pass);
}

static void __fastcall main_draw(void *self, void *edx, int pass)
{
    SkaterViews v;
    if (!AT(self, 0x98) || !ours() || !menu_skater_views(&v)) {
        g_main(self, edx, pass);
        return;
    }
    if (pass == PASS_SCENE) {
        int kept[4], *at = &AT(self, 0x84);
        const int angle = AT(self, 0x74);
        memcpy(kept, at, sizeof kept);
        at[0] = (int)v.big[0];
        at[1] = (int)v.big[1];
        at[2] = (int)v.big[2] + 1;
        at[3] = (int)v.big[3] + 1;
        /* the angle is across the view, whose height the game works out from its shape */
        AT(self, 0x74) = angle_of(tangent_of(angle) * 0.85f * (float)(at[2] - at[0]) / (float)(at[3] - at[1]));
        d3d_own_view(v.stretch);
        g_main(self, edx, pass);
        d3d_own_view(0);
        memcpy(at, kept, sizeof kept);
        AT(self, 0x74) = angle;
    }
    else if (pass == PASS_PICTURE) {
        float kept[24], *c = (float *)(UINT_PTR)SIDE_CORNERS; /* x, y, two colours, u, v: top left, top right, then below */
        memcpy(kept, c, sizeof kept);
        for (int i = 0; i < 4; i++) {
            c[6 * i] = v.side[i & 1 ? 2 : 0];
            c[6 * i + 1] = v.side[i & 2 ? 3 : 1];
            c[6 * i + 4] = i & 1 ? 256.0f : 0.0f;
            c[6 * i + 5] = i & 2 ? 256.0f : 0.0f;
        }
        g_main(self, edx, pass);
        memcpy(c, kept, sizeof kept);
    }
    else
        g_main(self, edx, pass);
}

/* The nearest skater there is to pick, `step` (-1 or 1) round the list from `from`. */
static int neighbour(const void *self, int from, int step)
{
    int i = from;
    for (int n = 0; n < SKATERS; n++) {
        i = (i + step + SKATERS) % SKATERS;
        if (AT(self, 0xEC + i * 0x20) == 1)
            break;
    }
    return i;
}

/* One of the game's emblem models, as its own method draws it but where ReJet's page wants it. */
static void emblem_draw(void *model, const SkaterEmblem *e, float stretch)
{
    const float x = e->x / 10, y = -e->y / 10, z = -2;
    float *m, was[16], box[4], co, si, size, mx, my;
    if (!model)
        return;
    d3d_measure(box); /* they're all shapes: each as large as fits its place, by its own middle */
    ((Fn2)(*(void ***)model)[5])(model, NULL, 0, 0);
    d3d_measure(NULL);
    if (box[2] <= box[0] || box[3] <= box[1])
        return;
    size = e->w / 10 / (box[2] - box[0]);
    if (size > e->h / 10 / (box[3] - box[1]))
        size = e->h / 10 / (box[3] - box[1]);
    co = cosf(e->turn) * size;
    si = sinf(e->turn) * size;
    mx = (box[0] + box[2]) / 2;
    my = (box[1] + box[3]) / 2;
    ((void(__cdecl *)(void))(UINT_PTR)GA(0x1BB480u))(); /* a copy of the top matrix */
    m = **(float ***)(UINT_PTR)MATRICES;
    memcpy(was, m, sizeof was);
    for (int i = 0; i < 4; i++) {
        const float right = was[i], up = was[4 + i], ahead = was[8 + i];
        m[i] = right * co / stretch + up * si;
        m[4 + i] = -right * si / stretch + up * co;
        m[12 + i] = was[12 + i] + right * x + up * y + ahead * z - (m[i] * mx + m[4 + i] * my);
    }
    ((Fn1)(UINT_PTR)GA(0x486D0u))(model, NULL, (int)e->colour);
    ((Fn2)(*(void ***)model)[5])(model, NULL, 0, 0);
    ((Fn1)(UINT_PTR)GA(0x486D0u))(model, NULL, (int)0xFF94FFDBu); /* as the game leaves it */
    ((void(__cdecl *)(void))(UINT_PTR)GA(0x1BB510u))();
}

static void emblems_draw(void *origin, void *const *model, const SkaterEmblem *e, int n, float stretch)
{
    void *renderer = *(void **)(UINT_PTR)RENDERER, *cameras = (void *)(UINT_PTR)CAMERAS;
    void(__stdcall *const nearer)(void *, float) = (void(__stdcall *)(void *, float))(*(void ***)renderer)[0x84 / 4];
    int camera[0x1C];
    d3d_own_view(stretch);
    d3d_own_view(0);
    nearer(renderer, -25.0f);
    ((void(__cdecl *)(void))(UINT_PTR)GA(0x1BB4C0u))(); /* a plain matrix */
    ((Fn)(UINT_PTR)GA(0x1BB560u))(origin, NULL);
    memcpy(camera, *(void **)(UINT_PTR)DEFAULT_CAMERA, sizeof camera);
    camera[1] = 0xFFFFFF;
    camera[2] = 0;
    camera[4] = camera[5] = 0;
    *(float *)&camera[6] = 1.0f;
    camera[20] = 0;
    ((Fn)(UINT_PTR)GA(0x46E50u))(cameras, NULL);
    ((Fn1)(UINT_PTR)GA(0x46EC0u))(cameras, NULL, (int)(UINT_PTR)camera);
    ((Fn1)(UINT_PTR)GA(0x470C0u))(cameras, NULL, 0);
    for (int i = 0; i < n; i++)
        emblem_draw(model[i], &e[i], stretch);
    ((Fn)(UINT_PTR)GA(0x471B0u))(cameras, NULL);
    ((void(__cdecl *)(void))(UINT_PTR)GA(0x1BB510u))();
    nearer(renderer, 0);
}

static unsigned long g_select_frame; /* when ReJet's player select was last drawn */

int gamemenus_select_shown(void)
{
    return g_select_frame && d3d_frame() - g_select_frame <= 1;
}

static void __fastcall select_draw(void *self, void *edx, int pass)
{
    const int state = AT(self, 0x44), sel = AT(self, 0x5C);
    if ((pass == 0 || pass == 8) && (state == STATE_CHOOSING || state == STATE_MESSAGE || state == STATE_CHOSEN) && sel >= 0 &&
        sel < SKATERS && ours()) {
        static char names[3][32];
        const unsigned char *all = *(const unsigned char **)(UINT_PTR)GAME_OBJECTS;
        const int place[3] = {neighbour(self, sel, -1), sel, neighbour(self, sel, 1)};
        const float *stats = *(const float **)((const unsigned char *)self + 0xE0);
        SkaterScreen k = {0};
        SkaterEmblem e[3];
        SkaterViews v;
        int id[3];
        for (int i = 0; i < 3; i++) {
            const char *n;
            id[i] = AT(self, 0xE4 + place[i] * 0x20);
            if (id[i] < 0 || id[i] >= SKATERS)
                goto game;
            n = ((const char *const *const *)(UINT_PTR)NAMES)[1][((const int *)(UINT_PTR)NAME_OF)[id[i]]]; /* the English ones */
            strncpy(names[i], n ? n : "", sizeof names[i] - 1);
            CharUpperA(names[i]);
            k.name[i] = names[i];
        }
        k.sel = sel;
        k.next = place[2];
        k.chosen = state == STATE_CHOSEN;
        k.busy = state != STATE_CHOOSING;
        k.can_go_back = all && AT(all, 0x7868 + FLAG_FROM_MAP * 4) == 1;
        for (int i = 0; stats && i < SKATER_STATS; i++)
            k.stat[i] = stats[id[1] * SKATER_STATS + i];
        if (menu_skater_views(&v) && menu_skater_draw(&k, e)) {
            void *model[3];
            for (int i = 0; i < 3; i++)
                model[i] = *(void **)((unsigned char *)self + 0x60 + id[i] * 4);
            emblems_draw((unsigned char *)self + 0x4C, model, e, 3, v.stretch);
            g_select_frame = d3d_frame();
            return;
        }
    }
game:
    g_select(self, edx, pass);
}

/* ------------------------------------------------------------------ the map
 *
 * Object 0x1167 runs it. The area's 3D map (vtable 0x1D69E8) and the city's (0x1D69A8) draw first; then the panels round
 * them (0x1D6878, or 0x1D6968 during a test run), the notebook's page (0x1D6A28) or the skaters to change to (0x1D6A70).
 * ReJet draws its page before the 3D map, has the map's own models painted in its colours, with an outline and a shadow
 * (d3d_own_paint), and its own panels after. The area's name comes from an object of its own (0xFDB60). */
#define MAP_OBJECT 0x1167
#define TASKS GA(0x228980u) /* the notebook's lines, by language: six for each area */
#define CLOSE(a, b) (fabsf((a) - (b)) < 0.02f)
static DrawFn g_area, g_city, g_panels, g_run_panels, g_book, g_grid, g_news_line, g_brief, g_brief_map, g_brief_news, g_kind;
static Fn g_title, g_title2;
static MapScreen g_map;
static DWORD g_map_frame; /* when ReJet's page last went under the map */

static int graffiti_open(const unsigned char *map);
static int map_paged(void);
static unsigned char *map_object(void)
{
    unsigned char *all = *(unsigned char **)(UINT_PTR)GAME_OBJECTS;
    return all ? *(unsigned char **)(all + 0x98 + MAP_OBJECT * 4) : NULL;
}

/* An area by the game's number for it (district << 16 | place), in the map's order. */
static int map_area(unsigned id)
{
    static const signed char first[] = {MAP_GARAGE, 0, 4, 9, 14, 17};
    const unsigned d = id >> 16;
    return d < sizeof first ? first[d] + (int)(id & 0xFFFF) : -1;
}

/* What a pass draws: the area's outer shell (which is what its walls are) or the city's part not seen yet, then the map,
 * then the souls, tags and player. */
static enum { PART_UNDER, PART_MAP, PART_MARKS } g_part;
static DWORD g_all_one; /* the pass that lays the whole map down in one colour: its shadow, its outline */

static int is(const float m[4], float r, float g, float b)
{
    return CLOSE(m[0], r) && CLOSE(m[1], g) && CLOSE(m[2], b);
}

static int g_label_area[MAP_LABELS], g_label_n; /* the places the map names, in the order it draws them */

static int name_drawn(const float m[4], float x, float y)
{
    if (!is(m, 0, 0.2f, 0.2f))
        return 0;
    if (!g_all_one && g_part == PART_MAP && g_map.labels < g_label_n && g_map.labels < MAP_LABELS) {
        g_map.label[g_map.labels].area = g_label_area[g_map.labels];
        g_map.label[g_map.labels].x = x;
        g_map.label[g_map.labels].y = y;
        g_map.labels++;
    }
    return 1;
}

/* The area's own models: its floor, its roofs, and the shell round it. */
static int is_level(const float m[4])
{
    return is(m, 0.2f, 0.7f, 0.6f) || is(m, 0, 0.5f, 0.7f) || (CLOSE(m[0], m[1]) && CLOSE(m[1], m[2]));
}

static int area_paint(const float m[4], float x, float y, DWORD *colour, float *flat)
{
    if (name_drawn(m, x, y))
        return 0; /* names go on ReJet's labels */
    if (is(m, 0.82f, 1, 0)) { /* the lines through the player: where they cross the walls shows how high things are */
        *colour = 0xFFFFC21Au;
        *flat = 0.3f;
        return !g_all_one && g_part == PART_MAP;
    }
    if (!is_level(m)) { /* souls, tags, targets, the player: a colour inside a dark rim */
        const float most = m[0] > m[1] ? (m[0] > m[2] ? m[0] : m[2]) : (m[1] > m[2] ? m[1] : m[2]);
        if (g_all_one || g_part != PART_MARKS)
            return 0;
        if ((is(m, 0, 1, 1) || is(m, 0.6f, 0.16f, 0) || is(m, 0.86f, 1, 0) || is(m, 0.47f, 0.38f, 0.75f)) && g_map.marks < MAP_MARKS) {
            g_map.mark[g_map.marks].x = x;
            g_map.mark[g_map.marks++].y = y;
        }
        *colour = is(m, 0, 1, 1)                  ? 0xFFFFFFFFu /* someone else: a rival in a race, a friend to talk to */
                  : is(m, 0.6f, 0.16f, 0)         ? 0xFFF0281Eu /* a graffiti soul */
                  : is(m, 0.7f, 0.4f, 0)          ? 0xFFFFA01Eu /* a tag to spray */
                  : is(m, 0.86f, 1, 0)            ? 0xFFFFC21Au
                  : is(m, 0.47f, 0.38f, 0.75f)    ? 0xFF9A3CFFu
                  : is(m, 0.84f, 0, 0)            ? 0xFFFFFFFFu /* a race's way round */
                  : most < 0.51f                  ? 0xFF111111u
                                                  : 0xFF000000u | (DWORD)(m[0] / most * 255) << 16 | (DWORD)(m[1] / most * 255) << 8 | (DWORD)(m[2] / most * 255);
        return is(m, 0.47f, 0.38f, 0.75f) || is(m, 0.15f, 0, 0.35f) ? 2 : 1; /* targets: larger */
    }
    if (g_all_one) {
        *colour = g_all_one;
        return m[3] > 0.1f;
    }
    if (g_part != (m[3] < 0.9f ? PART_UNDER : PART_MAP) || m[3] < 0.1f)
        return 0;
    *flat = 0.3f;
    if (is(m, 0, 0.5f, 0.7f))
        *colour = 0xFF1E6480u; /* roofs */
    else if (is(m, 0.2f, 0.7f, 0.6f))
        *colour = 0xFF00C4BEu, *flat = 0; /* ground: its slopes stand out */
    else
        *colour = 0xFF181E22u;
    return 1;
}

static int city_paint(const float m[4], float x, float y, DWORD *colour, float *flat)
{
    if (name_drawn(m, x, y))
        return 0;
    (void)flat;
    if (g_all_one) {
        *colour = g_all_one;
        return m[3] > 0.9f;
    }
    if (g_part != (m[3] < 0.9f ? PART_UNDER : PART_MAP))
        return 0;
    *colour = m[3] < 0.9f            ? 0xFF17939Au  /* not been there yet */
              : is(m, 0, 0.47f, 0.46f) ? 0xFF008C92u  /* edges */
              : is(m, 0.25f, 0.7f, 0.7f) ? 0xFF00C4BEu
              : is(m, 0.7f, 0.34f, 0.01f) ? 0xFFF07A10u /* the way just taken */
              : m[0] > 0.8f             ? 0xFFFFC21Au  /* the ways between */
                                        : 0xFF144A60u; /* sides */
    return 1;
}

static DWORD g_brief_back; /* when a briefing's page last went down, before its map */

/* The game's 3D map on ReJet's page: its shadow, its outline, then itself. */
static int map_draw(DrawFn game, void *self, void *edx, int pass, D3dPaintFn paint)
{
    SkaterViews v;
    MapPlace p;
    float ox, oy;
    if (!ours() || !menu_skater_views(&v) || !menu_map_back(&p, g_brief_back != d3d_frame()))
        return 0;
    g_map_frame = d3d_frame();
    ox = p.line_x;
    oy = p.line_y;
    d3d_own_view(v.stretch);
    g_all_one = 0;
    if (paint == city_paint) {
        g_part = PART_UNDER;
        d3d_own_paint(paint, p.scale, p.dx, p.dy, 0);
        game(self, edx, pass);
    }
    g_all_one = 0xFF004A54u;
    d3d_own_paint(paint, p.scale, p.dx + 2.2f * ox, p.dy - 2.6f * oy, 0);
    game(self, edx, pass);
    g_all_one = 0xFF111111u;
    for (int i = 0; i < 8; i++) {
        const float a = (float)i * 0.78539816f;
        d3d_own_paint(paint, p.scale, p.dx + cosf(a) * ox, p.dy + sinf(a) * oy, 0);
        game(self, edx, pass);
    }
    g_all_one = 0;
    d3d_own_paint(paint, p.scale, p.dx, p.dy, 1);
    if (paint == area_paint) {
        g_part = PART_UNDER;
        game(self, edx, pass);
    }
    g_part = PART_MAP;
    d3d_own_paint(paint, p.scale, p.dx, p.dy, 2);
    g_map.labels = g_map.marks = 0;
    game(self, edx, pass);
    if (paint == area_paint) {
        g_part = PART_MARKS;
        d3d_own_paint(paint, p.scale, p.dx, p.dy, 2);
        game(self, edx, pass);
    }
    d3d_own_paint(NULL, 1, 0, 0, 1);
    d3d_own_view(0);
    return 1;
}

static int draws(int pass) { return pass == 0 || pass == 8 || pass == PASS_SCENE; }

static void __fastcall area_draw(void *self, void *edx, int pass)
{
    const unsigned char *map = map_object();
    if (graffiti_open(map) && map_paged())
        return; /* the page covers it */
    if (map && draws(pass)) {
        const int *area = *(const int *const *)(map + 0x1C4);
        g_label_n = 0;
        for (int i = 0; area && i < area[2] && g_label_n < MAP_LABELS; i++) {
            const int kind = *(const int *)((UINT_PTR)area[3] + (UINT_PTR)i * 16);
            if (kind >= 12 && kind <= 34 && AT(self, 0xA8 + kind * 4))
                g_label_area[g_label_n++] = kind - 12;
        }
        if (map_draw(g_area, self, edx, pass, area_paint))
            return;
    }
    g_area(self, edx, pass);
}

static void __fastcall city_draw(void *self, void *edx, int pass)
{
    if (graffiti_open(map_object()) && map_paged())
        return;
    if (map_object() && draws(pass)) {
        g_label_n = 0;
        for (int i = 0; i < 23; i++)
            if (AT(self, 0xF4 + i * 4))
                g_label_area[g_label_n++] = i;
        if (map_draw(g_city, self, edx, pass, city_paint))
            return;
    }
    g_city(self, edx, pass);
}

static DWORD g_brief_frame; /* when a mission's briefing was last up */

static int map_up(void) { return map_object() || d3d_frame() - g_brief_frame <= 1; }
static int map_paged(void) { return d3d_frame() - g_map_frame <= 1; }

/* What kind of mission it is ("City Rush"), a picture of the game's: in its own shape, and under the list, where the map
 * doesn't reach. */
#define KIND_HEIGHT 47.7f /* the screen's height where it is, in the game's units (measured) */
#define KIND_LEFT (-0.546f) /* where its left edge is, from the middle, in heights of the screen */
static DWORD g_kind_frame;
static int g_kind_is; /* 1 + the kind, as VS Mode numbers them; 0 for one that's only known to the game */

static int mission_kind(void) { return g_kind_is && d3d_frame() - g_kind_frame <= 1 ? g_kind_is : 0; }

static void __fastcall kind_draw(void *self, void *edx, int pass)
{
    static const signed char KIND[5] = {1, 3, 4, 5, 2}; /* by the picture's number, from 0x12 */
    float *x = (float *)((unsigned char *)self + 0x60), was = *x;
    SkaterViews v;
    MapPlace p;
    if ((pass != 0 && pass != 8) || !ours() || !map_up() || !map_paged() || !menu_skater_views(&v) || !menu_map_back(&p, 0)) {
        g_kind(self, edx, pass);
        return;
    }
    g_kind_is = AT(self, 0x90) >= 0x12 && AT(self, 0x90) <= 0x16 ? KIND[AT(self, 0x90) - 0x12] : 0;
    g_kind_frame = d3d_frame();
    if (g_kind_is) /* ReJet's page names it */
        return;
    *x = was + (p.list_x - KIND_LEFT) * KIND_HEIGHT;
    d3d_own_view(v.stretch);
    g_kind(self, edx, pass);
    d3d_own_view(0);
    *x = was;
}

/* The arrow over your head by a way out (0x102EB0) and its sign with the area's name. ReJet's HUD has its own of both
 * (menu_travel); the arrow of another kind (+0x58), which has no area, stays the game's. */
#define FIRST_AREA_SIGN 0xF /* the words' number for the first area; they're in the map's order */
static DrawFn g_way;
static int g_way_flag; /* where the last arrow ReJet drew keeps its sign's flag (its +0xB0), and when */
static DWORD g_way_frame;

static void __fastcall way_draw(void *self, void *edx, int pass)
{
    const float in = *(float *)&AT(self, 0xA0);
    if ((pass == 0 || pass == 3 || pass == 5 || pass == 8) && AT(self, 0x58) == 0 && ours() &&
        menu_travel(AT(self, 0x7C), in, AT(self, 0x5C) - FIRST_AREA_SIGN, self)) {
        g_way_flag = (int)(INT_PTR)&AT(self, 0xB0);
        g_way_frame = d3d_frame();
        return;
    }
    g_way(self, edx, pass);
}

/* Is this that arrow's sign? It points back to the flag (+0x9C), and may outlast the arrow by a few frames. */
static int way_sign(const void *self)
{
    return g_way_flag && AT(self, 0x9C) == g_way_flag && d3d_frame() - g_way_frame <= 30;
}

static void __fastcall title_draw(void *self, void *edx)
{
    const int kind = AT(self, 0x54); /* the same method shows the place you finished in, 1st to 4th */
    if (way_sign(self))
        return;
    if (kind >= 0x28 && kind <= 0x2B && AT(LANGUAGE, 0) == 1 && menu_result(kind, *(float *)&AT(self, 0x90), *(float *)&AT(self, 0x74), self))
        return;
    if (!map_up() || !map_paged())
        g_title(self, edx);
}

static void __fastcall title_draw2(void *self, void *edx)
{
    if (way_sign(self))
        return;
    if (!map_up() || !map_paged())
        g_title2(self, edx);
}

/* The line that scrolls over the map, saying what to do (0xFA1D0): ReJet's page has it. */
static char g_news[160];
static DWORD g_news_frame;

static int news_take(void *self)
{
    const char *s = *(const char *const *)((unsigned char *)self + 0x44);
    if (!map_up() || !map_paged() || !s)
        return 0;
    size_t n = 0;
    for (; *s && n + 1 < sizeof g_news; s++) {
        if (*s == '$' && s[1]) { /* $n: a new line; $cN: a colour */
            if (s[1] == 'n')
                g_news[n++] = ' ';
            s += s[1] == 'c' && s[2] ? 2 : 1;
        }
        else
            g_news[n++] = *s;
    }
    g_news[n] = 0;
    g_news_frame = d3d_frame();
    return 1;
}

static void __fastcall news_draw(void *self, void *edx, int pass)
{
    if (!news_take(self))
        g_news_line(self, edx, pass);
}

static void __fastcall brief_news_draw(void *self, void *edx, int pass)
{
    if (!news_take(self))
        g_brief_news(self, edx, pass);
}

int gamemenus_news_method(unsigned long draw)
{
    return draw == (unsigned long)(UINT_PTR)news_draw || draw == (unsigned long)(UINT_PTR)brief_news_draw;
}

/* Whether the list's entry with this number can be chosen (0x78400). */
static int map_enabled(const unsigned char *map, int number)
{
    const int n = AT(*(unsigned char *const *)(map + 0xA0), 4), *e = *(const int *const *)(map + 0xA4);
    for (int i = 0; i < n; i++)
        if (e[8 * i] == number)
            return e[8 * i + 2] != 0;
    return 0;
}

/* ReJet's own line in the map's list, Graffiti: the game's code moves through the list and, when a line is chosen, keeps
 * the page it leads to at +0x458. It does nothing on a page it doesn't know, so ReJet runs this one (ui/tags.c). */
#define GAME_ALLOC ((void *(__cdecl *)(unsigned))(UINT_PTR)GA(0x4B080u))
#define GAME_FREE ((void(__cdecl *)(void *))(UINT_PTR)GA(0x4B090u))
#define GAME_SOUND ((void(__cdecl *)(int, int, int))(UINT_PTR)GA(0x119F10u))
#define PAD_PRESSED GA(0x258788u)
#define PAD_HELD GA(0x258784u)
#define PAD_STICK GA(0x258794u) /* x, y */
#define PAD_NOW GA(0x2587C0u)   /* whose */
#define PAD_THERE GA(0x2586BCu) /* by port, 0x40 bytes apart */
enum { LINE = 0x20, LINES = 4, LINE_GRAFFITI = 9, AT_GRAFFITI = 1, PAGE_GRAFFITI = 7, MAP_RUNNING = 3 };
static Fn g_map_step;

static void map_lines(unsigned char *map)
{
    int *list = *(int **)(map + 0xA0);
    unsigned char *line = *(unsigned char **)(map + 0xA4), *more;
    const int kind = AT(map, 0x454); /* 0 out in an area, 1 at a save point, 2 in a test run */
    const int want = ours() && (kind == 0 || kind == 1) && tags_ready();
    if (!list || !line || want == (list[1] == LINES + 1) || (list[1] != LINES && list[1] != LINES + 1) || (kind != 0 && kind != 1))
        return;
    if (!want) { /* the game's own menus came back on with the map up */
        memmove(line + LINE * AT_GRAFFITI, line + LINE * (AT_GRAFFITI + 1), LINE * (LINES - AT_GRAFFITI));
        list[1] = LINES;
        list[2] -= list[2] >= AT_GRAFFITI && list[2] > 0;
        if (AT(map, 0x458) == PAGE_GRAFFITI)
            AT(map, 0x458) = 0;
        return;
    }
    if (!(more = (unsigned char *)GAME_ALLOC(LINE * (LINES + 1))))
        return;
    memcpy(more, line, LINE * AT_GRAFFITI);
    memset(more + LINE * AT_GRAFFITI, 0, LINE);
    AT(more, LINE * AT_GRAFFITI) = LINE_GRAFFITI;
    AT(more, LINE * AT_GRAFFITI + 4) = PAGE_GRAFFITI;
    AT(more, LINE * AT_GRAFFITI + 8) = 1;
    memcpy(more + LINE * (AT_GRAFFITI + 1), line + LINE * AT_GRAFFITI, LINE * (LINES - AT_GRAFFITI));
    *(unsigned char **)(map + 0xA4) = more;
    list[1] = LINES + 1;
    list[2] += list[2] >= AT_GRAFFITI;
    GAME_FREE(line);
}

static int graffiti_open(const unsigned char *map) { return map && ours() && AT(map, 0x458) == PAGE_GRAFFITI; }

static void __fastcall map_step(void *self, void *edx)
{
    unsigned char *map = (unsigned char *)self;
    static int open;
    map_lines(map);
    if (graffiti_open(map) && AT(map, 0x128) == MAP_RUNNING && AT(PAD_THERE, (AT(PAD_NOW, 0) & 3) * 0x40)) {
        const float *stick = (const float *)(UINT_PTR)PAD_STICK;
        const int held = AT(PAD_HELD, 0);
        const int dir = (held & 0x1000) || stick[1] < -0.5f ? TAG_UP : (held & 0x2000) || stick[1] > 0.5f ? TAG_DOWN
                        : (held & 0x4000) || stick[0] < -0.5f ? TAG_LEFT : (held & 0x8000) || stick[0] > 0.5f ? TAG_RIGHT : 0;
        int sound = -1;
        if (!open)
            tags_page_open();
        open = 1;
        if (!tags_page_step(dir, (AT(PAD_PRESSED, 0) & 5) != 0, (AT(PAD_PRESSED, 0) & 10) != 0, &sound)) {
            AT(map, 0x458) = 0;
            open = 0;
        }
        if (sound >= 0)
            GAME_SOUND(8, sound, 0);
        return;
    }
    if (!graffiti_open(map))
        open = 0;
    g_map_step(self, edx);
}

static DWORD g_counted; /* when the choices were last drawn */

static int panels(int test_run)
{
    const unsigned char *map = map_object();
    MapScreen *m = &g_map;
    if (!map || !map_paged())
        return 0;
    m->here = map_area((unsigned)AT(map, 0x134));
    m->city = AT(map, 0x148) != 0;
    m->counts = !test_run;
    m->souls_all = achievements_souls_owned(); /* not the map's + 0x1B0: that counts the starting designs too */
    m->souls = AT(map, 0x1B4);
    m->tags = AT(map, 0x1BC);
    m->percent = AT(map, 0x1C0);
    if (d3d_frame() - g_counted > 2) { /* the map has just come up: how many there are of each */
        int done, total;
        hud_stage_tags(&done, &total);
        m->tags_here = done == m->tags ? total : 0;
        m->souls_here = m->here >= 0 ? achievements_souls(m->here + 2) : 0; /* the same order, from 2 */
        m->souls_total = achievements_souls(-1);
        log_printf("map: souls %d of %d here, %d of %d in all; tags %d (%d%%), %d of %d counted\n", m->souls, m->souls_here,
                   m->souls_all, m->souls_total, m->tags, m->percent, done, total);
    }
    g_counted = d3d_frame();
    m->can_change = !test_run && AT(map, 0x144) != 0;
    m->news = g_news[0] && d3d_frame() - g_news_frame <= 1 ? g_news : NULL;
    m->kind = mission_kind();
    m->n = AT(*(unsigned char *const *)(map + 0xA0), 4);
    if (m->n < 1 || m->n > (int)(sizeof m->list / sizeof m->list[0]))
        return 0;
    for (int i = 0; i < m->n; i++) {
        const int number = AT(*(unsigned char *const *)(map + 0xA4), i * LINE);
        m->list[i] = number == LINE_GRAFFITI ? 6 : test_run ? i + 3 : number;
        m->enabled[i] = map_enabled(map, number);
    }
    m->choice = AT(*(unsigned char *const *)(map + 0xA0), 8);
    if (m->choice < 0 || m->choice >= m->n)
        return 0;
    return menu_map_front(m);
}

static void __fastcall panels_draw(void *self, void *edx, int pass)
{
    PickPage p;
    if ((pass == 0 || pass == 8) && graffiti_open(map_object()) && tags_page(&p) && menu_garage_pick(&p)) {
        g_map_frame = d3d_frame();
        return;
    }
    if ((pass != 0 && pass != 8) || !panels(0))
        g_panels(self, edx, pass);
}

static void __fastcall run_panels_draw(void *self, void *edx, int pass)
{
    if ((pass != 0 && pass != 8) || !panels(1))
        g_run_panels(self, edx, pass);
}

/* A mission's briefing, before it starts: a page of its own (vtable 0x1D65E0) under its own 3D map (0x1D6620), which has
 * the same models as the pause map's. The game's page waits for A in its state 1. */
static int g_brief_waits;

static void __fastcall brief_draw(void *self, void *edx, int pass)
{
    if ((pass == 0 || pass == 8) && ours()) {
        MapPlace p;
        g_brief_frame = d3d_frame();
        g_brief_waits = AT(self, 0x7C) == 1;
        if (menu_map_back(&p, 1)) { /* now, as the kind of mission ("City Rush", the game's picture) goes on next */
            g_brief_back = d3d_frame();
            return;
        }
    }
    g_brief(self, edx, pass);
}

static void __fastcall brief_map_draw(void *self, void *edx, int pass)
{
    if (draws(pass) && AT(self, 0x15C) != 2) {
        const int *area = *(const int *const *)((unsigned char *)self + 0x184);
        MapScreen *m = &g_map;
        g_label_n = 0;
        for (int i = 0; area && i < area[2] && g_label_n < MAP_LABELS; i++) {
            const int kind = *(const int *)((UINT_PTR)area[3] + (UINT_PTR)i * 16);
            if (kind >= 12 && kind <= 34 && AT(self, 0x9C + kind * 4))
                g_label_area[g_label_n++] = kind - 12;
        }
        if (map_draw(g_brief_map, self, edx, pass, area_paint)) {
            m->here = map_area((unsigned)AT(self, 0x164));
            m->city = m->counts = m->can_change = 0;
            m->news = g_news[0] && d3d_frame() - g_news_frame <= 1 ? g_news : NULL;
            m->kind = mission_kind();
            m->n = 1;
            m->choice = 0;
            m->list[0] = 5;
            m->enabled[0] = g_brief_waits;
            menu_map_front(m);
            return;
        }
    }
    g_brief_map(self, edx, pass);
}

/* A line of the notebook in letters ReJet's lettering has: the signs it names in Japanese, in English. */
static void notebook_text(char *out, size_t size, const char *in)
{
    static const struct { const char *from, *to; } WORDS[] = {
        {"\x81\x63", "..."},
        {"\"\x8f\xe6\"", "the \"up\" sign"},
        {"\"\x82\xbe\x82\xe9\x82\xdc\x8f\xa4\x93X\x8aX\"", "the Daruma shopping street"},
        {"\"\x93\x8c\x93\xec\x90\xbc\x96k\x93\x8c\"", "East, south, west, north, east"},
        {"->", " > "},
    };
    size_t n = 0;
    const int number = in[strspn(in, "0123456789")] == 0 && strlen(in) > 3;
    while (*in && n + 1 < size) {
        unsigned w = 0;
        while (w < sizeof WORDS / sizeof WORDS[0] && strncmp(in, WORDS[w].from, strlen(WORDS[w].from)))
            w++;
        if (w < sizeof WORDS / sizeof WORDS[0]) {
            for (const char *p = WORDS[w].to; *p && n + 1 < size; p++)
                out[n++] = *p;
            in += strlen(WORDS[w].from);
            continue;
        }
        out[n++] = *in++;
        if (number && *in && strlen(in) % 3 == 0 && n + 1 < size)
            out[n++] = ',';
    }
    out[n] = 0;
    if (number)
        strncat_s(out, size, " points", _TRUNCATE);
}

static void __fastcall book_draw(void *self, void *edx, int pass)
{
    const int area = AT(self, 0xE4), flags = AT(self, 0xE8);
    if ((pass == 0 || pass == 8) && ours() && area >= 0 && area < 14) {
        const char *const *lines = ((const char *const *const *)(UINT_PTR)TASKS)[1] + 6 * area;
        NotebookScreen b = {0};
        b.area = area;
        b.arrows = 1;
        for (int i = 0; i < NOTEBOOK_LINES; i++) {
            if (i && flags >= 0)
                break;
            notebook_text(b.text[i], sizeof b.text[i], lines[i]);
            b.done[i] = (flags & (i ? 0x80000000u >> i : 0x02000000u)) != 0;
        }
        if (menu_notebook_draw(&b)) {
            g_map_frame = d3d_frame();
            return;
        }
    }
    g_book(self, edx, pass);
}

static void __fastcall grid_draw(void *self, void *edx, int pass)
{
    const unsigned char *map = map_object();
    if ((pass == 0 || pass == 8) && map && ours()) {
        const int *slot = *(const int *const *)(map + 0xA8);
        GridScreen k = {0};
        SkaterEmblem e[GRID_SLOTS + 1];
        void *model[GRID_SLOTS + 1] = {0};
        SkaterViews v;
        k.sel = AT(*(unsigned char *const *)(map + 0xA0), 0x18);
        for (int i = 0; i < GRID_SLOTS; i++) {
            const int id = slot[8 * i];
            model[i] = *(void **)((unsigned char *)self + 0x54 + i * 4);
            if (!model[i] || id < 0 || id >= SKATERS)
                continue;
            k.name[i] = ((const char *const *const *)(UINT_PTR)NAMES)[1][((const int *)(UINT_PTR)NAME_OF)[id]];
            k.open[i] = slot[8 * i + 3] == 0;
        }
        if (k.sel >= 0 && k.sel < GRID_SLOTS && menu_skater_views(&v) && menu_grid_draw(&k, e)) {
            model[GRID_SLOTS] = model[k.sel];
            g_map_frame = d3d_frame();
            emblems_draw((unsigned char *)self + 0xB4, model, e, GRID_SLOTS + 1, v.stretch);
            return;
        }
    }
    g_grid(self, edx, pass);
}

static void wrap(DWORD at, void *ours_, void **game)
{
    void **slot = (void **)(UINT_PTR)at;
    DWORD old;
    *game = *slot;
    VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &old);
    *slot = ours_;
    VirtualProtect(slot, sizeof *slot, old, &old);
}

void gamemenus_install(void)
{
    const struct { DWORD slot, method; void *ours, **game; } w[] = {
        {GA(0x1CB80Cu), GA(0x50AF0u), (void *)side_draw, (void **)&g_side},     /* vtable 0x1CB800, slot 3 */
        {GA(0x1CB84Cu), GA(0x50E50u), (void *)main_draw, (void **)&g_main},     /* vtable 0x1CB840, slot 3 */
        {GA(0x1DC97Cu), GA(0x11B620u), (void *)select_draw, (void **)&g_select}, /* vtable 0x1DC970, slot 3 */
        {GA(0x1D6A0Cu), GA(0x1154B0u), (void *)area_draw, (void **)&g_area},
        {GA(0x1D69CCu), GA(0x1141E0u), (void *)city_draw, (void **)&g_city},
        {GA(0x1CE3DCu), GA(0x79260u), (void *)map_step, (void **)&g_map_step},
        {GA(0x1D689Cu), GA(0x113410u), (void *)panels_draw, (void **)&g_panels},
        {GA(0x1D698Cu), GA(0x113DD0u), (void *)run_panels_draw, (void **)&g_run_panels},
        {GA(0x1D6A4Cu), GA(0x115A60u), (void *)book_draw, (void **)&g_book},
        {GA(0x1D6A94u), GA(0x116470u), (void *)grid_draw, (void **)&g_grid},
        {GA(0x1D839Cu), GA(0xFA1D0u), (void *)news_draw, (void **)&g_news_line},
        {GA(0x1D23CCu), GA(0xFA1D0u), (void *)brief_news_draw, (void **)&g_brief_news},
        {GA(0x1D2344u), GA(0xF8810u), (void *)kind_draw, (void **)&g_kind},
        {GA(0x1D65ECu), GA(0x111D50u), (void *)brief_draw, (void **)&g_brief},
        {GA(0x1D662Cu), GA(0x112EA0u), (void *)brief_map_draw, (void **)&g_brief_map},
        {GA(0x1D5BA4u), GA(0x102EB0u), (void *)way_draw, (void **)&g_way}, /* vtable 0x1D5B98, slot 3 */
        {GA(0x226388u), GA(0xFDB60u), (void *)title_draw, (void **)&g_title}, /* the area's name, by its two passes */
        {GA(0x22638Cu), GA(0xFDB60u), (void *)title_draw2, (void **)&g_title2},
    };
    if (g_side)
        return;
    for (int i = 0; i < (int)(sizeof w / sizeof w[0]); i++)
        if (*(DWORD *)(UINT_PTR)w[i].slot != w[i].method) {
            log_printf("gamemenus: the game's menus aren't where expected; they stay as they are\n");
            return;
        }
    for (int i = 0; i < (int)(sizeof w / sizeof w[0]); i++)
        wrap(w[i].slot, w[i].ours, w[i].game);
}
