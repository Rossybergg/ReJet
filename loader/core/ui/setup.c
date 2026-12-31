/* Based on ReJet (https://github.com/Rossybergg/ReJet). HUD and menu designs by the ReJet project.
 * This code is GPL-3.0 with additional terms (LICENSE-ADDITIONAL-TERMS.md): keep this notice. ReJet's artwork,
 * and its designs recreated other than through this code, are not open source (ASSETS-LICENSE.md). */

/* First-run setup (see setup.h): find the player's own game files before the game starts.
 *
 * ReJet runs the original Default.xbe from an extracted copy of the disc. On a first start
 * (no files found) this screen asks for the disc image or an extracted folder, checks that its
 * Default.xbe is a release ReJet supports (PAL or NTSC-U, by SHA-1: hle_xbe_supported), and extracts an
 * image into %LOCALAPPDATA%\rejet\Game (beside the saves, shared by every ReJet version; portable: Game beside
 * ReJet.exe, datadir.h), with progress. The folder is remembered in
 * rejet.ini ([Game] Folder). The window is drawn in memory in the style of ReJet's menus (softdraw.h, and GDI for the
 * text: the game's Direct3D device doesn't exist yet); mouse, keyboard and controller all work.
 *
 * Disc images: XDVDFS ("MICROSOFT*XBOX*MEDIA" at sector 32 of the game partition), either a
 * trimmed XISO (partition at 0) or a full image (partition at 0x18300000 on XGD1 discs like
 * JSRF; XGD2/3 offsets are accepted too). Directory tables are binary trees of entries:
 * left, right (in dwords), start sector, size, attributes (0x10 = directory), name. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commdlg.h>
#include <math.h>
#include <shlobj.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "datadir.h"
#include "hle.h"
#include "kernel.h"
#include "input/pads.h"
#include "iso.h"
#include "kernel.h"
#include "settings.h"
#include "ui/fonts.h"
#include "ui/letters.gen.h"
#include "ui/menu.h"
#include "ui/setup.h"
#include "ui/softdraw.h"
#include "ui/tape.h"
#include "version.gen.h"

#define SECTOR ISO_SECTOR

/* ------------------------------------------------------------------ checks */

static unsigned char *read_whole(const WCHAR *path, DWORD *size)
{
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    unsigned char *buf = NULL;
    DWORD got = 0;
    *size = 0;
    if (f == INVALID_HANDLE_VALUE)
        return NULL;
    *size = GetFileSize(f, NULL);
    if (*size && *size < (64u << 20) && (buf = (unsigned char *)malloc(*size)) != NULL &&
        (!ReadFile(f, buf, *size, &got, NULL) || got != *size)) {
        free(buf);
        buf = NULL;
    }
    CloseHandle(f);
    return buf;
}

void setup_shared_folder(WCHAR *folder, unsigned cap)
{
    if (GetEnvironmentVariableW(L"REJET_GAMEDIR", folder, cap) && folder[0]) /* tests: a fresh folder */
        return;
    if (datadir_portable()) /* beside ReJet.exe, so it moves with the rest: `data`'s neighbour */
        swprintf(folder, cap, L"%.*ls\\Game", (int)(wcsrchr(datadir(), L'\\') - datadir()), datadir());
    else
        swprintf(folder, cap, L"%ls\\Game", datadir());
}

int setup_folder_ok(const WCHAR *folder)
{
    WCHAR path[MAX_PATH];
    DWORD size;
    unsigned char *xbe;
    int ok;
    if (!folder || !folder[0])
        return 0;
    swprintf(path, MAX_PATH, L"%s\\default.xbe", folder);
    if (!(xbe = read_whole(path, &size)))
        return 0;
    ok = hle_xbe_supported(xbe, size);
    free(xbe);
    return ok;
}

/* ------------------------------------------------------------------ the window */

enum { ST_WELCOME, ST_WORKING, ST_ERROR, ST_DONE };

