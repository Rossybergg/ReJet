/* Screenshots, log markers and bug captures (capture.h, docs/TESTING.md). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d9.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "capture.h"
#include "photo.h"
#include "d3d.h"
#include "disc.h"
#include "env.h"
#include "kernel.h"
#include "memdump.h"
#include "perf.h"
#include "ui/menu.h"
#include "version.gen.h"

#define NOT_CAPTURING 0xFFFFFFFFu

static volatile LONG g_shot_request, g_burst_request, g_mark_request, g_capture_request;
static ULONG g_capture_frame = NOT_CAPTURING;
static char g_capture_dir[MAX_PATH];
static FILE *g_capture_log;
static char g_capture_note[256];
static CRITICAL_SECTION g_capture_note_lock;

void capture_init(void)
{
    InitializeCriticalSection(&g_capture_note_lock);
}

int capture_key(unsigned vk)
{
    switch (vk) {
    case VK_F9:
        InterlockedExchange(&g_burst_request, 1);
        return 1;
    case VK_F10:
        InterlockedIncrement(&g_mark_request);
        return 1;
    case VK_F11:
        InterlockedExchange(&g_capture_request, 1);
        return 1;
    case VK_F8: /* photo mode */
        photo_toggle();
        return 1;
    case VK_F12:
        InterlockedExchange(&g_shot_request, 1);
        return 1;
    }
    return 0;
}

void capture_screenshot(void)
{
    InterlockedExchange(&g_shot_request, 1);
}

void capture_request(const char *note)
{
    EnterCriticalSection(&g_capture_note_lock);
    snprintf(g_capture_note, sizeof g_capture_note, "%s", note);
    LeaveCriticalSection(&g_capture_note_lock);
    InterlockedExchange(&g_capture_request, 1);
}

int capture_active(void)
{
    return g_capture_log && d3d_frame() == g_capture_frame;
}

void capture_printf(const char *fmt, ...)
{
    va_list ap;
    if (!g_capture_log)
        return;
    va_start(ap, fmt);
    vfprintf(g_capture_log, fmt, ap);
    va_end(ap);
}

/* YYYYMMDD_HHMMSS, for file and folder names. */
static void timestamp(const SYSTEMTIME *t, char *out, size_t cap)
{
    snprintf(out, cap, "%04u%02u%02u_%02u%02u%02u", t->wYear, t->wMonth, t->wDay, t->wHour, t->wMinute, t->wSecond);
}

void capture_save_surface(IDirect3DSurface9 *surface, const char *path)
{
    IDirect3DDevice9Ex *dev = d3d_device();
    IDirect3DSurface9 *sys = NULL;
    D3DSURFACE_DESC desc;
    D3DLOCKED_RECT lr;
    FILE *f;

    if (!dev)
        return;
    IDirect3DSurface9_GetDesc(surface, &desc);
    if (SUCCEEDED(IDirect3DDevice9Ex_CreateOffscreenPlainSurface(dev, desc.Width, desc.Height, desc.Format,
                                                                 D3DPOOL_SYSTEMMEM, &sys, NULL)) &&
        SUCCEEDED(IDirect3DDevice9Ex_GetRenderTargetData(dev, surface, sys)) &&
        SUCCEEDED(IDirect3DSurface9_LockRect(sys, &lr, NULL, D3DLOCK_READONLY))) {
        if ((f = fopen(path, "wb")) != NULL) {
            BITMAPFILEHEADER fh = {0};
            BITMAPINFOHEADER ih = {0};
            ih.biSize = sizeof ih;
            ih.biWidth = (LONG)desc.Width;
            ih.biHeight = -(LONG)desc.Height; /* top-down */
            ih.biPlanes = 1;
            ih.biBitCount = 32;
            fh.bfType = 0x4D42;
            fh.bfOffBits = sizeof fh + sizeof ih;
            fh.bfSize = fh.bfOffBits + desc.Width * desc.Height * 4;
            fwrite(&fh, sizeof fh, 1, f);
            fwrite(&ih, sizeof ih, 1, f);
            for (UINT y = 0; y < desc.Height; y++)
                fwrite((BYTE *)lr.pBits + y * lr.Pitch, 4, desc.Width, f);
            fclose(f);
        }
        IDirect3DSurface9_UnlockRect(sys);
    }
    if (sys)
        IDirect3DSurface9_Release(sys);
}

