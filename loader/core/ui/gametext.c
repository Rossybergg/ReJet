/* JSRF prints its 2D text through two cdecl functions, 0x3DD60 and 0x3DDA0 (x, y, depth?, colour,
 * scale x, scale y, string): each fetches the font object (manager 0x236580, slot 0x1166) and hands
 * the call to its thiscall printer, 0x3D900 or 0x3D9A0 (the second on the overlay layer). Strings are
 * bytes: ASCII, two-byte Shift-JIS for Japanese, with $-markup ($n new line, $cN colour).
 * REJET_TEXTLOG=1 puts replacements in that do the same and log each string with the code that printed it
 * (research: which call shows what). Off, the game's own functions run untouched. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <intrin.h>
#include <string.h>

#include "env.h"
#include "kernel.h"
#include "ui/gametext.h"
#include "disc.h"

#define FONT_SLOT 0x1166

typedef void(__fastcall *FontPrint)(void *font, void *edx_unused, DWORD x, DWORD y, DWORD z, DWORD colour,
                                    DWORD sx, DWORD sy, const char *text);

static void *font_object(void)
{
    const unsigned char *manager = *(const unsigned char *const *)(UINT_PTR)GA(0x236580);
    return manager ? *(void *const *)(manager + 0x98 + FONT_SLOT * 4) : NULL;
}

static volatile LONG g_text_on, g_text_installed;

/* Each (caller, string) once: 1024 slots of their hashes, then nothing more is logged. */
static void note(void *caller, DWORD x, DWORD y, DWORD colour, DWORD sx, const char *text)
{
    static unsigned seen[1024], used;
    unsigned h = 2166136261u ^ (unsigned)(UINT_PTR)caller, slot;
    float fx, fy, fs;
    if (!g_text_on || !text || used >= 1024)
        return;
    for (const unsigned char *p = (const unsigned char *)text; *p; p++)
        h = (h ^ *p) * 16777619u;
    h |= 1;
    for (slot = h % 1024; seen[slot]; slot = (slot + 1) % 1024)
        if (seen[slot] == h)
            return;
    seen[slot] = h;
    used++;
    memcpy(&fx, &x, 4);
    memcpy(&fy, &y, 4);
    memcpy(&fs, &sx, 4);
    log_printf("text: %p at %.0f,%.0f scale %.2f colour %08lX: %.120s\n", caller, fx, fy, fs, colour, text);
}

static void print_via(UINT_PTR printer, void *caller, DWORD x, DWORD y, DWORD z, DWORD colour, DWORD sx, DWORD sy,
                      const char *text)
{
    void *font = font_object();
    note(caller, x, y, colour, sx, text);
    if (font)
        ((FontPrint)printer)(font, NULL, x, y, z, colour, sx, sy, text);
}

static void game_print(DWORD x, DWORD y, DWORD z, DWORD colour, DWORD sx, DWORD sy, const char *text)
{
    print_via(GA(0x3D900), _ReturnAddress(), x, y, z, colour, sx, sy, text);
}

static void game_print_overlay(DWORD x, DWORD y, DWORD z, DWORD colour, DWORD sx, DWORD sy, const char *text)
{
    print_via(GA(0x3D9A0), _ReturnAddress(), x, y, z, colour, sx, sy, text);
}

int gametext_wanted(void)
{
    return env_flag("REJET_TEXTLOG");
}

const HlePatch g_text_patches[] = {
    {PA(0x3DD60), (void *)game_print, "game::print text"},
    {PA(0x3DDA0), (void *)game_print_overlay, "game::print text (overlay)"},
};
const unsigned g_text_patch_count = sizeof g_text_patches / sizeof g_text_patches[0];

int gametext_set_logging(int on, unsigned (*patch)(const HlePatch *, unsigned))
{
    int n = 0;
    if (on && !InterlockedExchange(&g_text_installed, 1)) { /* the printers stay ours from then on, logging or not */
        if (patch)
            n = (int)patch(g_text_patches, g_text_patch_count);
        else {
            hle_patch_live(g_text_patches, g_text_patch_count);
            n = (int)g_text_patch_count;
        }
    }
    InterlockedExchange(&g_text_on, on ? 1 : 0);
    return n;
}

int gametext_logging(void) { return g_text_on != 0; }