static HWND g_wnd;
static int g_state, g_sel;
static WCHAR g_message[512];
static WCHAR g_target[MAX_PATH]; /* where an image is extracted: setup_shared_folder() */
static WCHAR g_result[MAX_PATH]; /* the folder to run from */
static volatile LONG g_cancel;
static volatile LONGLONG g_done_bytes, g_total_bytes;
static WCHAR g_current[260];
static CRITICAL_SECTION g_lock;
static HANDLE g_worker;
static UINT g_dpi = 96;

static int S(int v) { return MulDiv(v, (int)g_dpi, 96); }

static const WCHAR *const WELCOME_BUTTONS[] = {L"Choose disc image (.iso)", L"Choose game folder", L"Quit"};

static void fail(const WCHAR *msg)
{
    EnterCriticalSection(&g_lock);
    wcsncpy_s(g_message, 512, msg, _TRUNCATE);
    LeaveCriticalSection(&g_lock);
    g_state = ST_ERROR;
    g_sel = 0;
}

static DWORD WINAPI extract_thread(void *arg)
{
    Iso *iso = (Iso *)arg;
    static BYTE buf[1 << 20];
    const IsoFile *xbe = iso_find(iso, L"default.xbe");
    ULARGE_INTEGER free_bytes = {0};
    int ok = 1;

    /* the right disc? */
    if (!xbe || xbe->size > (64u << 20)) {
        fail(L"We couldn't find the game in that file. Make sure it's a Jet Set Radio Future Xbox disc image.");
        ok = 0;
    }
    else {
        unsigned char *data = (unsigned char *)malloc(xbe->size);
        if (!data || !iso_read(iso, iso->base + xbe->sector * SECTOR, data, xbe->size) ||
            !hle_xbe_supported(data, xbe->size)) {
            fail(L"That's not a version ReJet supports yet. ReJet supports the European (PAL) and North American "
                 L"(NTSC-U) Xbox releases of Jet Set Radio Future.");
            ok = 0;
        }
        free(data);
    }
    if (ok) { /* first: on a fresh PC neither %LOCALAPPDATA%\rejet nor Game exists, and the space check
                 below can't measure a folder that doesn't exist (0.5.0 said "not enough space") */
        WCHAR parent[MAX_PATH], *slash;
        wcscpy_s(parent, MAX_PATH, g_target);
        if ((slash = wcsrchr(parent, L'\\')) != NULL) {
            *slash = 0;
            CreateDirectoryW(parent, NULL);
        }
        CreateDirectoryW(g_target, NULL);
    }
    if (ok && !GetDiskFreeSpaceExW(g_target, &free_bytes, NULL, NULL)) {
        log_printf("setup: couldn't measure free space at %ls (error %lu); extracting anyway\n", g_target,
                   GetLastError());
        free_bytes.QuadPart = ~0ull; /* a full disk still fails clearly while writing */
    }
    if (ok && free_bytes.QuadPart < iso->total + (64ull << 20)) {
        WCHAR msg[256];
        swprintf(msg, 256, L"There isn't enough free space. The game needs about %.1f GB on %ls.",
                 (double)iso->total / (1 << 30), datadir_portable() ? L"the drive ReJet is on"
                                                                    : L"your Windows drive "
                                                                      L"(it goes in %LOCALAPPDATA%\\rejet\\Game)");
        fail(msg);
        ok = 0;
    }
    g_total_bytes = (LONGLONG)iso->total;
    g_done_bytes = 0;
    for (unsigned i = 0; ok && i < iso->n && !g_cancel; i++) {
        const IsoFile *e = &iso->files[i];
        WCHAR out[MAX_PATH];
        swprintf(out, MAX_PATH, L"%s\\%s", g_target, e->path);
        if (e->dir) {
            CreateDirectoryW(out, NULL);
            continue;
        }
        EnterCriticalSection(&g_lock);
        wcsncpy_s(g_current, 260, e->path, _TRUNCATE);
        LeaveCriticalSection(&g_lock);
        {
            HANDLE f = CreateFileW(out, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
            unsigned long long at = iso->base + e->sector * SECTOR;
            DWORD left = e->size;
            if (f == INVALID_HANDLE_VALUE) {
                WCHAR msg[512];
                swprintf(msg, 512,
                         L"ReJet couldn't save the game files (Windows error %lu). Check there's about 2.5 GB "
                         L"free on %ls, or choose a folder you've already extracted the game to.",
                         GetLastError(), datadir_portable() ? L"the drive ReJet is on" : L"drive C:");
                fail(msg);
                ok = 0;
                break;
            }
            while (left && !g_cancel) {
                DWORD n = left < sizeof buf ? left : (DWORD)sizeof buf, wrote = 0;
                if (!iso_read(iso, at, buf, n) || !WriteFile(f, buf, n, &wrote, NULL) || wrote != n) {
                    fail(L"Something went wrong while copying the game files. The disc image may be incomplete or damaged.");
                    ok = 0;
                    break;
                }
                at += n;
                left -= n;
                InterlockedExchangeAdd64(&g_done_bytes, n);
            }
            CloseHandle(f);
        }
    }
    if (ok && g_cancel) {
        g_state = ST_WELCOME;
        g_sel = 0;
    }
    else if (ok) {
        wcscpy_s(g_result, MAX_PATH, g_target);
        settings_set_game_folder(g_target);
        log_printf("setup: extracted %u files (%.1f MB)\n", iso->n, (double)iso->total / (1 << 20));
        g_state = ST_DONE;
    }
    iso_close(iso);
    free(iso);
    return 0;
}

static void choose_image(void)
{
    WCHAR path[MAX_PATH] = L"";
    OPENFILENAMEW ofn;
    Iso *iso;
    memset(&ofn, 0, sizeof ofn);
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = g_wnd;
    ofn.lpstrFilter = L"Xbox disc images (*.iso;*.xiso)\0*.iso;*.xiso\0All files\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrTitle = L"Your Jet Set Radio Future disc image";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetEnvironmentVariableW(L"REJET_SETUP_IMAGE", path, MAX_PATH) && /* tests: skip the dialog */
        !GetOpenFileNameW(&ofn))
        return;
    iso = (Iso *)calloc(1, sizeof *iso);
    if (!iso || !iso_open(iso, path)) {
        if (iso) {
            iso_close(iso);
            free(iso);
        }
        fail(L"That file doesn't look like an Xbox disc image. Choose your Jet Set Radio Future .iso file.");
        return;
    }
    log_printf("setup: image with %u entries, %.1f MB\n", iso->n, (double)iso->total / (1 << 20));
    g_cancel = 0;
    g_state = ST_WORKING;
    g_worker = CreateThread(NULL, 0, extract_thread, iso, 0, NULL);
}

