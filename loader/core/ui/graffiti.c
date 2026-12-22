/* Custom graffiti from a picture (graffiti.h; the save's layout in docs/SUBSYSTEMS.md). */
#define COBJMACROS
#include "graffiti.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wincodec.h>
#include <shellapi.h>

#include "graffkit.h"
#include "kernel.h"
#include "xboxkrnl_impl.h"

#define TITLE_DIR L"49470018\\"
#define MAX_PICTURE_SIDE 8192u /* bigger pictures are refused: 256 MB to decode */

/* The key the game's save signatures use under ReJet's kernel (checked on every save before it is changed). */
static UCHAR g_key[16];

const wchar_t *graffiti_folder(void)
{
    static WCHAR dir[MAX_PATH];
    WCHAR local[MAX_PATH], rejet[MAX_PATH];
    if (!dir[0]) {
        if (!GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH))
            return L"";
        swprintf(rejet, MAX_PATH, L"%ls\\rejet", local);
        swprintf(dir, MAX_PATH, L"%ls\\graffiti", rejet);
    }
    else
        swprintf(rejet, MAX_PATH, L"%.*ls", (int)(wcsrchr(dir, L'\\') - dir), dir);
    CreateDirectoryW(rejet, NULL); /* each time: it may have been removed since */
    CreateDirectoryW(dir, NULL);
    return dir;
}

/* Where ReJet keeps a design as it was before its first import: graffiti\originals\<save folder>.dat. */
static void original_path(const GraffDesign *d, WCHAR *out, size_t n)
{
    const WCHAR *leaf = wcsrchr(d->dir, L'\\');
    swprintf(out, n, L"%ls\\originals", graffiti_folder());
    CreateDirectoryW(out, NULL);
    swprintf(out, n, L"%ls\\originals\\%ls.dat", graffiti_folder(), leaf ? leaf + 1 : d->dir);
}

static unsigned char *read_file(const WCHAR *path, size_t *len)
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

/* Write through a temporary file, so a failure leaves the old file whole. */
static int write_file(const WCHAR *path, const unsigned char *buf, size_t len)
{
    WCHAR tmp[MAX_PATH];
    HANDLE f;
    DWORD put = 0;
    int ok;
    swprintf(tmp, MAX_PATH, L"%ls.rejet-new", path);
    f = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f == INVALID_HANDLE_VALUE)
        return 0;
    ok = WriteFile(f, buf, (DWORD)len, &put, NULL) && put == (DWORD)len && FlushFileBuffers(f);
    CloseHandle(f);
    if (ok)
        ok = MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
    if (!ok)
        DeleteFileW(tmp);
    return ok;
}

static void sign_part(unsigned char *file, const GraffLayout *l, int part, UCHAR out[20])
{
    size_t off = part == GRAFF_HEADER ? 0 : l->off[part];
    xbox_XcHMAC(g_key, sizeof g_key, file + off, (ULONG)l->len[part], NULL, 0, out);
}

