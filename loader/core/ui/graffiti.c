/* Custom graffiti from a picture (graffiti.h; the save's layout in docs/SUBSYSTEMS.md). */
#define COBJMACROS
#include "graffiti.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wincodec.h>
#include <shellapi.h>

#include "disc.h"
#include "graffkit.h"
#include "filewhole.h"
#include "datadir.h"
#include "kernel.h"
#include "xboxkrnl_impl.h"

#define MAX_PICTURE_SIDE 8192u /* bigger pictures are refused: 256 MB to decode */

/* The key the game's save signatures use under ReJet's kernel (checked on every save before it is changed). */
static UCHAR g_key[16];

const char *graffiti_folder_label(void)
{
    return datadir_portable() ? "data\\graffiti, beside ReJet.exe" : "%LOCALAPPDATA%\\rejet\\graffiti";
}

const wchar_t *graffiti_folder(void)
{
    static WCHAR dir[MAX_PATH];
    if (!dir[0])
        swprintf(dir, MAX_PATH, L"%ls\\graffiti", datadir());
    CreateDirectoryW(datadir(), NULL); /* each time: it may have been removed since */
    CreateDirectoryW(dir, NULL);
    return dir;
}

unsigned char *graffiti_read_file(const WCHAR *path, size_t *len)
{
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    LARGE_INTEGER size;
    unsigned char *buf = NULL;
    DWORD got = 0;
    if (f == INVALID_HANDLE_VALUE)
        return NULL;
    if (GetFileSizeEx(f, &size) && size.QuadPart > 0 && size.QuadPart < (64 << 20) &&
        (buf = (unsigned char *)malloc((size_t)size.QuadPart)) != NULL &&
        (!ReadFile(f, buf, (DWORD)size.QuadPart, &got, NULL) || got != (DWORD)size.QuadPart)) {
        free(buf);
        buf = NULL;
    }
    CloseHandle(f);
    *len = buf ? (size_t)size.QuadPart : 0;
    return buf;
}

static void sign_part(unsigned char *file, const GraffLayout *l, int part, UCHAR out[20])
{
    size_t off = part == GRAFF_HEADER ? 0 : l->off[part];
    xbox_XcHMAC(g_key, sizeof g_key, file + off, (ULONG)l->len[part], NULL, 0, out);
}

/* GRAFFITI00N's N from the save's SaveMeta.xbx (UTF-16 "Name=GRAFFITI001"). */
static int design_number(const WCHAR *dir)
{
    WCHAR path[MAX_PATH], text[128] = {0};
    size_t len;
    unsigned char *meta;
    const WCHAR *at;
    int n = 0;
    swprintf(path, MAX_PATH, L"%ls\\SaveMeta.xbx", dir);
    if (!(meta = graffiti_read_file(path, &len)))
        return 0;
    memcpy(text, meta, len < sizeof text - 2 ? len : sizeof text - 2);
    free(meta);
    if ((at = wcsstr(text, L"GRAFFITI")) != NULL)
        n = _wtoi(at + 8);
    return n;
}

static int by_number(const void *a, const void *b)
{
    const GraffDesign *x = (const GraffDesign *)a, *y = (const GraffDesign *)b;
    return x->number != y->number ? x->number - y->number : wcscmp(x->dir, y->dir);
}