static void choose_folder(void)
{
    BROWSEINFOW bi;
    WCHAR name[MAX_PATH], path[MAX_PATH];
    PIDLIST_ABSOLUTE pidl;
    memset(&bi, 0, sizeof bi);
    bi.hwndOwner = g_wnd;
    bi.pszDisplayName = name;
    bi.lpszTitle = L"The folder with Jet Set Radio Future's default.xbe";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    if (!(pidl = SHBrowseForFolderW(&bi)))
        return;
    if (SHGetPathFromIDListW(pidl, path)) {
        if (setup_folder_ok(path)) {
            wcscpy_s(g_result, MAX_PATH, path);
            settings_set_game_folder(path);
            g_state = ST_DONE;
        }
        else
            fail(L"We couldn't find a supported version of the game in that folder. ReJet needs the "
                 L"European (PAL) or North American (NTSC-U) Xbox release of Jet Set Radio Future.");
    }
    CoTaskMemFree(pidl);
}

static void activate(void)
{
    if (g_state == ST_WELCOME) {
        if (g_sel == 0)
            choose_image();
        else if (g_sel == 1)
            choose_folder();
        else
            PostMessageW(g_wnd, WM_CLOSE, 0, 0);
    }
    else if (g_state == ST_WORKING)
        InterlockedExchange(&g_cancel, 1);
    else if (g_state == ST_ERROR) {
        g_state = ST_WELCOME;
        g_sel = 0;
    }
    InvalidateRect(g_wnd, NULL, FALSE);
}

static int button_count(void)
{
    return g_state == ST_WELCOME ? 3 : 1;
}

