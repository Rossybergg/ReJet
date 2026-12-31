/* Based on ReJet (https://github.com/Rossybergg/ReJet). HUD and menu designs by the ReJet project.
 * This code is GPL-3.0 with additional terms (LICENSE-ADDITIONAL-TERMS.md): keep this notice. ReJet's artwork,
 * and its designs recreated other than through this code, are not open source (ASSETS-LICENSE.md). */

/* ReJet's Garage menus (docs/SUBSYSTEMS.md, "The Garage's menus"; drawn by ui/menu.c). The game still runs them: ReJet
 * wraps each page's draw method (a vtable slot), reads what the page is showing and draws its own instead. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "d3d/d3d.h"
#include "disc.h"
#include "kernel.h"
#include "settings.h"
#include "ui/garagemenus.h"
#include "ui/menu.h"

#define GAME_OBJECTS GA(0x236580u) /* to the game's objects by number, from +0x98 */
#define OBJ_GARAGE 0x128A          /* what the pages show: a list of entries for each */
#define LANGUAGE GA(0x258818u)
#define TRACK_TITLES GA(0x22BC50u)
#define TRACK_ARTISTS GA(0x22BCC8u)
#define OBJ_GRAFFITI 0x1DE2             /* picks and edits graffiti */
#define OBJ_TEXT 0x1166                 /* prints text over everything; without it nothing is printed */
#define GRAFFITI_NAMES GA(0x22D9D8u)    /* 28 of each size, in English */
#define GRAFFITI_PLACES GA(0x22C4E4u)   /* where a design is shown while picking: x, y, scale for each size */
#define AT(p, off) (*(int *)((unsigned char *)(p) + (off)))
#define FAT(p, off) (*(float *)((unsigned char *)(p) + (off)))

enum { TRACKS = 30 };
enum { LIST_HOME = 0, LIST_PRACTICE = 3, LIST_SOUND = 5, LIST_RUN = 6 };      /* the entries of each page */
enum { ENTRY_NUMBER = 0, ENTRY_OPEN = 8, ENTRY_VALUE = 12, ENTRY_SIZE = 16 }; /* what an entry holds */

typedef void(__fastcall *DrawFn)(void *self, void *edx_unused, int pass);
static DrawFn g_home, g_system, g_options, g_practice, g_sound, g_run, g_graffiti, g_pick, g_edit, g_editor;

static int ours(int pass) /* our lettering is English */
{
    return (pass == 0 || pass == 8) && g_settings.title_menu && AT(LANGUAGE, 0) == 1;
}

static int entry(int list, int i, int field)
{
    const unsigned char *objects = *(unsigned char *const *)(UINT_PTR)GAME_OBJECTS;
    const unsigned char *o = objects ? *(unsigned char *const *)(objects + 0x98 + OBJ_GARAGE * 4) : NULL;
    const unsigned char *all = o ? *(unsigned char *const *)(o + 0xB4 + list * 4) : NULL;
    return all ? AT(all, i * ENTRY_SIZE + field) : -1;
}

static unsigned open_ones(int list, int n)
{
    unsigned bits = 0;
    for (int i = 0; i < n; i++)
        bits |= (unsigned)(entry(list, i, ENTRY_OPEN) == 1) << i;
    return bits;
}

static void __fastcall home_draw(void *self, void *edx, int pass)
{
    if (!ours(pass) || !menu_garage_rail(GARAGE_HOME, AT(self, 0x48), open_ones(LIST_HOME, 6)))
        g_home(self, edx, pass);
}

static void __fastcall system_draw(void *self, void *edx, int pass)
{
    if (!ours(pass) || !menu_garage_rail(GARAGE_SYSTEM, AT(self, 0x48), 3))
        g_system(self, edx, pass);
}

static void __fastcall run_draw(void *self, void *edx, int pass)
{
    if (!ours(pass) || !menu_garage_rail(GARAGE_RUN, AT(self, 0x48), open_ones(LIST_RUN, 4)))
        g_run(self, edx, pass);
}