static void save_backbuffer(const char *path)
{
    IDirect3DDevice9Ex *dev = d3d_device();
    IDirect3DSurface9 *bb = NULL;
    if (!dev || FAILED(IDirect3DDevice9Ex_GetBackBuffer(dev, 0, 0, D3DBACKBUFFER_TYPE_MONO, &bb)))
        return;
    capture_save_surface(bb, path);
    IDirect3DSurface9_Release(bb);
}

static void write_markers(ULONG frame)
{
    static LONG done;
    LONG requested = g_mark_request;
    while (done < requested) {
        done++;
        log_printf("==================== MARK %ld at frame %lu ====================\n", done, frame);
        menu_toast("Marker %ld written to the log", done);
        perf_mark(done);
        memdump_mark(done);
    }
}

static void save_note(const SYSTEMTIME *t)
{
    char path[MAX_PATH];
    FILE *f;
    EnterCriticalSection(&g_capture_note_lock);
    if (g_capture_note[0]) {
        snprintf(path, sizeof path, "%s\\note.txt", g_capture_dir);
        if ((f = fopen(path, "w")) != NULL) {
            fprintf(f, "%s\nReJet %s, disc %s, frame %lu, %04u-%02u-%02u %02u:%02u:%02u\n", g_capture_note, REJET_BUILD,
                    disc_label(), g_capture_frame, t->wYear, t->wMonth, t->wDay, t->wHour, t->wMinute, t->wSecond);
            fclose(f);
        }
        log_printf("note: %s\n", g_capture_note);
        g_capture_note[0] = 0;
    }
    LeaveCriticalSection(&g_capture_note_lock);
}

/* The capture covers the frame after the request, so its draws are logged from the start. */
static void start_capture(ULONG frame)
{
    static int count;
    SYSTEMTIME t;
    char stamp[32], path[MAX_PATH];
    GetLocalTime(&t);
    timestamp(&t, stamp, sizeof stamp);
    CreateDirectoryA("captures", NULL);
    snprintf(g_capture_dir, sizeof g_capture_dir, "captures\\capture_%03d_%s", ++count, stamp);
    CreateDirectoryA(g_capture_dir, NULL);
    snprintf(path, sizeof path, "%s\\draws.txt", g_capture_dir);
    g_capture_log = fopen(path, "w");
    g_capture_frame = frame + 1;
    log_printf("==================== CAPTURE %s (frame %lu) ====================\n", g_capture_dir, g_capture_frame);
    save_note(&t);
}

/* A capture's second picture, as the player saw it (with ReJet's HUD and messages), saved after the overlay draws:
 * screen.bmp is the game's picture alone, before it (user, 2026-12-14: reports of the ReJet HUD had no HUD in them). */
static char g_overlay_shot[MAX_PATH];
static char g_capture_done[MAX_PATH];

static void finish_capture(void)
{
    char path[MAX_PATH];
    const char *slash = strrchr(g_capture_dir, '\\');
    FILE *info;
    snprintf(path, sizeof path, "%s\\screen.bmp", g_capture_dir);
    save_backbuffer(path);
    fclose(g_capture_log);
    g_capture_log = NULL;
    snprintf(path, sizeof path, "%s\\info.txt", g_capture_dir);
    if ((info = fopen(path, "w")) != NULL)
        fprintf(info, "ReJet %s\nDisc: %s\n", REJET_BUILD, disc_label());
    d3d_capture_details(g_capture_dir, info);
    if (info)
        fclose(info);
    log_printf("==================== CAPTURE done: %s ====================\n", g_capture_dir);
    snprintf(g_overlay_shot, sizeof g_overlay_shot, "%s\\screen_hud.bmp", g_capture_dir);
    snprintf(g_capture_done, sizeof g_capture_done, "%s", slash ? slash + 1 : g_capture_dir); /* toast after that shot */
    g_capture_frame = NOT_CAPTURING;
}

static void update_capture(ULONG frame)
{
    static long capture_at = -2;
    if (capture_at == -2)
        capture_at = env_long("REJET_CAPTURE_AT", -1);
    if (capture_active()) {
        finish_capture();
        return;
    }
    if ((InterlockedExchange(&g_capture_request, 0) || (capture_at >= 0 && frame + 1 == (ULONG)capture_at)) &&
        !g_capture_log)
        start_capture(frame);
}