static RECT button_rect(RECT c, int i)
{
    RECT r;
    r.left = S(50);
    r.right = c.right - S(50);
    r.top = S(g_state == ST_WELCOME ? 285 + i * 63 : g_state == ST_WORKING ? 438 : 375);
    r.bottom = r.top + S(46);
    return r;
}

/* ---- drawing: the shapes and pictures first (softdraw), then the text over them (GDI) */

#define G_FIELD 0xFFC21Au
#define G_LOW 0xF5A60Eu
#define G_ORANGE 0xF0960Au
#define G_SHADE 0xD67A0Au
#define G_INK 0x111111u
#define G_WHITE 0xFFFFFFu
#define G_GLOW 0x00E5FFu
#define G_HEAD_H 28 /* the heading's letters */

static COLORREF gdi(DWORD rgb) { return RGB(rgb >> 16 & 0xFF, rgb >> 8 & 0xFF, rgb & 0xFF); }

/* Barlow, embedded, as the in-game menu (ui/fonts.c). Returns how tall the text is. */
static int text_at(HDC dc, const WCHAR *s, RECT r, int size, int bold, DWORD c, UINT fmt)
{
    HFONT f;
    HGDIOBJ old;
    int h;
    fonts_load();
    f = CreateFontW(-S(size), 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                    CLEARTYPE_QUALITY, DEFAULT_PITCH, bold ? FONT_FACE_TITLE : FONT_FACE_TEXT);
    old = SelectObject(dc, f);
    SetTextColor(dc, gdi(c));
    SetBkMode(dc, TRANSPARENT);
    h = DrawTextW(dc, s, -1, &r, fmt | DT_NOPREFIX);
    SelectObject(dc, old);
    DeleteObject(f);
    return h;
}

/* What the screen is about, in the menus' lettering on a black strip leaning in from the right. */
static void draw_heading(const SoftCanvas *to, const char *words)
{
    enum { N = sizeof LETTERS / sizeof LETTERS[0] };
    static const WCHAR *const names[3] = {L"TITLE_LETTERS_1", L"TITLE_LETTERS_2", L"TITLE_LETTERS_3"};
    static DWORD *strip[3];
    static UINT sw[3], sh[3];
    const float k = (float)g_dpi / 96, h = G_HEAD_H * k, cy = 107 * k;
    float wide = -LETTER_GAP, x, box[8];
    int at[32], n = 0;
    for (const char *s = words; *s && n < 32; s++, n++) {
        for (at[n] = 0; at[n] < N && LETTERS[at[n]].c != *s;)
            at[n]++;
        wide += at[n] < N ? LETTERS[at[n]].w + LETTER_GAP : LETTER_SPACE;
    }
    x = (float)to->w - 37 * k - wide * h;
    box[0] = box[6] = x - 23 * k, box[2] = box[4] = (float)to->w + 100 * k;
    box[1] = box[3] = 84 * k, box[5] = box[7] = 130 * k;
    softdraw_turn(box, 4, 3, x, cy);
    softdraw_shape(to, box, 4, G_INK);
    for (int i = 0; i < n; i++) {
        float w;
        int p;
        if (at[i] == N) {
            x += LETTER_SPACE * h;
            continue;
        }
        p = LETTERS[at[i]].strip;
        w = LETTERS[at[i]].w * h;
        if (!strip[p])
            strip[p] = menu_picture(names[p], &sw[p], &sh[p]);
        softdraw_picture(to, strip[p], (int)sw[p], (int)sh[p], (float)LETTERS[at[i]].cell / LETTER_CELLS,
                         ((float)LETTERS[at[i]].cell + LETTERS[at[i]].w / LETTER_CELL) / LETTER_CELLS, x, cy - h / 2, w, h, 3,
                         (float)to->w - 37 * k - wide * h, cy, G_FIELD);
        x += w + LETTER_GAP * h;
    }
}

/* tape.h's points, placed at (x, y) and scaled by k. */
static void tape_shape(const SoftCanvas *to, const float *p, int n, float x, float y, float k, DWORD c)
{
    float q[2 * 24];
    for (int i = 0; i < 2 * n; i += 2)
        q[i] = x + p[i] * k, q[i + 1] = y + p[i + 1] * k;
    softdraw_shape(to, q, n, c);
}