static void __fastcall options_draw(void *self, void *edx, int pass)
{
    if (!ours(pass) || !menu_garage_options(AT(self, 0x48), AT(self, 0x50), FAT(self, 0x54), FAT(self, 0x58)))
        g_options(self, edx, pass);
}

static void __fastcall practice_draw(void *self, void *edx, int pass)
{
    int state[PRACTICE_LESSONS];
    for (int i = 0; i < PRACTICE_LESSONS; i++)
        state[i] = entry(LIST_PRACTICE, i, ENTRY_VALUE);
    if (!ours(pass) || !menu_garage_practice(AT(self, 0x48), state))
        g_practice(self, edx, pass);
}

static void __fastcall sound_draw(void *self, void *edx, int pass)
{
    const int track = AT(self, 0x48);
    if (ours(pass) && track >= 0 && track < TRACKS &&
        menu_garage_sound(track, entry(LIST_SOUND, track, ENTRY_NUMBER) + 1, TRACKS, track == AT(self, 0x54) && AT(self, 0x98) < 2,
                          ((const char *const *)(UINT_PTR)TRACK_TITLES)[track], ((const char *const *)(UINT_PTR)TRACK_ARTISTS)[track]))
        return;
    g_sound(self, edx, pass);
}

#define PAD_IN_USE GA(0x2587C0u) /* whose controller has the menus, 0 to 3 */

/* The graffiti pages stop when their controller is lost (the graffiti object's 0x1E0) and say so themselves. */
static void lost_pad(const void *graffiti)
{
    if (AT(graffiti, 0x1E0))
        menu_message(MESSAGE_LOST, AT(PAD_IN_USE, 0));
}

/* Graffiti's menu is one of the states of the object that picks and edits them (pass 9). */
static void __fastcall graffiti_draw(void *self, void *edx, int pass)
{
    const int state = AT(self, 0x1C0);
    if (pass == 9 && (state == 4 || state == 8) && ours(0) &&
        menu_garage_rail(GARAGE_GRAFFITI, *(const unsigned short *)((unsigned char *)self + 0x1C4), 7)) {
        lost_pad(self);
        return;
    }
    g_graffiti(self, edx, pass);
}

/* ---------------------------------------------------------------- picking graffiti */

/* The page is a 3D view of a wall with the graffiti on it. The game goes on drawing that, and the design in use, which
 * ReJet moves into its own frame; its buttons, grid and words are left out. */
enum { SHOWN = 0x31EE, MODELS = 0x89, MODEL_POINTERS = 0x2C78, MODEL_BACK = 0x7B, MODEL_FRAME = 9, QUESTION_POINTERS = 0x2510, QUESTIONS = 7 }; /* what's to be drawn, a byte for each model */
enum { FIRST_HAD = 0x19 };                                                           /* the models of the designs the player has */
enum { PICKED = 0x409C, PICKED_OWN = 0x4088, OWN_THERE = 0x90E, OWN_SIZE = 0xA26, OWN_SHEETS = 10 };
enum { PICK_SIZE = 2, PICK_ONE = 3, PICK_SURE = 4, PICK_LEAVING = 9, PICK_READING = 10, PICK_READING2 = 11, PICK_LOAD = 12, PICK_LOAD_END = 15,
       PICK_FADE_IN = 16, PICK_FADE_OUT = 17, PICK_FAILED = 18, PICK_ARRIVING = 21 };

/* Choosing a design to edit is a page of its own over the same wall, with its own states. */
enum { EDIT_ARRIVED = 3, EDIT_FADE_IN = 6, EDIT_FADE_OUT = 7, EDIT_SURE = 8, EDIT_LEAVING = 9, EDIT_AGAIN = 11, EDIT_FAILED = 12 };

static int __fastcall blank_draw(void *self, void *edx, int a, int b)
{
    (void)self, (void)edx, (void)a, (void)b;
    return 0;
}

static const char *graffiti_name(int i)
{
    return i >= 0 && i < PICK_SIZES * 28 ? ((const char *const *)(UINT_PTR)GRAFFITI_NAMES)[i] : NULL;
}

