/* Based on ReJet (https://github.com/Rossybergg/ReJet). HUD and menu designs by the ReJet project.
 * This code is GPL-3.0 with additional terms (LICENSE-ADDITIONAL-TERMS.md): keep this notice. ReJet's artwork,
 * and its designs recreated other than through this code, are not open source (ASSETS-LICENSE.md). */

/* ReJet's file screen and Now Loading (docs/SUBSYSTEMS.md, "The file screen and Now Loading"; drawn by ui/menu.c).
 *
 * The game still runs both: ReJet wraps their draw methods (vtable slots), reads what they are showing and draws that
 * instead. With Menus on Classic, or in the game's other languages, the game's own methods draw.
 *
 * Now Loading is one object (vtable 0x1CBCD0): on screen while +0x98 is 1, or behind one of the game's messages while
 * +0xA4 has bit 8; bit 2 there means a black screen instead.
 *
 * The file screen (number 0x12AF, vtable 0x1CBD20) has a child for each of its pages: where to save (unused with only a
 * hard disk; left as it is), the files, and the yes / no question. +0x98 is its state (2: choosing), +0xA4 whether it is
 * loading, +0xA8 the page; +0x33C the pages' choices, 0x10 bytes each; +0x340 the pages' rows, 0x20 bytes each; and
 * +0x678 the save file's header, whose three records (0x10 bytes from +0x1C) say what each file holds. The game's
 * message box (number 0x12B0, its text at +0xA0) says how the loading or saving goes: ReJet says that on the band. Its
 * other messages, a lost controller's too, go on a band over whatever is up; no room and a problem with the disc, which
 * ends the game, stay the game's.
 *
 * Its yes / no question (vtable 0x1D2420) has the words at +0x84 and at +0x64 where the answer is: 0 yes, 1 no. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>

#include "disc.h"
#include "kernel.h"
#include "settings.h"
#include "ui/gamemenus.h"
#include "ui/loadscreens.h"
#include "ui/menu.h"

#define GAME_OBJECTS GA(0x236580u) /* the game's objects by number, from +0x98 */
#define FILE_SCREEN 0x12AF
#define MESSAGE_BOX 0x12B0
#define MESSAGES GA(0x2019F4u) /* for each language, the save messages' texts */
#define LANGUAGE GA(0x258818u)
#define AT(p, off) (*(int *)((unsigned char *)(p) + (off)))

enum { PAGE_FILES = 1, PAGE_ASK = 2, STATE_CHOOSING = 2 };

typedef void(__fastcall *DrawFn)(void *self, void *edx_unused, int pass);
static DrawFn g_loading, g_loading_after, g_files, g_ask, g_message, g_question;
static int g_drawn; /* the files page on screen is ReJet's: the question and the messages are on it */

static int ours(void) /* our lettering is English */
{
    return g_settings.title_menu && AT(LANGUAGE, 0) == 1;
}

static void *object(int number)
{
    unsigned char *all = *(unsigned char **)(UINT_PTR)GAME_OBJECTS;
    return all ? *(void **)(all + 0x98 + number * 4) : NULL;
}

static void __fastcall loading_draw(void *self, void *edx, int pass)
{
    if (AT(self, 0x98) == 1 && !(AT(self, 0xA4) & 2) && ours() && menu_loading_draw())
        return;
    g_loading(self, edx, pass);
}

static int message_kind(const void *box);

/* Loading is over but a message is still up (graffiti that's gone, for one), and what comes next already runs behind it.
 * The game's picture is far behind both; ReJet's covers all that was drawn before it, so it makes way for the player
 * select, and the message goes on top of it again. */
static void __fastcall loading_after_draw(void *self, void *edx, int pass)
{
    if ((AT(self, 0xA4) & 8) && !(AT(self, 0xA4) & 2) && ours()) {
        const void *box = object(MESSAGE_BOX);
        if (gamemenus_select_shown())
            return;
        if (menu_loading_draw()) {
            const int kind = box ? message_kind(box) : -1;
            if (kind >= 0)
                menu_message(kind, AT(box, 0x9C));
            return;
        }
    }
    g_loading_after(self, edx, pass);
}

/* Which of the messages ReJet says itself the game's box holds: FILES_*. */
static int read_message(void)
{
    static const struct { int text, is; } known[] = {{0, FILES_LOADING}, {8, FILES_LOADED}, {5, FILES_SAVING}, {9, FILES_SAVED}};
    const void *box = object(MESSAGE_BOX);
    const char *says = box ? *(const char *const *)((const unsigned char *)box + 0xA0) : NULL;
    const char *const *texts = ((const char *const *const *)(UINT_PTR)MESSAGES)[AT(LANGUAGE, 0)];
    for (int i = 0; says && i < 4; i++)
        if (!strcmp(says, texts[known[i].text]))
            return known[i].is;
    return FILES_QUIET;
}

/* What the file screen shows; 0 if it isn't there. */
static int read_files(FileScreen *f)
{
    void *o = object(FILE_SCREEN);
    const int *pages = o ? *(int **)((unsigned char *)o + 0x33C) : NULL;
    const int *rows = o ? *(int **)((unsigned char *)o + 0x344) : NULL, *saves = o ? *(int **)((unsigned char *)o + 0x678) : NULL;
    if (!pages || !rows)
        return 0;
    f->saving = AT(o, 0xA4) != 1;
    f->asking = AT(o, 0xA8) == PAGE_ASK;
    f->busy = AT(o, 0x98) != STATE_CHOOSING;
    f->message = read_message();
    f->sel = pages[PAGE_FILES * 4 + 2];
    f->yes = pages[PAGE_ASK * 4 + 2] == 0;
    if (f->sel < 0 || f->sel > 2)
        return 0;
    for (int i = 0; i < 3; i++) {
        const int *r = saves ? saves + 7 + 4 * i : NULL;
        f->file[i].can_pick = rows[8 * i + 2] != 0;
        f->file[i].used = r && r[0];
        f->file[i].chapter = r ? r[1] : 0;
        f->file[i].seconds = r ? (unsigned)r[2] : 0;
    }
    return 1;
}