/* Now Loading's cassette, its reels turning. */
static void draw_tape(const SoftCanvas *to, float x, float y, float k, float turn)
{
    tape_shape(to, TAPE_BODY, 8, x + 21 * k, y + 21 * k, k, G_SHADE);
    tape_shape(to, TAPE_BODY, 8, x, y, k, G_INK);
    tape_shape(to, TAPE_WINDOW, 8, x, y, k, G_SHADE);
    tape_shape(to, TAPE_THROUGH, 8, x, y, k, G_FIELD);
    tape_shape(to, TAPE_LABEL, 8, x, y, k, G_INK);
    tape_shape(to, TAPE_PLAY, 3, x, y, k, G_SHADE);
    for (int i = 0; i < 7; i++) {
        const float *h = TAPE_HOLE[i], *e = TAPE_EDGE[i];
        softdraw_disc(to, x + h[0] * k, y + h[1] * k, h[2] * k, G_SHADE);
        softdraw_line(to, x + e[0] * k, y + e[1] * k, x + e[2] * k, y + e[3] * k, e[4] * k, G_SHADE);
    }
    for (int r = 0; r < 2; r++) {
        const float cx = TAPE_REEL[r][0], cy = TAPE_REEL[r][1];
        float gear[2 * 24];
        for (int i = 0; i < 24; i++) {
            const float a = turn + 1.0471976f * (float)(i / 4) + TAPE_TOOTH_AT[i % 4];
            gear[2 * i] = cx + TAPE_TOOTH_REACH[i % 4] * cosf(a);
            gear[2 * i + 1] = cy + TAPE_TOOTH_REACH[i % 4] * sinf(a);
        }
        softdraw_disc(to, x + cx * k, y + cy * k, 73 * k, G_SHADE);
        softdraw_disc(to, x + cx * k, y + cy * k, 58 * k, G_INK);
        tape_shape(to, gear, 24, x, y, k, G_FIELD);
    }
}

/* What stays the same until the state or the choice changes. */
static void draw_still(const SoftCanvas *to, RECT c)
{
    const float k = (float)g_dpi / 96, w = (float)to->w, h = (float)to->h;
    const DWORD *logo;
    UINT lw, lh;
    softdraw_box(to, 0, 0, w, h, G_FIELD);
    softdraw_box(to, 0, (g_state == ST_WORKING ? 347 : 300) * k, w, h, G_LOW);
    if (menu_logo(&logo, &lw, &lh)) {
        const float wide = 213 * k, high = wide * (float)lh / (float)lw;
        softdraw_picture(to, logo, (int)lw, (int)lh, 0, 1, 47 * k, 107 * k - high / 2, wide, high, 0, 0, 0, G_INK);
    }
    draw_heading(to, g_state == ST_WELCOME ? "SETUP" : g_state == ST_WORKING ? "SETTING UP" : g_state == ST_ERROR ? "NOT QUITE" : "ALL SET");
    if (g_state == ST_WORKING)
        softdraw_box(to, 50 * k, 387 * k, w - 50 * k, 417 * k, G_INK);
    else if (g_state == ST_ERROR) {
        static DWORD *sign;
        static UINT sw, sh;
        if (!sign)
            sign = menu_picture(L"MENU_REPORT", &sw, &sh);
        softdraw_box(to, 50 * k, 187 * k, w - 50 * k, 337 * k, G_INK);
        softdraw_picture(to, sign, (int)sw, (int)sh, 0, 1, 74 * k, 226 * k, 72 * k, 72 * k, 0, 0, 0, G_FIELD);
    }
    for (int i = 0; i < button_count() && g_state != ST_DONE; i++) {
        const RECT b = button_rect(c, i);
        const float l = (float)b.left, u = (float)b.top, r = (float)b.right, d = (float)b.bottom;
        if (i == g_sel) {
            softdraw_box(to, l - 6 * k, u - 6 * k, r + 6 * k, d + 6 * k, G_GLOW);
            softdraw_box(to, l - 3.5f * k, u - 3.5f * k, r + 3.5f * k, d + 3.5f * k, G_INK);
        }
        softdraw_box(to, l, u, r, d, i == g_sel ? G_WHITE : G_INK);
    }
    softdraw_box(to, 0, h - 49 * k, w, h - 46 * k, G_FIELD);
    softdraw_box(to, 0, h - 46 * k, w, h, G_INK);
    for (int i = 0; i < 3; i++)
        softdraw_box(to, (21.3f + 5.7f * (float)i) * k, h - 30 * k, (24 + 5.7f * (float)i) * k, h - 16 * k, G_WHITE);
}