/* What the page shows. Returns 0 while there's nothing of ReJet's on it (moving to or from the wall). */
static int pick_page(const unsigned char *self, const unsigned char *o, PickPage *p)
{
    const int state = AT(self, 0x44), size = AT(o, 0xB44);
    memset(p, 0, sizeof *p);
    if (size < 0 || size > PICK_SIZES)
        return 0;
    if (state == PICK_SIZE || state == PICK_LEAVING || state == PICK_READING || state == PICK_READING2 || state == PICK_ARRIVING)
        p->choosing = 0;
    else if (state == PICK_ONE || (state >= PICK_LOAD && state <= PICK_LOAD_END) || state == PICK_FADE_IN || state == PICK_FADE_OUT)
        p->choosing = 1;
    else if (state == PICK_SURE)
        p->choosing = 2;
    else
        return 0;
    p->page = size;
    p->x = AT(o, 0xB48);
    p->y = AT(o, 0xB4C);
    p->sheets = OWN_SHEETS;
    p->sheet = size == PICK_SIZES ? AT(o, 0xB40) : 0;
    p->in_use = -1;
    if (p->sheet < 0 || p->sheet >= OWN_SHEETS || p->y < 0 || p->y > 3)
        return 0;
    for (int i = 0; i < 28; i++)
        if (size == PICK_SIZES) {
            p->have[i] = o[OWN_THERE + p->sheet * 28 + i] != 0;
            p->tag[i] = o[OWN_SIZE + p->sheet * 28 + i];
        }
        else
            p->have[i] = o[SHOWN + FIRST_HAD + i] != 0;
    if (size < PICK_SIZES && !AT(o, PICKED_OWN + size * 4))
        p->in_use = AT(o, PICKED + size * 4) - size * 28;
    if (size < PICK_SIZES && p->x >= 0 && p->x < 7)
        p->name = graffiti_name(size * 28 + p->y * 7 + p->x);
    p->shown = state >= PICK_LOAD || state == PICK_SURE ? AT(o, 0x1DC) : size; /* the size of what's on show */
    if (state == PICK_ARRIVING)
        p->shown = size;
    if (p->shown < 0 || p->shown >= PICK_SIZES)
        p->shown = -1;
    p->no = AT(o, 0x1138) != 0;
    p->drawn = !(state >= PICK_LOAD && state <= PICK_LOAD_END);
    if (p->shown >= 0 && p->drawn)
        p->shown_name = AT(o, PICKED_OWN + p->shown * 4) ? "Your own graffiti" : graffiti_name(AT(o, PICKED + p->shown * 4));
    return 1;
}

static int edit_page(const unsigned char *self, const unsigned char *o, PickPage *p)
{
    const int state = AT(self, 0x44), size = AT(o, 0x1DC);
    memset(p, 0, sizeof *p);
    p->editing = 1;
    p->page = PICK_SIZES;
    p->x = AT(o, 0xB48);
    p->y = AT(o, 0xB4C);
    p->sheet = AT(o, 0xB40);
    p->sheets = OWN_SHEETS;
    p->in_use = p->shown = -1;
    if (state < EDIT_ARRIVED || state > EDIT_AGAIN || p->sheet < 0 || p->sheet >= OWN_SHEETS || p->y < 0 || p->y > 3)
        return 0;
    p->choosing = state == EDIT_SURE || (state == EDIT_LEAVING && *(const short *)(o + 0x90C)) ? 2 : 1; /* leaving with one chosen */
    p->no = AT(o, 0x1138) != 0;
    for (int i = 0; i < 28; i++) {
        p->have[i] = o[OWN_THERE + p->sheet * 28 + i] != 0;
        p->tag[i] = o[OWN_SIZE + p->sheet * 28 + i];
    }
    if ((state == EDIT_FADE_IN || state == EDIT_FADE_OUT || state == EDIT_SURE) && size >= 0 && size < PICK_SIZES) {
        p->shown = size;
        p->drawn = 1;
        p->shown_name = "Your own graffiti";
    }
    return 1;
}