/* The back buffer as it is now: the game's frame, or the ReJet menu while it is open. */
void capture_f12_screenshot(void)
{
    SYSTEMTIME t;
    char stamp[32], path[MAX_PATH];
    if (!d3d_device() || !InterlockedExchange(&g_shot_request, 0))
        return;
    GetLocalTime(&t);
    timestamp(&t, stamp, sizeof stamp);
    CreateDirectoryA("Screenshots", NULL);
    snprintf(path, sizeof path, "Screenshots\\jsrf_%s_%03u.bmp", stamp, t.wMilliseconds);
    save_backbuffer(path);
    log_printf("d3d: screenshot %s\n", path);
    menu_toast("Screenshot saved");
}

static char g_burst_shot[MAX_PATH];

int capture_burst_shot(char *path, size_t cap)
{
    const int any = g_burst_shot[0] != 0;
    strcpy_s(path, cap, g_burst_shot);
    g_burst_shot[0] = 0;
    return any;
}

/* F9: every 4th frame for 4 s (60 shots) into Screenshots\burst_<time>. */
static void burst_screenshots(ULONG frame)
{
    static ULONG start, end;
    static char dir[MAX_PATH];
    char path[MAX_PATH];
    if (InterlockedExchange(&g_burst_request, 0) && frame >= end) {
        SYSTEMTIME t;
        char stamp[32];
        GetLocalTime(&t);
        timestamp(&t, stamp, sizeof stamp);
        CreateDirectoryA("Screenshots", NULL);
        snprintf(dir, sizeof dir, "Screenshots\\burst_%s", stamp);
        CreateDirectoryA(dir, NULL);
        start = frame;
        end = frame + 240;
        log_printf("d3d: screenshot burst into %s\n", dir);
        menu_toast("Recording 4 s of screenshots");
    }
    if (frame < end && (frame - start) % 4 == 0) {
        snprintf(path, sizeof path, "%s\\frame_%03lu.bmp", dir, (frame - start) / 4);
        save_backbuffer(path);
        path[strlen(path) - 4] = 0;
        strcpy_s(g_burst_shot, sizeof g_burst_shot, path);
    }
}

/* REJET_SHOTS=<n>: <name>_NNNNN.bmp every n frames (1 = every 300). */
static long shots_every(void)
{
    static long every = -1;
    if (every < 0) {
        every = env_long("REJET_SHOTS", 0);
        if (every == 1)
            every = 300;
    }
    return every;
}

static void periodic_screenshot(ULONG frame, const char *name)
{
    const long every = shots_every();
    char path[MAX_PATH];
    if (every > 0 && d3d_device() && frame % (ULONG)every == 0) {
        snprintf(path, sizeof path, "%s_%05lu.bmp", name, frame);
        save_backbuffer(path);
    }
}

/* REJET_SHOTSOVERLAY: 0 before ReJet draws, 1 after, 2 the same frame both ways (shot_ and hud_). */
static int shots_include_overlay(void)
{
    static int on = -1;
    if (on < 0)
        on = (int)env_long("REJET_SHOTSOVERLAY", 0);
    return on;
}

void capture_menu_shot(void)
{
    static ULONG drawn;
    const long every = shots_include_overlay() ? shots_every() : 0;
    char path[MAX_PATH];
    if (every > 0 && drawn++ % (ULONG)every == 0) {
        snprintf(path, sizeof path, "menu_%05lu.bmp", drawn - 1);
        save_backbuffer(path);
    }
}

void capture_before_overlay(void)
{
    ULONG frame = d3d_frame();
    if (shots_include_overlay() != 1)
        periodic_screenshot(frame, "shot");
    write_markers(frame);
    update_capture(frame);
}

void capture_after_overlay(void)
{
    ULONG frame = d3d_frame();
    if (!d3d_device())
        return;
    if (g_overlay_shot[0]) {
        save_backbuffer(g_overlay_shot);
        g_overlay_shot[0] = 0;
        menu_toast("Bug capture saved: %s", g_capture_done);
    }
    capture_f12_screenshot();
    burst_screenshots(frame);
    if (shots_include_overlay())
        periodic_screenshot(frame, shots_include_overlay() == 2 ? "hud" : "shot");
}