static void draw_shapes(const SoftCanvas *to, RECT c, double done)
{
    static const float bars[][2] = {{30, 43}, {93, 17}, {130, 12}, {162, 57}, {239, 10}, {460, 20}, {500, 50}, {570, 10}, {600, 67}, {687, 20}};
    static DWORD *still; /* kept, since it takes far longer than what moves */
    static int still_w, still_h, still_state, still_sel;
    const float k = (float)g_dpi / 96, t = (float)(GetTickCount64() % 6283185) / 1000;
    const size_t bytes = (size_t)to->w * to->h * sizeof(DWORD);
    const int state = g_state;
    if (still && still_w == to->w && still_h == to->h && still_state == state && still_sel == g_sel)
        memcpy(to->px, still, bytes);
    else {
        still_w = to->w, still_h = to->h, still_state = state, still_sel = g_sel;
        draw_still(to, c);
        free(still);
        if ((still = malloc(bytes)) != NULL)
            memcpy(still, to->px, bytes);
        if (g_state != state) /* the copy ended meanwhile: this one is mixed */
            still_state = -1;
    }
    for (int i = 0; i < 10; i++) /* the menus' bars, bouncing as there */
        softdraw_box(to, bars[i][0] * k, -1, (bars[i][0] + bars[i][1]) * k,
                     (i < 5 ? 47 : 33) * k * (0.72f + 0.28f * sinf(t * (1.6f + 0.25f * (float)i) + (float)i * 2.1f)), G_ORANGE);
    if (state == ST_WORKING) {
        const float x0 = 55 * k, x1 = (float)to->w - 55 * k, at = x0 + (x1 - x0) * (float)done;
        draw_tape(to, 247 * k, 122 * k, 0.253f * k, t * 2.2f);
        softdraw_box(to, x0, 392 * k, at, 412 * k, G_FIELD);
        softdraw_box(to, at > x0 + 3 * k ? at - 3 * k : x0, 392 * k, at, 412 * k, G_WHITE);
    }
}

/* The first sentence of a message is what happened; the rest is what to do about it. */
static int first_sentence(const WCHAR *msg)
{
    const WCHAR *end = wcsstr(msg, L". ");
    return end ? (int)(end - msg) + 1 : (int)wcslen(msg);
}