int graffiti_designs(GraffDesign *out, int max)
{
    WCHAR pattern[MAX_PATH], path[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    int n = 0;
    swprintf(pattern, MAX_PATH, L"%ls%08X\\*", io_udata_dir(), disc_title_id());
    if ((h = FindFirstFileW(pattern, &fd)) == INVALID_HANDLE_VALUE)
        return 0;
    do {
        GraffDesign *d = out + n;
        unsigned char *file;
        size_t len;
        GraffLayout l;
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.' || n >= max)
            continue;
        swprintf(d->dir, sizeof d->dir / sizeof d->dir[0], L"%ls%08X\\%ls", io_udata_dir(), disc_title_id(),
                 fd.cFileName);
        swprintf(path, MAX_PATH, L"%ls\\save.dat", d->dir);
        if (!(file = graffiti_read_file(path, &len)))
            continue;
        if (graffkit_layout(file, len, &l)) {
            d->size = l.size;
            d->number = design_number(d->dir);
            n++;
        }
        free(file);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    qsort(out, (size_t)n, sizeof out[0], by_number);
    for (int i = 0; i < n; i++)
        snprintf(out[i].label, sizeof out[i].label, "Design %d (%s)", out[i].number ? out[i].number : i + 1,
                 graffkit_size_name(out[i].size));
    return n;
}

static int is_picture(const WCHAR *name)
{
    const WCHAR *ext = wcsrchr(name, L'.');
    return ext && (!_wcsicmp(ext, L".png") || !_wcsicmp(ext, L".jpg") || !_wcsicmp(ext, L".jpeg") ||
                   !_wcsicmp(ext, L".bmp"));
}

static int by_name(const void *a, const void *b)
{
    return _stricmp((const char *)a, (const char *)b);
}

int graffiti_pictures(char (*names)[64], int max)
{
    WCHAR pattern[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    int n = 0;
    swprintf(pattern, MAX_PATH, L"%ls\\*", graffiti_folder());
    if ((h = FindFirstFileW(pattern, &fd)) == INVALID_HANDLE_VALUE)
        return 0;
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !is_picture(fd.cFileName) || n >= max)
            continue;
        /* a name too long for the menu is left out rather than cut (it couldn't be found again) */
        if (WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, names[n], 64, NULL, NULL))
            n++;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    qsort(names, (size_t)n, 64, by_name);
    return n;
}

/* Decode a picture to R8G8B8A8 with the Windows imaging component. */
static unsigned char *load_picture(const WCHAR *path, unsigned *w, unsigned *h)
{
    IWICImagingFactory *wic = NULL;
    IWICBitmapDecoder *dec = NULL;
    IWICBitmapFrameDecode *frame = NULL;
    IWICFormatConverter *conv = NULL;
    unsigned char *px = NULL;
    UINT fw = 0, fh = 0;
    CoInitializeEx(NULL, COINIT_MULTITHREADED); /* this thread may not have COM yet; a mismatch is fine */
    if (FAILED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory,
                                (void **)&wic)))
        return NULL;
    if (SUCCEEDED(IWICImagingFactory_CreateDecoderFromFilename(wic, path, NULL, GENERIC_READ,
                                                               WICDecodeMetadataCacheOnDemand, &dec)) &&
        SUCCEEDED(IWICBitmapDecoder_GetFrame(dec, 0, &frame)) &&
        SUCCEEDED(IWICImagingFactory_CreateFormatConverter(wic, &conv)) &&
        SUCCEEDED(IWICFormatConverter_Initialize(conv, (IWICBitmapSource *)frame, &GUID_WICPixelFormat32bppRGBA,
                                                 WICBitmapDitherTypeNone, NULL, 0, WICBitmapPaletteTypeCustom)) &&
        SUCCEEDED(IWICFormatConverter_GetSize(conv, &fw, &fh)) && fw && fh && fw <= MAX_PICTURE_SIDE &&
        fh <= MAX_PICTURE_SIDE && (px = (unsigned char *)malloc((size_t)fw * fh * 4)) != NULL &&
        FAILED(IWICFormatConverter_CopyPixels(conv, NULL, fw * 4, fw * fh * 4, px))) {
        free(px);
        px = NULL;
    }
    if (conv)
        IWICFormatConverter_Release(conv);
    if (frame)
        IWICBitmapFrameDecode_Release(frame);
    if (dec)
        IWICBitmapDecoder_Release(dec);
    IWICImagingFactory_Release(wic);
    *w = fw;
    *h = fh;
    return px;
}

static void save_path(const GraffDesign *d, WCHAR *out, size_t n)
{
    swprintf(out, n, L"%ls\\save.dat", d->dir);
}

unsigned char *graffiti_picture(const char *name, unsigned *w, unsigned *h)
{
    WCHAR wname[64], path[MAX_PATH];
    if (!MultiByteToWideChar(CP_UTF8, 0, name, -1, wname, 64))
        return NULL;
    swprintf(path, MAX_PATH, L"%ls\\%ls", graffiti_folder(), wname);
    return load_picture(path, w, h);
}