/* Has the game show designs of size i in ReJet's frame. */
static float pick_place(int i, float *places)
{
    static const float TALL[PICK_SIZES] = {128, 128, 256, 256, 256};
    float height;
    const float stretch = menu_garage_pick_place(i, &places[i * 3], &places[i * 3 + 1], &height);
    places[i * 3 + 2] = height / TALL[i];
    return stretch;
}

static void wall_draw(void *self, void *edx, int pass, DrawFn game, int (*page)(const unsigned char *, const unsigned char *, PickPage *), int failed)
{
    unsigned char *objects = *(unsigned char **)(UINT_PTR)GAME_OBJECTS, *o = objects ? *(unsigned char **)(objects + 0x98 + OBJ_GRAFFITI * 4) : NULL;
    float *places = (float *)(UINT_PTR)GRAFFITI_PLACES, kept[PICK_SIZES * 3], stretch = 0;
    static void *blank_methods[8], *blank[64];
    unsigned char shown[MODELS];
    void **text = (void **)(objects + 0x98 + OBJ_TEXT * 4), **back, **frame, *text_was, *back_was, *frame_was, **question, *question_was[QUESTIONS];
    PickPage p;
    int there;
    if (!ours(0) || !o || !menu_pick_ready()) {
        game(self, edx, pass);
        return;
    }
    there = page(self, o, &p);
    memcpy(shown, o + SHOWN, MODELS);
    memcpy(kept, places, sizeof kept);
    for (int i = 0; i < MODELS; i++) /* the wall and what's on it stay */
        if (i > 6 && i != 0x0A)
            o[SHOWN + i] = 0;
    for (int i = 0; i < PICK_SIZES; i++)
        stretch = pick_place(i, places);
    for (int i = 0; i < 8; i++)
        blank_methods[i] = (void *)blank_draw;
    blank[0] = blank_methods;
    back = (void **)(o + MODEL_POINTERS + MODEL_BACK * 4); /* the page itself puts its Back button among them, */
    frame = (void **)(o + MODEL_POINTERS + MODEL_FRAME * 4);      /* a frame round the design */
    back_was = *back;
    question = (void **)(o + QUESTION_POINTERS); /* and "OK" and "Cancel" */
    memcpy(question_was, question, sizeof question_was);
    for (int i = 0; i < QUESTIONS; i++)
        question[i] = blank;
    text_was = *text;
    frame_was = *frame;
    *back = *frame = blank;
    *text = NULL;
    d3d_own_flat(stretch);
    game(self, edx, pass);
    d3d_own_flat(0);
    *text = text_was;
    *back = back_was;
    *frame = frame_was;
    memcpy(question, question_was, sizeof question_was);
    memcpy(places, kept, sizeof kept);
    memcpy(o + SHOWN, shown, MODELS);
    if (there)
        menu_garage_pick(&p);
    if (AT(self, 0x44) == failed)
        menu_message(MESSAGE_NO_GRAFFITI, -1);
    lost_pad(o);
}

static void __fastcall pick_draw(void *self, void *edx, int pass)
{
    if (pass == 4)
        wall_draw(self, edx, pass, g_pick, pick_page, PICK_FAILED);
    else
        g_pick(self, edx, pass);
}

static void __fastcall edit_draw(void *self, void *edx, int pass)
{
    if (pass == 9)
        wall_draw(self, edx, pass, g_edit, edit_page, EDIT_FAILED);
    else
        g_edit(self, edx, pass);
}

/* ---------------------------------------------------------------- creating graffiti */

/* The canvas, the wall behind it and the cursor stay the game's. Its tools, buttons and keyboard are models: empty ones
 * stand in for them while it draws. Its palette is drawn with one of its own objects: one that won't start stands in. */
#define PALETTE_OBJECT GA(0x25F990u)
#define PALETTE GA(0x22E950u)      /* 16 x 8 colours */
#define KEY_PLACES GA(0x22CFB8u)   /* the keyboard: page, row, column to a key */
#define KEY_CODES GA(0x22D31Cu)    /* a key's code, 4 numbers apart, for each page */
enum { TOOL_MODELS = 0x2498, TOOL_COUNT = 128, KEY_MODELS = 0x28DC, KEY_COUNT = 0x46 };
enum { ED_SIZE = 1, ED_TOOLS = 2, ED_USING = 3, ED_LEAVE = 4, ED_LEAVING = 5 }; /* its state, at +0x44 */
enum { MODE_TOOLS = 2, MODE_LETTERS = 3, MODE_SAVE = 4 };                       /* the graffiti object's, at +0x1C8 */
enum { USE_ERASE_ALL = 4, USE_SAVE = 6, USE_LEAVE = 7, USE_KEYBOARD = 8 };