static void draw_words(HDC dc, RECT c, double done)
{
    WCHAR msg[512], cur[260], line[400];
    const PadLook look = pads_look();
    RECT r = {S(50), S(172), c.right - S(50), S(282)};
    EnterCriticalSection(&g_lock);
    wcscpy_s(msg, 512, g_message);
    wcscpy_s(cur, 260, g_current);
    LeaveCriticalSection(&g_lock);

    if (g_state == ST_WELCOME) {
        text_at(dc, L"Welcome to ReJet!", r, 24, 1, G_INK, DT_LEFT | DT_SINGLELINE);
        r.top = S(208);
        text_at(dc,
                L"Pick your Jet Set Radio Future disc image and ReJet will set everything up. "
                L"Already extracted the game? Choose its folder instead.",
                r, 18, 0, G_INK, DT_LEFT | DT_WORDBREAK);
    }
    else if (g_state == ST_WORKING) {
        r.top = S(352), r.bottom = S(384);
        swprintf(line, 400, L"Copying your game: %.0f%%", done * 100);
        text_at(dc, line, r, 20, 1, G_INK, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        r.left = S(320);
        text_at(dc, cur, r, 14, 0, 0x5A4A10u, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_PATH_ELLIPSIS);
    }
    else if (g_state == ST_ERROR) {
        const int n = first_sentence(msg);
        const WCHAR *rest = msg + n + (msg[n] == L' ');
        int a, b;
        swprintf(line, 400, L"%.*ls", n, msg);
        r.left = S(166), r.right = c.right - S(66);
        a = text_at(dc, line, r, 20, 1, G_WHITE, DT_LEFT | DT_WORDBREAK | DT_CALCRECT);
        b = *rest ? S(6) + text_at(dc, rest, r, 18, 0, G_WHITE, DT_LEFT | DT_WORDBREAK | DT_CALCRECT) : 0;
        r.top = S(262) - (a + b) / 2, r.bottom = S(336);
        text_at(dc, line, r, 20, 1, G_WHITE, DT_LEFT | DT_WORDBREAK);
        r.top += a + S(6);
        text_at(dc, rest, r, 18, 0, G_WHITE, DT_LEFT | DT_WORDBREAK);
    }
    else
        text_at(dc, L"Starting the game...", r, 24, 1, G_INK, DT_LEFT | DT_SINGLELINE);

    for (int i = 0; i < button_count() && g_state != ST_DONE; i++) {
        const WCHAR *label = g_state == ST_WELCOME ? WELCOME_BUTTONS[i] : g_state == ST_WORKING ? L"Cancel" : L"Back";
        RECT b = button_rect(c, i);
        b.left += S(17), b.right -= S(17);
        text_at(dc, label, b, 22, 1, i == g_sel ? G_INK : G_WHITE, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        text_at(dc, L">", b, 22, 1, i == g_sel ? G_INK : G_FIELD, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }
    r.left = S(47), r.right = c.right - S(21), r.top = c.bottom - S(46), r.bottom = c.bottom;
    swprintf(line, 400, L"Mouse, arrow keys + Enter, or a controller (d-pad + %hs)", padmap_face_name(look.face[0])); /* its own name for the button */
    text_at(dc, line, r, 15, 0, G_WHITE, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    text_at(dc, L"ReJet " TEXT(REJET_BUILD), r, 15, 0, 0xC9C9C9u, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
}

static void paint(HWND w)
{
    PAINTSTRUCT ps;
    RECT c;
    HDC wdc = BeginPaint(w, &ps), dc = CreateCompatibleDC(wdc);
    HBITMAP back;
    HGDIOBJ old;
    BITMAPINFO bi;
    void *bits = NULL;
    const double total = (double)g_total_bytes, done = total > 0 ? (double)g_done_bytes / total : 0;
    GetClientRect(w, &c);
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = c.right;
    bi.bmiHeader.biHeight = -c.bottom;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    back = CreateDIBSection(wdc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (back && bits) {
        const SoftCanvas to = {(DWORD *)bits, c.right, c.bottom};
        old = SelectObject(dc, back);
        draw_shapes(&to, c, done);
        draw_words(dc, c, done);
        BitBlt(wdc, 0, 0, c.right, c.bottom, dc, 0, 0, SRCCOPY);
        SelectObject(dc, old);
    }
    if (back)
        DeleteObject(back);
    DeleteDC(dc);
    EndPaint(w, &ps);
}

static LRESULT CALLBACK setup_proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    switch (m) {
    case WM_PAINT:
        paint(w);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_TIMER: { /* progress, and controllers */
        static WORD prev;
        XINPUT_GAMEPAD g;
        WORD b = 0, pressed;
        for (unsigned p = 0; p < PAD_PORTS; p++)
            if (pads_read(p, &g))
                b |= g.wButtons;
        pressed = (WORD)(b & ~prev);
        prev = b;
        if (pressed & XINPUT_GAMEPAD_DPAD_UP)
            g_sel = (g_sel + button_count() - 1) % button_count();
        if (pressed & XINPUT_GAMEPAD_DPAD_DOWN)
            g_sel = (g_sel + 1) % button_count();
        if (pressed & XINPUT_GAMEPAD_A)
            activate();
        if (pressed & XINPUT_GAMEPAD_B && g_state == ST_ERROR)
            activate();
        if (g_state == ST_DONE) {
            KillTimer(w, 1);
            DestroyWindow(w);
            return 0;
        }
        InvalidateRect(w, NULL, FALSE);
        return 0;
    }
    case WM_KEYDOWN:
        if (wp == VK_UP)
            g_sel = (g_sel + button_count() - 1) % button_count();
        else if (wp == VK_DOWN)
            g_sel = (g_sel + 1) % button_count();
        else if (wp == VK_RETURN || wp == VK_SPACE)
            activate();
        else if (wp == VK_ESCAPE && g_state != ST_WORKING)
            PostMessageW(w, WM_CLOSE, 0, 0);
        InvalidateRect(w, NULL, FALSE);
        return 0;
    case WM_MOUSEMOVE:
    case WM_LBUTTONUP: {
        RECT c;
        POINT p = {(short)LOWORD(lp), (short)HIWORD(lp)};
        GetClientRect(w, &c);
        for (int i = 0; i < button_count(); i++) {
            RECT b = button_rect(c, i);
            if (PtInRect(&b, p)) {
                if (g_sel != i) {
                    g_sel = i;
                    InvalidateRect(w, NULL, FALSE);
                }
                if (m == WM_LBUTTONUP)
                    activate();
            }
        }
        return 0;
    }
    case WM_CLOSE:
        if (g_state == ST_WORKING) { /* stop the copy first */
            InterlockedExchange(&g_cancel, 1);
            WaitForSingleObject(g_worker, INFINITE);
        }
        DestroyWindow(w);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(w, m, wp, lp);
}

int setup_run(const WCHAR *exe_dir, WCHAR *folder, unsigned cap)
{
    WNDCLASSEXW wc;
    HMODULE self = NULL;
    MSG msg;
    RECT r;
    typedef BOOL(WINAPI * SetDpiContextFn)(HANDLE);
    SetDpiContextFn dpi_aware =
        (SetDpiContextFn)(void *)GetProcAddress(GetModuleHandleW(L"user32"), "SetProcessDpiAwarenessContext");
    if (dpi_aware)
        dpi_aware((HANDLE)-4); /* per-monitor v2, as the game window */
    InitializeCriticalSection(&g_lock);
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED); /* the folder picker */
    setup_shared_folder(g_target, MAX_PATH);
    (void)exe_dir;
    g_state = ST_WELCOME;
    g_sel = 0;
    g_result[0] = 0;

    memset(&wc, 0, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = setup_proc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    /* the ReJet icon from rejet.dll: ReJet.exe's resources are overwritten by the XBE image */
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCWSTR)(void *)setup_proc, &self);
    wc.hIcon = LoadIconW(self, MAKEINTRESOURCEW(1));
    wc.hIconSm = (HICON)LoadImageW(self, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                   GetSystemMetrics(SM_CYSMICON), 0);
    wc.lpszClassName = L"rejet_setup";
    RegisterClassExW(&wc);
    g_wnd = CreateWindowW(L"rejet_setup", L"ReJet - Jet Set Radio Future", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                          CW_USEDEFAULT, CW_USEDEFAULT, 100, 100, NULL, NULL, wc.hInstance, NULL);
    {
        typedef UINT(WINAPI * GetDpiForWindowFn)(HWND);
        GetDpiForWindowFn fn =
            (GetDpiForWindowFn)(void *)GetProcAddress(GetModuleHandleW(L"user32"), "GetDpiForWindow");
        g_dpi = fn ? fn(g_wnd) : 96;
    }
    r.left = r.top = 0;
    r.right = S(760);
    r.bottom = S(560);
    AdjustWindowRect(&r, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, FALSE);
    SetWindowPos(g_wnd, NULL, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER);
    ShowWindow(g_wnd, SW_SHOW);
    SetTimer(g_wnd, 1, 33, NULL);
    log_printf("setup: no game files found; asking\n");
    if (GetEnvironmentVariableW(L"REJET_SETUP_IMAGE", NULL, 0)) /* tests: start with that image */
        choose_image();
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (g_worker) {
        WaitForSingleObject(g_worker, INFINITE);
        CloseHandle(g_worker);
    }
    if (!g_result[0]) {
        log_printf("setup: closed without game files\n");
        return 0;
    }
    wcsncpy_s(folder, cap, g_result, _TRUNCATE);
    return 1;
}