unsigned char *graffiti_design_picture(const GraffDesign *d, unsigned *w, unsigned *h)
{
    WCHAR path[MAX_PATH];
    unsigned char *file, *px = NULL;
    size_t len;
    GraffLayout l;
    save_path(d, path, MAX_PATH);
    if ((file = graffiti_read_file(path, &len)) != NULL && graffkit_layout(file, len, &l) &&
        (px = (unsigned char *)malloc(l.len[GRAFF_PICTURE])) != NULL) {
        memcpy(px, file + l.off[GRAFF_PICTURE], l.len[GRAFF_PICTURE]);
        *w = l.w;
        *h = l.h;
    }
    free(file);
    return px;
}

int graffiti_open_folder(void)
{
    const WCHAR *dir = graffiti_folder(); /* made if missing */
    INT_PTR r = (INT_PTR)ShellExecuteW(NULL, L"explore", dir, NULL, NULL, SW_SHOWNORMAL);
    if (r <= 32)
        r = (INT_PTR)ShellExecuteW(NULL, NULL, L"explorer.exe", dir, NULL, SW_SHOWNORMAL);
    log_printf("graffiti: open the folder %ls: %s\n", dir, r > 32 ? "done" : "failed");
    return r > 32;
}

/* Slot `slot`'s save folder, as XCreateSaveGame names it (graffkit_folder_name). */
static void slot_dir(int slot, WCHAR *out, size_t n)
{
    wchar_t name[12];
    char leaf[13];
    graffkit_save_name(slot, name);
    graffkit_folder_name(name, leaf);
    swprintf(out, n, L"%ls%08X\\%hs", io_udata_dir(), disc_title_id(), leaf);
}

/* The icon the dashboard shows for a save: copied from another design when there is one (it is optional;
 * the main save has none). */
static void copy_icon(const WCHAR *dir)
{
    GraffDesign *all = (GraffDesign *)malloc(sizeof(GraffDesign) * GRAFF_MAX_DESIGNS);
    WCHAR from[MAX_PATH], to[MAX_PATH];
    int n = all ? graffiti_designs(all, GRAFF_MAX_DESIGNS) : 0;
    swprintf(to, MAX_PATH, L"%ls\\SaveImage.xbx", dir);
    for (int i = 0; i < n; i++) {
        swprintf(from, MAX_PATH, L"%ls\\SaveImage.xbx", all[i].dir);
        if (wcscmp(all[i].dir, dir) && CopyFileW(from, to, TRUE))
            break;
    }
    free(all);
}

/* The newest save counter among the designs (the header's second byte; the game counts up per save). */
static unsigned char next_counter(void)
{
    WCHAR path[MAX_PATH];
    unsigned char top = 0;
    for (int slot = 1; slot <= GRAFF_MAX_SLOTS; slot++) {
        unsigned char *file;
        size_t len;
        slot_dir(slot, path, MAX_PATH);
        wcscat_s(path, MAX_PATH, L"\\save.dat");
        if ((file = graffiti_read_file(path, &len)) != NULL) {
            if (len > 1 && file[1] > top)
                top = file[1];
            free(file);
        }
    }
    return (unsigned char)(top < 255 ? top + 1 : 255);
}