static int __stdcall fx_begin(void *self, int a, int b) { (void)self, (void)a, (void)b; return 0; }
static int __stdcall fx_end(void *self, int a) { (void)self, (void)a; return 0; }
static int __stdcall palette_begin(void *self) { (void)self; return -1; }

static int tool_kept(int i) /* the eraser, can and stamp over the canvas, and what marks the chosen letter */
{
    return (i >= 0x13 && i <= 0x15) || i == 0x3E || i == 0x3F || (i >= 0x58 && i <= 0x5C);
}

static int scenery_kept(int i) { return i <= 6 || i == 0x0A || (i >= 0x7C && i <= 0x80); } /* the last: the sizes on the walls */

/* A slot's letter as a place in the game's sheet of them. */
static int letter_place(const unsigned char *slot)
{
    const int code = *(const int *)slot, mark = slot[4];
    if (code < 0 || code > 0x83)
        return -1;
    if (code >= 0x5E)
        return code + 0x3B;
    if (mark == 1)
        return code + 0x38;
    if (mark == 2 && code >= 0x3D && code <= 0x41)
        return code - 0x3D + 0x94;
    return code == 0x5D ? 0x5B : code;
}

static int in_range(int v, int low, int high) { return v < low ? low : v > high ? high : v; }

static void editor_page(const unsigned char *self, const unsigned char *o, EditorPage *p)
{
    const int state = AT(self, 0x44), mode = AT(o, 0x1C8), using = AT(o, 0x1CC), step = AT(o, 0x1D4);
    const unsigned char *slots = o + 0xDA8;
    memset(p, 0, sizeof *p);
    p->size = in_range(AT(self, 0x48), 0, PICK_SIZES - 1);
    p->old = *(const short *)(o + 0x90C) != 0;
    if (state == ED_SIZE || state == ED_LEAVING || state == 0) {
        p->sizes = 1;
        p->in = step == 5 ? FAT(o, 0x4158) : state && (step == 0 || step == 2) ? 1.0f : 0.0f;
        return;
    }
    p->tool = mode == MODE_LETTERS ? EDIT_TOOLS + in_range(AT(self, 0x50), 0, EDIT_LETTER_TOOLS - 1) : in_range(AT(self, 0x50), 0, EDIT_TOOLS - 1);
    p->in_use = state == ED_USING && using != USE_LEAVE;
    if (state == ED_LEAVE || (state == ED_USING && using == USE_LEAVE))
        p->asked = 1, p->no = AT(o, 0x1130);
    else if (state == ED_USING && using == USE_ERASE_ALL)
        p->asked = 2, p->no = AT(o, 0x1134);
    else if (state == ED_USING && using == USE_SAVE)
        p->asked = 3, p->no = AT(o, 0x1138);
    p->written = AT(self, 0x12C);
    p->palette = (const unsigned char *)(UINT_PTR)PALETTE;
    p->colour_x = in_range((int)FAT(o, 0xB9C), 0, 15);
    p->colour_y = in_range((int)FAT(o, 0xBA0), 0, 7);
    p->colour = 0xFF000000u | (DWORD)(AT(o, 0xB68) & 0xFF) << 16 | (DWORD)(AT(o, 0xB6C) & 0xFF) << 8 | (DWORD)(AT(o, 0xB70) & 0xFF);
    p->nib = in_range(AT(o, 0xBC0), 0, 4);
    p->stamp = in_range(AT(o, 0xBC4), 0, 63);
    p->zoom = in_range(AT(o, 0xB74), 0, 2);
    p->view = AT(o, 0x1084);
    for (int i = 0; i < EDIT_SLOTS; i++)
        p->letter[i] = letter_place(slots + i * 0x30);
    p->chosen = p->in_use && mode == MODE_LETTERS && using > USE_KEYBOARD ? in_range(AT(o, 0xDA4), -2, EDIT_SLOTS - 1) : 0;
    p->font = p->chosen >= 0 ? *(const unsigned short *)(slots + p->chosen * 0x30 + 6) : *(const unsigned short *)(o + (p->chosen == -2 ? 0x111A : 0x111C));
    p->design = *(const unsigned short *)(p->chosen >= 0 ? slots + p->chosen * 0x30 + 8 : o + 0x111E);
    if (p->in_use && mode == MODE_LETTERS && using == USE_KEYBOARD) {
        p->keyboard = in_range((int)(FAT(self, 0x88) * 1000), 1, 1000) / 1000.0f;
        p->slot = in_range(AT(o, 0x1108), 0, EDIT_SLOTS - 1);
        p->page = in_range(AT(o, 0x10EC), 0, 2);
        p->col = AT(o, 0x10F0);
        p->row = AT(o, 0x10F4);
        for (int r = 0; r < 4; r++)
            for (int c = 0; c < 18; c++)
                p->key[r][c] = ((const int *)(UINT_PTR)KEY_CODES)[p->page + 4 * ((const int *)(UINT_PTR)KEY_PLACES)[c + 18 * (r + 4 * p->page)]];
    }
}