/* The save's layout, if it is a design whose signatures ReJet can reproduce. */
static int check_design(unsigned char *file, size_t len, GraffLayout *l)
{
    UCHAR sig[20];
    if (!graffkit_layout(file, len, l))
        return 0;
    for (int i = 0; i < GRAFF_PARTS; i++) {
        sign_part(file, l, i, sig);
        if (memcmp(sig, file + GRAFF_SIG_OFFSET + i * GRAFF_SIG_BYTES, 20))
            return 0;
    }
    return 1;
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
    if (!(meta = read_file(path, &len)))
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
    swprintf(pattern, MAX_PATH, L"%ls" TITLE_DIR L"*", io_udata_dir());
    if ((h = FindFirstFileW(pattern, &fd)) == INVALID_HANDLE_VALUE)
        return 0;
    do {
        GraffDesign *d = out + n;
        unsigned char *file;
        size_t len;
        GraffLayout l;
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.' || n >= max)
            continue;
        swprintf(d->dir, sizeof d->dir / sizeof d->dir[0], L"%ls" TITLE_DIR L"%ls", io_udata_dir(), fd.cFileName);
        swprintf(path, MAX_PATH, L"%ls\\save.dat", d->dir);
        if (!(file = read_file(path, &len)))
            continue;
        if (graffkit_layout(file, len, &l)) {
            d->size = l.size;
            d->number = design_number(d->dir);
            original_path(d, path, MAX_PATH);
            d->has_original = GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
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
    if ((file = read_file(path, &len)) != NULL && graffkit_layout(file, len, &l) &&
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

int graffiti_import(const GraffDesign *d, const char *name, int mode, char *msg, size_t n)
{
    WCHAR wname[64], path[MAX_PATH], orig[MAX_PATH];
    unsigned char *file, *rgba = NULL, *bgra = NULL;
    size_t len;
    unsigned pw = 0, ph = 0;
    GraffLayout l;
    int ok = 0;
    save_path(d, path, MAX_PATH);
    if (!(file = read_file(path, &len)) || !check_design(file, len, &l)) {
        snprintf(msg, n, "Couldn't read %s. Save it again in the game's graffiti editor.", d->label);
        free(file);
        return 0;
    }
    MultiByteToWideChar(CP_UTF8, 0, name, -1, wname, 64);
    swprintf(orig, MAX_PATH, L"%ls\\%ls", graffiti_folder(), wname);
    if (!(rgba = load_picture(orig, &pw, &ph))) {
        snprintf(msg, n, "Couldn't open %s as a picture (largest %u x %u).", name, MAX_PICTURE_SIDE, MAX_PICTURE_SIDE);
        goto done;
    }
    original_path(d, orig, MAX_PATH); /* keep the design from before the first import */
    if (GetFileAttributesW(orig) == INVALID_FILE_ATTRIBUTES && !write_file(orig, file, len)) {
        snprintf(msg, n, "Couldn't keep a copy of %s first, so it was left alone.", d->label);
        goto done;
    }
    if (!(bgra = (unsigned char *)malloc((size_t)l.w * l.h * 4)))
        goto done;
    graffkit_fit_design(rgba, pw, ph, bgra, l.size, mode);
    graffkit_write_design(bgra, &l, file);
    for (int i = 0; i < GRAFF_PARTS; i++)
        sign_part(file, &l, i, file + GRAFF_SIG_OFFSET + i * GRAFF_SIG_BYTES);
    if (!write_file(path, file, len)) {
        snprintf(msg, n, "Couldn't save %s. It is as it was.", d->label);
        goto done;
    }
    log_printf("graffiti: %s (%ux%u) put on %s, %ux%u\n", name, pw, ph, d->label, l.w, l.h);
    snprintf(msg, n, "%s is on %s. Choose it again in the game's graffiti menu to see it on walls.", name, d->label);
    ok = 1;
done:
    free(bgra);
    free(rgba);
    free(file);
    return ok;
}

int graffiti_restore(const GraffDesign *d, char *msg, size_t n)
{
    WCHAR path[MAX_PATH], orig[MAX_PATH];
    unsigned char *file;
    size_t len;
    GraffLayout l;
    original_path(d, orig, MAX_PATH);
    save_path(d, path, MAX_PATH);
    if (!(file = read_file(orig, &len)) || !check_design(file, len, &l)) {
        snprintf(msg, n, "ReJet has no earlier copy of %s.", d->label);
        free(file);
        return 0;
    }
    if (!write_file(path, file, len)) {
        snprintf(msg, n, "Couldn't put %s back. It is as it was.", d->label);
        free(file);
        return 0;
    }
    free(file);
    DeleteFileW(orig);
    log_printf("graffiti: %s put back as it was\n", d->label);
    snprintf(msg, n, "%s is back as you drew it. Choose it again in the game's graffiti menu.", d->label);
    return 1;
}