static void __fastcall files_draw(void *self, void *edx, int pass)
{
    FileScreen f;
    if (pass == 0 || pass == 8)
        g_drawn = ours() && read_files(&f) && menu_files_draw(&f);
    if ((pass == 0 || pass == 8) && g_drawn) {
        *(float *)((unsigned char *)self + 0x10) = 1.0f; /* as the game's method leaves it */
        return;
    }
    g_files(self, edx, pass);
}

static void __fastcall ask_draw(void *self, void *edx, int pass)
{
    if ((pass == 0 || pass == 8) && g_drawn && ours()) {
        *(float *)((unsigned char *)self + 0x10) = 1.0f;
        return;
    }
    g_ask(self, edx, pass);
}

/* What the game's message box says, MESSAGE_..., or -1 for one that stays the game's. */
static int message_kind(const void *box)
{
    static const struct { int text, is; } known[] = {{1, MESSAGE_CANT_LOAD}, {5, MESSAGE_SAVING}, {6, MESSAGE_CANT_SAVE}, {7, MESSAGE_CANT_SAVE},
        {8, MESSAGE_LOADED}, {9, MESSAGE_SAVED}, {12, MESSAGE_LOST}, {14, MESSAGE_NO_GRAFFITI}};
    const char *says = *(const char *const *)((const unsigned char *)box + 0xA0);
    const char *const *texts = ((const char *const *const *)(UINT_PTR)MESSAGES)[AT(LANGUAGE, 0)];
    if (GA(0x6F4D0u) == 0x6F4D0u && AT(box, 0xC8) == 2) /* a controller lost while another message is up; only the PAL disc's has this */
        return MESSAGE_LOST;
    if (!says || (AT(box, 0x98) & 0x400000)) /* the game ends itself as it draws this one */
        return -1;
    for (int i = 0; i < (int)(sizeof known / sizeof known[0]); i++)
        if (!strcmp(says, texts[known[i].text]))
            return known[i].is;
    if (!strncmp(says, texts[10], strcspn(texts[10], "%"))) /* "... to the controller port 1.", and what to press */
        return strstr(says, "START") ? MESSAGE_LOST_START : MESSAGE_LOST;
    return -1;
}

static void __fastcall message_draw(void *self, void *edx, int pass)
{
    FileScreen f;
    const void *screen = g_drawn && ours() ? object(FILE_SCREEN) : NULL;
    if (screen && AT(screen, 0x670) && read_files(&f) && f.message) /* on the band instead: the files page is up */
        return;
    if (pass == 0x13 && ours()) {
        const int kind = message_kind(self);
        if (kind >= 0 && menu_message(kind, AT(self, 0x9C)))
            return;
    }
    g_message(self, edx, pass);
}

static void __fastcall question_draw(void *self, void *edx, int pass)
{
    const int *answer = *(const int *const *)((const unsigned char *)self + 0x64);
    if ((pass == 0 || pass == 8) && answer && ours() && menu_question(*(const char *const *)((const unsigned char *)self + 0x84), *answer != 0))
        return;
    g_question(self, edx, pass);
}

static void wrap(DWORD at, DrawFn ours_, DrawFn *game)
{
    void **slot = (void **)(UINT_PTR)at;
    DWORD old;
    *game = (DrawFn)*slot;
    VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &old);
    *slot = (void *)ours_;
    VirtualProtect(slot, sizeof *slot, old, &old);
}

void loadscreens_install(void)
{
    const struct { DWORD slot, method; DrawFn ours; DrawFn *game; } w[] = {
        {GA(0x1CBCDCu), GA(0x66D10u), loading_draw, &g_loading},             /* vtable 0x1CBCD0, slot 3 */
        {GA(0x1CBD0Cu), GA(0x66E20u), loading_after_draw, &g_loading_after}, /* and slot 15 */
        {GA(0x1DE1BCu), GA(0x11E6E0u), files_draw, &g_files},                /* vtable 0x1DE1B0, slot 3 */
        {GA(0x1DE404u), GA(0x11F4C0u), ask_draw, &g_ask},                    /* vtable 0x1DE3F8, slot 3 */
        {GA(0x1CDC44u), GA(0x6F4D0u), message_draw, &g_message},             /* vtable 0x1CDC38, slot 3 */
        {GA(0x1D242Cu), GA(0xFA480u), question_draw, &g_question},           /* vtable 0x1D2420, slot 3 */
    };
    if (g_loading)
        return;
    for (int i = 0; i < (int)(sizeof w / sizeof w[0]); i++)
        if (*(DWORD *)(UINT_PTR)w[i].slot != w[i].method) {
            log_printf("loadscreens: the game's screens aren't where expected; they stay as they are\n");
            return;
        }
    for (int i = 0; i < (int)(sizeof w / sizeof w[0]); i++)
        wrap(w[i].slot, w[i].ours, w[i].game);
}