int graffiti_create(int size, const char *name, int mode, int *number, char *msg, size_t n)
{
    static const WCHAR META[] = L"\xFEFFName=GRAFFITI000\r\n"; /* the digits are filled in */
    WCHAR wname[64], path[MAX_PATH], dir[MAX_PATH], meta[32];
    unsigned char *file = NULL, *rgba = NULL, *bgra = NULL;
    size_t len = graffkit_file_size(size);
    unsigned pw = 0, ph = 0;
    GraffLayout l;
    int slot, ok = 0;
    wchar_t save_name[12];
    if (!len)
        return 0;
    MultiByteToWideChar(CP_UTF8, 0, name, -1, wname, 64);
    swprintf(path, MAX_PATH, L"%ls\\%ls", graffiti_folder(), wname);
    if (!(rgba = load_picture(path, &pw, &ph))) {
        snprintf(msg, n, "Couldn't open %s as a picture (largest %u x %u).", name, MAX_PICTURE_SIDE, MAX_PICTURE_SIDE);
        return 0;
    }
    for (slot = 1; slot <= GRAFF_MAX_SLOTS; slot++) { /* the first slot without a folder */
        slot_dir(slot, dir, MAX_PATH);
        if (GetFileAttributesW(dir) == INVALID_FILE_ATTRIBUTES)
            break;
    }
    if (slot > GRAFF_MAX_SLOTS) {
        snprintf(msg, n, "All %d graffiti slots are in use. Delete a design first.", GRAFF_MAX_SLOTS);
        goto done;
    }
    if (!(file = (unsigned char *)malloc(len)) || !(bgra = (unsigned char *)malloc((size_t)1024 * 256 * 4)))
        goto done;
    graffkit_new_design(size, file);
    file[1] = next_counter();
    if (!graffkit_layout(file, len, &l))
        goto done;
    graffkit_fit_design(rgba, pw, ph, bgra, size, mode);
    graffkit_write_design(bgra, &l, file);
    for (int i = 0; i < GRAFF_PARTS; i++)
        sign_part(file, &l, i, file + GRAFF_SIG_OFFSET + i * GRAFF_SIG_BYTES);
    graffkit_save_name(slot, save_name);
    memcpy(meta, META, sizeof META);
    memcpy(meta + 6, save_name, 11 * sizeof(WCHAR)); /* after the BOM and "Name=" */
    if (!CreateDirectoryW(dir, NULL)) {
        snprintf(msg, n, "Couldn't make a save folder for the new design.");
        goto done;
    }
    swprintf(path, MAX_PATH, L"%ls\\SaveMeta.xbx", dir);
    ok = file_write_whole(path, (const unsigned char *)meta, sizeof META - sizeof(WCHAR));
    swprintf(path, MAX_PATH, L"%ls\\save.dat", dir);
    ok = ok && file_write_whole(path, file, len);
    if (!ok) { /* leave no half-made design behind */
        swprintf(path, MAX_PATH, L"%ls\\SaveMeta.xbx", dir);
        DeleteFileW(path);
        RemoveDirectoryW(dir);
        snprintf(msg, n, "Couldn't save the new design.");
        goto done;
    }
    copy_icon(dir);
    *number = slot;
    log_printf("graffiti: %s (%ux%u) is new design %ls (%s), folder %ls\n", name, pw, ph, save_name,
               graffkit_size_name(size), wcsrchr(dir, L'\\') + 1);
    snprintf(msg, n, "%s is a new %s design. Pick it in the game's graffiti menu to use it.", name,
             graffkit_size_name(size));
done:
    free(bgra);
    free(rgba);
    free(file);
    return ok;
}

int graffiti_delete(const GraffDesign *d, char *msg, size_t n)
{
    WCHAR pattern[MAX_PATH], path[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    swprintf(pattern, MAX_PATH, L"%ls\\*", d->dir);
    if ((h = FindFirstFileW(pattern, &fd)) != INVALID_HANDLE_VALUE) { /* save.dat, SaveMeta.xbx, SaveImage.xbx */
        do
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                swprintf(path, MAX_PATH, L"%ls\\%ls", d->dir, fd.cFileName);
                DeleteFileW(path);
            }
        while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (!RemoveDirectoryW(d->dir)) {
        snprintf(msg, n, "Couldn't delete %s (error %lu).", d->label, GetLastError());
        return 0;
    }
    log_printf("graffiti: %s deleted\n", d->label);
    snprintf(msg, n, "%s is deleted.", d->label);
    return 1;
}

unsigned char *graffiti_wall(int number, int size, size_t *len)
{
    WCHAR path[MAX_PATH];
    wchar_t name[12];
    char folder[13];
    unsigned char *file;
    GraffLayout l;
    size_t bytes;
    unsigned w, h;
    graffkit_save_name(number, name);
    graffkit_folder_name(name, folder);
    swprintf(path, MAX_PATH, L"%ls%08X\\%hs\\save.dat", io_udata_dir(), disc_title_id(), folder);
    if (!(file = graffiti_read_file(path, &bytes)))
        return NULL;
    graffkit_design_size(size, &w, &h);
    if (!graffkit_layout(file, bytes, &l) || l.size != size || l.len[GRAFF_WALL] < w * h) {
        free(file);
        return NULL;
    }
    *len = w * h; /* the rest of M's part is unused */
    memmove(file, file + l.off[GRAFF_WALL], *len);
    return file;
}