/* The page where it's saved: the sheets of the player's own graffiti, as when picking one. */
static int save_page(const unsigned char *self, const unsigned char *o, PickPage *p)
{
    const int step = AT(o, 0x214), size = AT(self, 0x84);
    memset(p, 0, sizeof *p);
    p->page = PICK_SIZES;
    p->x = AT(o, 0xB48);
    p->y = AT(o, 0xB4C);
    p->sheet = AT(o, 0xB40);
    p->sheets = OWN_SHEETS;
    p->in_use = p->shown = -1;
    if (step == -1 || step == 13 || p->sheet < 0 || p->sheet >= OWN_SHEETS || p->y < 0 || p->y > 3) /* on its way */
        return 0;
    p->choosing = step == 1 ? 2 : 1;
    p->no = AT(o, 0x1138) != 0;
    p->saving = step == 6 ? SAVE_BUSY : step == 7 || step == 8 ? SAVE_CANT_LOAD : step == 9 ? SAVE_FULL : SAVE_CHOOSING;
    for (int i = 0; i < 28; i++) {
        p->have[i] = o[OWN_THERE + p->sheet * 28 + i] != 0;
        p->tag[i] = o[OWN_SIZE + p->sheet * 28 + i];
    }
    if ((step == 1 || step == 10 || step == 11) && size >= 0 && size < PICK_SIZES) { /* what's there already */
        p->shown = size;
        p->drawn = 1;
        p->shown_name = "Your own graffiti";
    }
    return 1;
}

static void __fastcall editor_draw(void *self, void *edx, int pass)
{
    static void *fx_methods[16], *fx[2], *palette_methods[16], *palette[2], *blank_methods[8], *blank[64];
    unsigned char *objects = *(unsigned char **)(UINT_PTR)GAME_OBJECTS, *o = objects ? *(unsigned char **)(objects + 0x98 + OBJ_GRAFFITI * 4) : NULL;
    void **text = (void **)(objects + 0x98 + OBJ_TEXT * 4), **tools, **keys, **models, **pal = (void **)(UINT_PTR)PALETTE_OBJECT, *text_was, *pal_was;
    void *kept[TOOL_COUNT + KEY_COUNT + MODELS];
    float *places = (float *)(UINT_PTR)GRAFFITI_PLACES, places_were[PICK_SIZES * 3], stretch = 0;
    const int saving = o && AT(self, 0x44) == ED_USING && AT(o, 0x1C8) == MODE_SAVE;
    if (pass != 9 || !ours(0) || !o || !menu_editor_ready() || (saving && !menu_pick_ready())) {
        g_editor(self, edx, pass);
        return;
    }
    fx_methods[0x30 / 4] = fx_methods[0x38 / 4] = (void *)fx_begin;
    fx_methods[0x34 / 4] = (void *)fx_end;
    fx[0] = fx_methods;
    palette_methods[0x0C / 4] = (void *)palette_begin;
    palette_methods[0x28 / 4] = (void *)fx_end;
    palette[0] = palette_methods;
    for (int i = 0; i < 8; i++)
        blank_methods[i] = (void *)blank_draw;
    blank[0] = blank_methods;
    blank[1] = fx;
    blank[3] = NULL; /* no materials */
    tools = (void **)(o + TOOL_MODELS), keys = (void **)(o + KEY_MODELS), models = (void **)(o + MODEL_POINTERS);
    memcpy(kept, tools, TOOL_COUNT * sizeof *kept);
    memcpy(kept + TOOL_COUNT, keys, KEY_COUNT * sizeof *kept);
    memcpy(kept + TOOL_COUNT + KEY_COUNT, models, MODELS * sizeof *kept);
    for (int i = 0; i < TOOL_COUNT; i++)
        if (!tool_kept(i))
            tools[i] = blank;
    for (int i = 0; i < KEY_COUNT; i++)
        keys[i] = blank;
    for (int i = 0; i < MODELS; i++)
        if (!scenery_kept(i))
            models[i] = blank;
    if (saving) {
        memcpy(places_were, places, sizeof places_were);
        for (int i = 0; i < PICK_SIZES; i++)
            stretch = pick_place(i, places);
        d3d_own_flat(stretch);
    }
    text_was = *text;
    pal_was = *pal;
    *text = NULL;
    *pal = palette;
    g_editor(self, edx, pass);
    *pal = pal_was;
    *text = text_was;
    if (saving) {
        d3d_own_flat(0);
        memcpy(places, places_were, sizeof places_were);
    }
    memcpy(tools, kept, TOOL_COUNT * sizeof *kept);
    memcpy(keys, kept + TOOL_COUNT, KEY_COUNT * sizeof *kept);
    memcpy(models, kept + TOOL_COUNT + KEY_COUNT, MODELS * sizeof *kept);
    if (saving) {
        PickPage p;
        if (save_page(self, o, &p))
            menu_garage_pick(&p);
    }
    else {
        EditorPage p;
        editor_page(self, o, &p);
        menu_editor(&p);
        if (p.sizes && AT(o, 0x1D4) == 6) /* no room for one of this size */
            menu_message(MESSAGE_FULL, -1);
    }
    lost_pad(o);
}

void garagemenus_install(void)
{
    const struct { DWORD slot, method; void *ours, **game; } w[] = {
        {GA(0x1DD2F4u), GA(0x11CA40u), (void *)home_draw, (void **)&g_home},
        {GA(0x1DE5ECu), GA(0x120880u), (void *)system_draw, (void **)&g_system},
        {GA(0x1DD554u), GA(0x11D8E0u), (void *)options_draw, (void **)&g_options},
        {GA(0x1DE17Cu), GA(0x11E110u), (void *)practice_draw, (void **)&g_practice},
        {GA(0x1DE4C4u), GA(0x1201A0u), (void *)sound_draw, (void **)&g_sound},
        {GA(0x1DD41Cu), GA(0x11D120u), (void *)run_draw, (void **)&g_run},
        {GA(0x1DF81Cu), GA(0x1255A0u), (void *)pick_draw, (void **)&g_pick},
        {GA(0x1DE674u), GA(0x1228E0u), (void *)edit_draw, (void **)&g_edit},
        {GA(0x1DF85Cu), GA(0x127A50u), (void *)graffiti_draw, (void **)&g_graffiti},
        {GA(0x1DF8ACu), GA(0x12BC50u), (void *)editor_draw, (void **)&g_editor},
    };
    DWORD old;
    if (g_home)
        return;
    for (int i = 0; i < (int)(sizeof w / sizeof w[0]); i++)
        if (*(DWORD *)(UINT_PTR)w[i].slot != w[i].method) {
            log_printf("garagemenus: the Garage's menus aren't where expected; they stay as they are\n");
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
