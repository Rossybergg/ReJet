/* Xbox D3D8 (XDK 4134) -> Direct3D 9Ex shim (HLE), milestone 1: window, device, Clear, Swap.
 *
 * Built from ReWhacked's shim (XDK 4831), re-derived for JSRF. Every D3D entry point the engine
 * layer calls is patched (config/d3d_abi.csv gives each one's argument bytes and register
 * use, from the machine code), because any original one left in place would write the NV2A
 * push buffer or GPU registers. Game code never touches D3D's device or push buffer itself
 * (no .text references to D3D__pDevice 0x19E7A0 or the push-buffer pointers 0x19BCC0), so
 * nothing else needs catching.
 *
 * Implemented: device creation, Reset, Clear, Swap, the vertical blank, resources (textures,
 * surfaces, vertex/index buffers as Xbox-layout objects in game memory) and their locks, and,
 * from ReWhacked, NV2A vertex programs (vsh.c), register combiners (psh.c), textures (tex.c),
 * render and texture state, transforms, lights, viewport and draws; render-to-texture and
 * immediate mode (Begin/SetVertexData/End). Not yet: tiling, gamma; these are typed stubs. Pure helpers that only read static data or call the
 * kernel (adapter queries, D3D_SetPushBufferSize, D3D_AllocContiguousMemory,
 * D3DResource_GetType/Register, XGRAPHC) keep running as original code. */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <dwmapi.h>
#include <intrin.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "env.h"
#include "boost.h"
#include "capture.h"
#include "depthkit.h"
#include "pacekit.h"
#include "gputime.h"
#include "photo.h"
#include "d3d.h"
#include "audio/adx_lock.h"
#include "hle.h"
#include "input/padkit.h"
#include "input/pads.h"
#include "kernel.h"
#include "memstats.h"
#include "memdump.h"
#include "perf.h"
#include "psh.h"
#include "settings.h"
#include "smooth.h"
#include "statecache.h"
#include "tex.h"
#include "texconv.h"
#include "ui/hud.h"
#include "ui/hudkit.h"
#include "ui/menu.h"
#include "version.gen.h"
#include "vsh.h"
#include "widescreen.h"
#include "xstate.h"
#include "xbox/xbox_d3d.h"
#include "xboxkrnl_impl.h"
#include "xdk_addrs.gen.h"

#include "disc.h"

#define D3D_DEVICE_GLOBAL GA(0x0019E7A0u) /* D3D__pDevice (D3D section BSS) */
#define XDEVICE_SIZE      0x10000u    /* original code reads fields up to ~0x2440 */

static IDirect3D9Ex *g_d3d;
static IDirect3DDevice9Ex *g_dev;
static HWND g_wnd;
static unsigned char *g_xdevice; /* stand-in Xbox device object */
static XD3DSurface g_backbuffer, g_depth;
static ULONG g_frame;

ULONG d3d_frame(void) { return g_frame; }
struct IDirect3DDevice9Ex *d3d_device(void) { return g_dev; }
/* The last frame the game drew its boost composite (boost_composite): it only does while a boost is on. The
 * Velocity HUD turns pink from it (the user, 2026-12-13: only while really boosting). */
static ULONG g_boost_frame = (ULONG)-10;
int d3d_boosting(void) { return g_frame - g_boost_frame <= 2; }
static ULONG g_split_frame = (ULONG)-10; /* the last frame a player's share of the screen was set as the viewport */
int d3d_split_screen(void) { return g_frame - g_split_frame <= 2; }

/* Render resolution: the game draws for g_xw x g_xh (640x480); the host back buffer is
 * g_hw x g_hh (settings). Clear rectangles are given in game pixels and scaled. */
static UINT g_xw = 640, g_xh = 480, g_hw = 640, g_hh = 480;
static float g_sx = 1.0f, g_sy = 1.0f;
/* The current render target (the back buffer or a texture): size in game pixels and host scale. */
static UINT g_tw = 640, g_th = 480;
static float g_tsx = 1.0f, g_tsy = 1.0f;
static IDirect3DSurface9 *g_host_bb, *g_host_depth; /* the device's own, for switching back from a render target */
static RECT g_vp_rect;   /* the Xbox viewport in render pixels (split screen) */
static int g_vp_partial; /* viewport smaller than the screen: scissor and Clear use g_vp_rect */
static D3DVIEWPORT9 g_xvp; /* the Xbox viewport, folded into fixed-function projections when partial */

/* Draw state (ReWhacked's model). */
static float g_vconst[VSH_CONSTANTS][4]; /* NV2A constant file (+ our extras) */
static const XD3DPixelContainer *g_textures[4];
static XD3DResource *g_stream_vb;
static UINT g_stream_stride;
static UINT g_base_vertex;
static int g_in_scene;
static ULONG g_draws, g_skipped, g_untextured; /* per-600-frame counters for the log */
static ULONG g_frame_draws;                   /* this frame's draws (the start-up splash) */
static const struct RenderTarget *g_cur_rt; /* the current render target, NULL = the back buffer */

#define D3D_INDEX_DATA_GLOBAL GA(0x0019E994u) /* D3D__IndexData: the current index buffer's data (SetIndices) */

static void present(void);
static void free_finished(void);
static int rt_in_use(DWORD data);
static void rt_forget(DWORD data);
static void change_display(void);
static void apply_window(void);
static void widescreen_install(void);
static D3DPRESENT_PARAMETERS g_hp; /* the device's present parameters (for ResetEx) */

/* Log the first call of each not-yet-implemented entry point. */
#define TODO_ONCE(name)                                                     \
    do {                                                                    \
        static LONG seen;                                                   \
        if (!InterlockedExchange(&seen, 1))                                 \
            log_printf("d3d: %s not implemented yet (first call from %08X)\n", name, \
                       (unsigned)(UINT_PTR)_ReturnAddress());               \
    } while (0)

/* Survey logging: the first `n` calls of a kind. */
#define SURVEY(n) static LONG survey_count; if (InterlockedIncrement(&survey_count) <= (n))

/* ------------------------------------------------------------------ window */

static LRESULT CALLBACK wnd_proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    if (m == WM_CLOSE) {
        log_printf("d3d: window closed; exiting\n");
        loader_exit(0);
    }
    if (m == WM_SETCURSOR && LOWORD(lp) == HTCLIENT && !menu_is_open()) { /* the game has no pointer */
        SetCursor(NULL);
        return TRUE;
    }
    if ((m == WM_KEYDOWN || m == WM_SYSKEYDOWN) && capture_key((unsigned)wp)) /* F9 to F12 (F10 is a system key) */
        return 0;
    if (m == WM_SYSKEYDOWN && wp == VK_RETURN && (lp & (1 << 29))) { /* Alt+Enter: full screen on or off */
        if (!(lp & (1 << 30))) { /* not a key repeat */
            g_settings.fullscreen = !g_settings.fullscreen;
            settings_save();
            apply_window(); /* this thread owns the window */
            log_printf("d3d: Alt+Enter: %s\n", g_settings.fullscreen ? "full screen" : "window");
        }
        return 0;
    }
    if (m == WM_SYSCHAR && wp == VK_RETURN) /* no beep for Alt+Enter */
        return 0;
    if (menu_window_message(m, wp))
        return 0;
    return DefWindowProcW(w, m, wp, lp);
}

/* The window lives on its own thread, which only pumps its messages: game threads present
 * irregularly (loading), and Windows marks a window "Not Responding" when its owner thread
 * stops reading messages for 5 s. */
typedef struct WindowRequest {
    int width, height;
    HANDLE ready;
} WindowRequest;

static DWORD WINAPI window_thread(void *arg)
{
    WindowRequest *req = (WindowRequest *)arg;
    WNDCLASSEXW wc;
    RECT r = {0, 0, req->width, req->height};
    MSG msg;
    HMODULE self = NULL;

    memset(&wc, 0, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    /* the ReJet icon from rejet.dll: ReJet.exe's resources are overwritten by the XBE image */
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCWSTR)(void *)wnd_proc, &self);
    wc.hIcon = LoadIconW(self, MAKEINTRESOURCEW(1));
    wc.hIconSm = (HICON)LoadImageW(self, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                   GetSystemMetrics(SM_CYSMICON), 0);
    wc.lpszClassName = L"rejet";
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH); /* letterbox bars */
    RegisterClassExW(&wc);
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    g_wnd = CreateWindowW(L"rejet", L"ReJet - Jet Set Radio Future",
                          WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT,
                          CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, NULL, NULL, wc.hInstance, NULL);
    SetEvent(req->ready);
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}

/* Window size or full screen changed (ReJet menu, or at start-up): a borderless window over the
 * monitor, or a normal window of the render size times the window scale, centred. */
static UINT window_dpi(void)
{
    typedef UINT(WINAPI * GetDpiForWindowFn)(HWND);
    GetDpiForWindowFn fn = (GetDpiForWindowFn)(void *)GetProcAddress(GetModuleHandleW(L"user32"), "GetDpiForWindow");
    UINT dpi = fn && g_wnd ? fn(g_wnd) : 96;
    return dpi ? dpi : 96;
}

static void apply_window(void)
{
    HMONITOR mon = MonitorFromWindow(g_wnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = {sizeof mi};
    UINT dpi = window_dpi();
    GetMonitorInfoW(mon, &mi);
    if (g_settings.fullscreen) {
        SetWindowLongW(g_wnd, GWL_STYLE, WS_POPUP | WS_VISIBLE);
        SetWindowPos(g_wnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    }
    else {
        /* the window height is in Windows' scaled pixels, independent of the render resolution; the
         * aspect setting's shape, shrunk to fit the screen */
        float ar = settings_aspect_ratio(g_settings.aspect);
        LONG ch = (LONG)((LONGLONG)g_settings.window_height * dpi / 96), cw = (LONG)((float)ch * ar + 0.5f);
        RECT r, frame = {0, 0, 0, 0};
        LONG ww, wh;
        AdjustWindowRect(&frame, WS_OVERLAPPEDWINDOW, FALSE);
        if (ch + (frame.bottom - frame.top) > mi.rcWork.bottom - mi.rcWork.top) {
            ch = mi.rcWork.bottom - mi.rcWork.top - (frame.bottom - frame.top);
            cw = (LONG)((float)ch * ar + 0.5f);
        }
        r.left = r.top = 0;
        r.right = cw;
        r.bottom = ch;
        AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
        ww = r.right - r.left;
        wh = r.bottom - r.top;
        SetWindowLongW(g_wnd, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE);
        SetWindowPos(g_wnd, HWND_NOTOPMOST, (mi.rcWork.left + mi.rcWork.right - ww) / 2,
                     (mi.rcWork.top + mi.rcWork.bottom - wh) / 2 > mi.rcWork.top
                         ? (mi.rcWork.top + mi.rcWork.bottom - wh) / 2
                         : mi.rcWork.top,
                     ww, wh, SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    }
}

/* ReJet draws its own pixels at any resolution: tell Windows, so it doesn't enlarge (and blur)
 * the window on scaled displays. Before any window exists. */
static void become_dpi_aware(void)
{
    typedef BOOL(WINAPI * SetDpiContextFn)(HANDLE);
    SetDpiContextFn fn =
        (SetDpiContextFn)(void *)GetProcAddress(GetModuleHandleW(L"user32"), "SetProcessDpiAwarenessContext");
    if (fn && !fn((HANDLE)-4 /* DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 */))
        log_printf("d3d: could not make the process DPI aware (%lu)\n", GetLastError());
}

static void create_window(int width, int height)
{
    WindowRequest req = {width, height, CreateEventW(NULL, TRUE, FALSE, NULL)};
    CloseHandle(CreateThread(NULL, 0, window_thread, &req, 0, NULL));
    WaitForSingleObject(req.ready, INFINITE);
    CloseHandle(req.ready);
}

static D3DFORMAT host_format(uint32_t xfmt)
{
    switch (xfmt) {
    case XD3DFMT_A8R8G8B8: case XD3DFMT_LIN_A8R8G8B8: return D3DFMT_A8R8G8B8;
    case XD3DFMT_X8R8G8B8: case XD3DFMT_LIN_X8R8G8B8: return D3DFMT_X8R8G8B8;
    case XD3DFMT_R5G6B5: case XD3DFMT_LIN_R5G6B5: return D3DFMT_R5G6B5;
    case XD3DFMT_D24S8: case XD3DFMT_LIN_D24S8: case XD3DFMT_F24S8: return D3DFMT_D24S8;
    case XD3DFMT_D16: case XD3DFMT_LIN_D16: case XD3DFMT_F16: return D3DFMT_D16;
    default: return D3DFMT_UNKNOWN;
    }
}

/* ------------------------------------------------------------------ device */

/* Xbox runtime behaviour: the viewport sets the reserved constants c-38 (scale) and c-37
 * (offset) that every 3D program's screen-space epilogue uses. Depth stays in [0, 1]. */
static void set_screen_constants(const D3DVIEWPORT9 *vp)
{
    float *scale = g_vconst[96 - 38], *offset = g_vconst[96 - 37];
    scale[0] = (float)vp->Width * 0.5f;
    scale[1] = -(float)vp->Height * 0.5f;
    scale[2] = vp->MaxZ - vp->MinZ;
    scale[3] = 1.0f;
    offset[0] = (float)vp->X + (float)vp->Width * 0.5f;
    offset[1] = (float)vp->Y + (float)vp->Height * 0.5f;
    offset[2] = vp->MinZ;
    offset[3] = 0.0f;
}

/* ------------------------------------------------------------------ anti-aliasing (MSAA) */

/* With anti-aliasing on, the game's back buffer and depth (g_host_bb, g_host_depth) are a
 * multisampled colour and depth surface instead of the device's own; the scene is resolved
 * into the device's back buffer (g_real_bb) at Swap, before screenshots, captures, the ReJet
 * menu and Present read it, and before the game copies the screen (CopyRects: the boost
 * effect). Render-to-texture targets stay single-sampled. Off (the default) uses the device's
 * surfaces directly, as before. */
static IDirect3DSurface9 *g_real_bb, *g_ms_bb, *g_ms_depth;
static D3DMULTISAMPLE_TYPE g_ms_type;

/* The setting's sample count, lowered to what the graphics card supports. */
static D3DMULTISAMPLE_TYPE msaa_wanted(void)
{
    for (int n = g_settings.antialiasing >= 8 ? 8 : g_settings.antialiasing >= 4 ? 4 : g_settings.antialiasing >= 2 ? 2 : 0;
         n >= 2; n /= 2)
        if (SUCCEEDED(IDirect3D9Ex_CheckDeviceMultiSampleType(g_d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL,
                                                               D3DFMT_X8R8G8B8, TRUE, (D3DMULTISAMPLE_TYPE)n, NULL)) &&
            SUCCEEDED(IDirect3D9Ex_CheckDeviceMultiSampleType(g_d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL,
                                                               D3DFMT_D24S8, TRUE, (D3DMULTISAMPLE_TYPE)n, NULL)))
            return (D3DMULTISAMPLE_TYPE)n;
    return D3DMULTISAMPLE_NONE;
}

static void msaa_release(void)
{
    IDirect3DSurface9 **s[] = {&g_host_bb, &g_host_depth, &g_real_bb, &g_ms_bb, &g_ms_depth};
    for (unsigned i = 0; i < sizeof s / sizeof s[0]; i++)
        if (*s[i]) {
            IDirect3DSurface9_Release(*s[i]);
            *s[i] = NULL;
        }
    g_ms_type = D3DMULTISAMPLE_NONE;
}

/* After device creation or a reset (the device's own back buffer and depth are current):
 * pick the game's back buffer and depth, multisampled or not, and make them current. */
static void msaa_setup(void)
{
    D3DMULTISAMPLE_TYPE t = msaa_wanted();
    msaa_release();
    IDirect3DDevice9Ex_GetBackBuffer(g_dev, 0, 0, D3DBACKBUFFER_TYPE_MONO, &g_real_bb);
    if (t != D3DMULTISAMPLE_NONE &&
        SUCCEEDED(IDirect3DDevice9Ex_CreateRenderTarget(g_dev, g_hw, g_hh, D3DFMT_X8R8G8B8, t, 0, FALSE, &g_ms_bb,
                                                         NULL)) &&
        SUCCEEDED(IDirect3DDevice9Ex_CreateDepthStencilSurface(g_dev, g_hw, g_hh, D3DFMT_D24S8, t, 0, FALSE,
                                                                &g_ms_depth, NULL))) {
        g_ms_type = t;
        g_host_bb = g_ms_bb;
        g_host_depth = g_ms_depth;
        IDirect3DSurface9_AddRef(g_host_bb);
        IDirect3DSurface9_AddRef(g_host_depth);
        IDirect3DDevice9Ex_SetRenderTarget(g_dev, 0, g_host_bb);
        IDirect3DDevice9Ex_SetDepthStencilSurface(g_dev, g_host_depth);
        IDirect3DDevice9Ex_Clear(g_dev, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0, depth_value(1.0f), 0);
    }
    else {
        if (g_ms_bb) { /* the depth surface failed */
            IDirect3DSurface9_Release(g_ms_bb);
            g_ms_bb = NULL;
        }
        IDirect3DDevice9Ex_GetRenderTarget(g_dev, 0, &g_host_bb);
        IDirect3DDevice9Ex_GetDepthStencilSurface(g_dev, &g_host_depth);
    }
    log_printf("d3d: anti-aliasing %s (setting %d)\n", g_ms_type ? (g_ms_type == 2 ? "2x MSAA" : g_ms_type == 4 ? "4x MSAA" : "8x MSAA") : "off",
               g_settings.antialiasing);
}

/* The multisampled scene into the device's back buffer (nothing to do with anti-aliasing off). */
static void msaa_resolve(void)
{
    if (g_ms_bb && g_real_bb)
        IDirect3DDevice9Ex_StretchRect(g_dev, g_ms_bb, NULL, g_real_bb, NULL, D3DTEXF_NONE);
}

static HRESULT XBAPI hle_Direct3D_CreateDevice(UINT Adapter, DWORD DeviceType, HWND hFocusWindow, DWORD BehaviorFlags,
                                               XD3DPRESENT_PARAMETERS *pp, void **ppDevice)
{
    D3DPRESENT_PARAMETERS hp;
    HRESULT hr;
    UINT w = pp->BackBufferWidth ? pp->BackBufferWidth : 640, h = pp->BackBufferHeight ? pp->BackBufferHeight : 480;

    (void)Adapter;
    (void)DeviceType;
    (void)hFocusWindow;
    (void)BehaviorFlags;
    log_printf("d3d: CreateDevice %ux%u fmt %02X x%u depth %d/%02X flags %08X msaa %08X refresh %u interval %08X\n", w,
               h, pp->BackBufferFormat, pp->BackBufferCount, pp->EnableAutoDepthStencil, pp->AutoDepthStencilFormat,
               pp->Flags, pp->MultiSampleType, pp->FullScreen_RefreshRateInHz, pp->FullScreen_PresentationInterval);
    if (g_dev) { /* the renderer's Initialize only creates once; Reset handles mode changes */
        *ppDevice = g_xdevice;
        return S_OK;
    }
    g_xw = w;
    g_xh = h;
    g_settings.width = ((int)((float)g_settings.height * settings_aspect_ratio(g_settings.aspect) + 0.5f) + 1) & ~1;
    g_hw = (UINT)g_settings.width;
    g_hh = (UINT)g_settings.height;
    g_sx = (float)g_hw / (float)g_xw;
    g_sy = (float)g_hh / (float)g_xh;
    become_dpi_aware();
    create_window(g_settings.window_height * 4 / 3, g_settings.window_height); /* apply_window sizes it properly */

    if (FAILED(Direct3DCreate9Ex(D3D_SDK_VERSION, &g_d3d))) {
        log_printf("error: Direct3DCreate9Ex failed\n");
        return E_FAIL;
    }
    memset(&hp, 0, sizeof hp);
    hp.BackBufferWidth = g_hw;
    hp.BackBufferHeight = g_hh;
    hp.BackBufferFormat = D3DFMT_X8R8G8B8; /* the game asks for 16-bit R5G6B5; 32-bit avoids banding */
    hp.BackBufferCount = 1;
    /* COPY keeps the back buffer's contents after Present: the boost effect blends the new frame
     * over the previous one (its speed trails); with DISCARD the screen darkened instead. */
    hp.SwapEffect = D3DSWAPEFFECT_COPY;
    hp.hDeviceWindow = g_wnd;
    hp.Windowed = TRUE;
    hp.EnableAutoDepthStencil = pp->EnableAutoDepthStencil;
    hp.AutoDepthStencilFormat = D3DFMT_D24S8;
    hp.PresentationInterval = g_settings.vsync ? D3DPRESENT_INTERVAL_ONE : D3DPRESENT_INTERVAL_IMMEDIATE;
    log_printf("d3d: rendering at %ux%u (game %ux%u), vsync %s\n", g_hw, g_hh, g_xw, g_xh,
               g_settings.vsync ? "on" : "off");
    /* FPU_PRESERVE: D3D9 would otherwise drop the x87 FPU to single precision and change the
     * game's floating-point results (CLAUDE.md). */
    hr = IDirect3D9Ex_CreateDeviceEx(g_d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, g_wnd,
                                     D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE |
                                         D3DCREATE_MULTITHREADED,
                                     &hp, NULL, &g_dev);
    if (FAILED(hr)) {
        log_printf("error: CreateDeviceEx failed (%08lX)\n", hr);
        return hr;
    }
    g_hp = hp;
    smooth_set(g_dev, g_settings.high_frame_rate);

    /* Stand-in Xbox device object: original helpers that still run read fields through it. */
    g_xdevice = (unsigned char *)calloc(1, XDEVICE_SIZE);
    *(void **)(UINT_PTR)D3D_DEVICE_GLOBAL = g_xdevice;
    if (ppDevice)
        *ppDevice = g_xdevice;

    g_backbuffer.Container.Resource.Common = 1 | (XD3DCOMMON_TYPE_SURFACE << XD3DCOMMON_TYPE_SHIFT);
    g_backbuffer.Container.Format = (pp->BackBufferFormat << 8) | (2 << 4);
    g_backbuffer.Container.Size = (w - 1) | ((h - 1) << 12) | (((w * 2 + 63) / 64 - 1) << 24);
    g_depth.Container.Resource.Common = 1 | (XD3DCOMMON_TYPE_SURFACE << XD3DCOMMON_TYPE_SHIFT);
    g_depth.Container.Format = (pp->AutoDepthStencilFormat << 8) | (2 << 4);
    g_depth.Container.Size = g_backbuffer.Container.Size;
    st_render(g_dev, D3DRS_CULLMODE, D3DCULL_NONE);
    st_render(g_dev, D3DRS_LIGHTING, FALSE);
    for (DWORD s = 0; s < 4; s++) {
        st_sampler(g_dev, s, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
        st_sampler(g_dev, s, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
        st_sampler(g_dev, s, D3DSAMP_MIPFILTER, D3DTEXF_LINEAR);
    }
    st_render(g_dev, D3DRS_ZFUNC, depth_func(D3DCMP_LESSEQUAL)); /* until the game sets it */
    { /* screen-space constants for a full-target viewport until SetViewport is called */
        D3DVIEWPORT9 vp = {0, 0, w, h, 0.0f, 1.0f};
        set_screen_constants(&vp);
    }
    g_vconst[VSH_C_SCREEN][0] = 2.0f / (float)w;
    g_vconst[VSH_C_SCREEN][1] = -2.0f / (float)h;
    g_vconst[VSH_C_SCREEN][2] = g_vconst[VSH_C_SCREEN][3] = 1.0f;
    g_tw = w;
    g_th = h;
    g_tsx = g_sx;
    g_tsy = g_sy;
    msaa_setup(); /* the game's back buffer and depth (multisampled with anti-aliasing on) */
    /* no widescreen squeeze yet: 2D programs keep their x scale */
    g_vconst[VSH_C_2D][0] = g_vconst[VSH_C_2D][3] = 1.0f;
    g_vconst[VSH_C_2D][1] = g_vconst[VSH_C_2D][2] = 0.0f;
    log_printf("d3d: Direct3D 9Ex device ready, window %p\n", (void *)g_wnd);
    {
        MenuHost host = {(struct IDirect3DDevice9Ex *)g_dev, g_wnd, present, capture_request, apply_window, change_display};
        menu_init(&host);
    }
    apply_window(); /* full screen, or the window sized for the display scaling */
    widescreen_install();
    return S_OK;
}

static HRESULT XBAPI hle_D3DDevice_Reset(XD3DPRESENT_PARAMETERS *pp)
{
    log_printf("d3d: Reset %ux%u flags %08X (ignored for now)\n", pp->BackBufferWidth, pp->BackBufferHeight,
               pp->Flags);
    return S_OK;
}

static ULONG XBAPI hle_D3DDevice_AddRef(void)
{
    return 2;
}

/* The engine tears down with `while (Release() != 0)` loops, so report the last reference. */
static ULONG XBAPI hle_D3DDevice_Release(void)
{
    log_printf("d3d: D3DDevice_Release (device kept; from %08X)\n", (unsigned)(UINT_PTR)_ReturnAddress());
    return 0;
}

/* Xbox clear flags differ from PC: ZBUFFER 0x01, STENCIL 0x02, TARGET 0xF0 (per channel). */
static HRESULT XBAPI hle_D3DDevice_Clear(DWORD Count, const D3DRECT *pRects, DWORD Flags, D3DCOLOR Color, float Z,
                                         DWORD Stencil)
{
    DWORD f = 0;
    if (Flags & 0xF0)
        f |= D3DCLEAR_TARGET;
    if (Flags & 0x01)
        f |= D3DCLEAR_ZBUFFER;
    if (Flags & 0x02)
        f |= D3DCLEAR_STENCIL;
    {
        SURVEY(5)
        log_printf("survey: Clear count %lu flags %02lX colour %08lX z %.3f (from %08X)\n", Count, Flags, Color,
                   (double)Z, (unsigned)(UINT_PTR)_ReturnAddress());
    }
    if (capture_active())
        capture_printf("clear: count %lu flags %02lX colour %08lX z %.3f%s\n", Count, Flags, Color, (double)Z,
                g_cur_rt ? " -> rt" : "");
    if (!g_dev)
        return S_OK;
    /* The last draw may have been 2D clipped to the middle 4:3 (squeeze_2d), which D3D9 clips a clear to as well:
     * the sides kept their old depth, and what's drawn next was hidden there. The next draw sets its own. */
    if (g_vp_partial)
        IDirect3DDevice9Ex_SetScissorRect(g_dev, &g_vp_rect);
    st_render(g_dev, D3DRS_SCISSORTESTENABLE, g_vp_partial ? TRUE : FALSE);
    if (Count && pRects) {
        D3DRECT r[16];
        if (Count > 16)
            Count = 16;
        for (DWORD i = 0; i < Count; i++) {
            r[i].x1 = (LONG)(pRects[i].x1 * g_tsx);
            r[i].y1 = (LONG)(pRects[i].y1 * g_tsy);
            r[i].x2 = (LONG)(pRects[i].x2 * g_tsx);
            r[i].y2 = (LONG)(pRects[i].y2 * g_tsy);
        }
        return IDirect3DDevice9Ex_Clear(g_dev, Count, r, f, Color, depth_value(Z), Stencil);
    }
    if (g_vp_partial) { /* the Xbox clears the viewport only (split screen: one player's area) */
        D3DRECT r = {g_vp_rect.left, g_vp_rect.top, g_vp_rect.right, g_vp_rect.bottom};
        return IDirect3DDevice9Ex_Clear(g_dev, 1, &r, f, Color, depth_value(Z), Stencil);
    }
    return IDirect3DDevice9Ex_Clear(g_dev, 0, NULL, f, Color, depth_value(Z), Stencil);
}

/* ------------------------------------------------------------------ vertical blank and Swap */

/* Emulated vertical blank on a fixed time grid (60 Hz, or 50 Hz without PAL60). Two threads
 * wait on it in JSRF: the game thread in Swap (presentation interval ONE) and CRI ADX's server
 * thread, which loops on BlockUntilVerticalBlank (0x13BC70) and decodes audio once per vblank.
 * Each waiter waits for the next boundary on its own; the game's vblank callback (if any) runs
 * once per elapsed vblank, under a lock, on whichever thread notices first. */
static LARGE_INTEGER g_qpf;
/* The grid: vblank n is at g_vb_start + n * g_vb_period (QPC ticks). 60 Hz from the start; the
 * frame pacing below moves it onto the display's own refresh when it can. */
static volatile double g_vb_start, g_vb_period;
static ULONG g_vblank_count;
static CRITICAL_SECTION g_vblank_lock;
static void *g_vblank_callback;
static INIT_ONCE g_vblank_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK vblank_init(PINIT_ONCE once, PVOID param, PVOID *ctx)
{
    (void)once;
    (void)param;
    (void)ctx;
    InitializeCriticalSection(&g_vblank_lock);
    capture_init();
    {
        LARGE_INTEGER now;
        QueryPerformanceFrequency(&g_qpf);
        QueryPerformanceCounter(&now);
        g_vb_start = (double)now.QuadPart;
        g_vb_period = (double)g_qpf.QuadPart / 60.0; /* always PAL60 (kernel/hal.c) */
    }
    return TRUE;
}

/* More than a second of vblanks nobody has counted: the whole process was stopped (a Steam Deck
 * or laptop asleep), since CRI ADX's vblank thread counts them all the time otherwise, even with
 * the ReJet menu open. Catching up ran the game's vblank callback thousands of times in one go,
 * a stutter on waking; instead the grid moves on and the count continues from the next vblank. */
#define VBLANK_GAP 60

static ULONG vblank_now(void)
{
    LARGE_INTEGER now;
    ULONG n;
    InitOnceExecuteOnce(&g_vblank_once, vblank_init, NULL, NULL);
    QueryPerformanceCounter(&now);
    n = (ULONG)(((double)now.QuadPart - g_vb_start) / g_vb_period);
    if (g_vblank_count && n > g_vblank_count + VBLANK_GAP) {
        EnterCriticalSection(&g_vblank_lock);
        n = (ULONG)(((double)now.QuadPart - g_vb_start) / g_vb_period);
        if (n > g_vblank_count + VBLANK_GAP) {
            log_printf("d3d: %lu vblanks missed (the system was asleep?); continuing from the next\n",
                       n - g_vblank_count);
            g_vb_start += (double)(n - g_vblank_count - 1) * g_vb_period;
            n = g_vblank_count + 1;
        }
        LeaveCriticalSection(&g_vblank_lock);
    }
    return n;
}

static void run_vblank_callbacks(void)
{
    ULONG now = vblank_now();
    EnterCriticalSection(&g_vblank_lock);
    while (g_vblank_count < now) {
        g_vblank_count++;
        if (g_vblank_callback) {
            LONGLONG t0 = perf_now();
            ((void(__cdecl *)(void *))g_vblank_callback)(NULL);
            perf_end(PERF_VBCB, t0);
        }
    }
    LeaveCriticalSection(&g_vblank_lock);
}

/* Wait for the next vertical blank boundary. This must really sleep: CRI ADX raises its vblank
 * thread's priority, and a spinning wait (Sleep(0)) at that priority starved the normal-priority
 * threads XAudio2 needs, so CreateMasteringVoice never returned and the process could not exit.
 * Each waiting thread sleeps on its own high-resolution waitable timer until the boundary. */
static __declspec(thread) HANDLE t_vblank_timer;

/* Sleep until vertical blank number `target` on the grid (g_vb_start, g_vb_period). */
static void wait_vblank_until(ULONG target)
{
    LARGE_INTEGER now, due;
    int held;
    run_vblank_callbacks();
    if (!t_vblank_timer) {
        t_vblank_timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        if (!t_vblank_timer) /* older Windows: a normal timer (about 1 ms resolution with timeBeginPeriod) */
            t_vblank_timer = CreateWaitableTimerW(NULL, FALSE, NULL);
    }
    held = adx_wait_begin(); /* CRI ADX's vblank thread waits here holding its lock (adx_lock.c) */
    for (;;) {
        LONGLONG boundary = (LONGLONG)ceil(g_vb_start + (double)target * g_vb_period);
        QueryPerformanceCounter(&now);
        if (now.QuadPart >= boundary) {
            InterlockedExchangeAdd64(&g_perf_ticks[PERF_LATE], now.QuadPart - boundary);
            InterlockedIncrement(&g_perf_calls[PERF_LATE]);
            break;
        }
        /* relative due time in 100 ns units (negative) */
        due.QuadPart = -(LONGLONG)((boundary - now.QuadPart) * 10000000 / g_qpf.QuadPart);
        if (due.QuadPart == 0 || !t_vblank_timer || !SetWaitableTimer(t_vblank_timer, &due, 0, NULL, NULL, FALSE))
            Sleep(1);
        else
            WaitForSingleObject(t_vblank_timer, INFINITE);
    }
    adx_wait_end(held);
    run_vblank_callbacks();
}

static void wait_vblank(void)
{
    wait_vblank_until(vblank_now() + 1);
}

/* Frame pacing for Swap. Each frame is due at the vblank after the previous one. A frame that
 * misses its vblank by less than a frame is shown straight away and the next one is due at the
 * following vblank, as before: the cadence holds and the game still makes 60 frames a second.
 * Waiting for the next vblank instead (as BlockUntilVerticalBlank does) turned every frame that
 * was a fraction of a millisecond late into a 33 ms stutter, and on a lightly loaded PC the CPU
 * clock drops often enough to make that happen several times a minute. More than a frame late
 * (loading): start a new cadence at the next vblank. */
static ULONG g_swap_due; /* the vblank the next frame is due at; 0 = none yet */

/* Frame pacing on the display. A fixed 60 Hz grid drifts against the monitor's own refresh
 * (59.94 Hz is common), so every few seconds a 60 Hz display showed one frame twice and skipped
 * the next, and a 240 Hz one showed a frame for 3 or 5 refreshes instead of 4. When the refresh
 * is a whole multiple of 60 (within 0.5%), the grid runs at the display's rate (every k-th
 * refresh) and in its phase: each frame is due half a refresh before a vblank, far from the
 * compositor's deadline either way, or on a fast display 3 ms (at most 3/4 of a refresh): at 240 Hz half
 * was 2 ms, and a card saving power can take up to 4 for the copy to a window (gputime.c, 2026-12-29). The phase is nudged at most 0.2 ms a frame, and a new period
 * keeps the vblank count continuous (the game and CRI ADX count vblanks). Other refresh rates
 * (144, 165 Hz) can't divide evenly and keep the 60 Hz grid. While a G-Sync or FreeSync display follows the game, its
 * readings wander (pacekit.h): the grid then runs on as it was. REJET_PACING=60 forces the 60 Hz grid. */
static int g_pacing = -1; /* -1 not decided yet, 0 the 60 Hz grid, 1 on the display */
static double g_disp_period, g_disp_vblank;
static UINT g_disp_hz; /* its mode's; 0 = not known yet */
static double g_pacing_err_sum;
static ULONG g_pacing_err_n;

static void set_vblank_period(double period, double now)
{
    if (period > 0 && fabs(period - g_vb_period) > 0.5) {
        double count = (now - g_vb_start) / g_vb_period; /* the same count at the new rate */
        g_vb_period = period;
        g_vb_start = now - count * period;
    }
}

static void pacing_sync(void)
{
    static int forced = -1, held;
    static ULONG calls;
    LARGE_INTEGER now;
    if (g_dev && calls % 30 == 0) {
        D3DDISPLAYMODE mode = {0};
        IDirect3DDevice9Ex_GetDisplayMode(g_dev, 0, &mode);
        g_disp_hz = mode.RefreshRate;
    }
    if (forced < 0) {
        forced = env_long("REJET_PACING", 0) == 60;
        if (forced)
            log_printf("pacing: fixed 60 Hz (REJET_PACING=60)\n");
    }
    calls++;
    if (forced)
        return;
    QueryPerformanceCounter(&now);
    if (calls % 30 == 1) { /* the display's timing, twice a second */
        DWM_TIMING_INFO ti;
        memset(&ti, 0, sizeof ti);
        ti.cbSize = sizeof ti;
        if (SUCCEEDED(DwmGetCompositionTimingInfo(NULL, &ti)) && ti.qpcRefreshPeriod) {
            static PaceReadings seen;
            static int wandered;
            const double hz = (double)g_qpf.QuadPart / (double)ti.qpcRefreshPeriod;
            held = !pace_reading(&seen, hz, g_disp_hz);
            if (held && !wandered++)
                log_printf("pacing: the display reads %.3f Hz, its mode %u (G-Sync or FreeSync?): readings like it are left out\n",
                           hz, g_disp_hz);
            if (!held) {
                const int k = pace_refreshes(hz), lock = k != 0;
                if (lock != g_pacing)
                    log_printf(lock ? "pacing: on the display (%.3f Hz, every %d refresh%s)\n"
                                    : "pacing: 60 Hz grid (display %.3f Hz isn't a multiple of 60)\n",
                               hz, k, k == 1 ? "" : "es");
                g_pacing = lock;
                g_disp_period = (double)ti.qpcRefreshPeriod;
                g_disp_vblank = (double)ti.qpcVBlank;
                set_vblank_period(lock ? k * g_disp_period : (double)g_qpf.QuadPart / 60.0, (double)now.QuadPart);
            }
        }
    }
    if (g_pacing == 1 && g_swap_due && !held) { /* due `lead` before a display vblank */
        double half = 0.5 * g_disp_period, three = 0.003 * (double)g_qpf.QuadPart;
        double lead = fmax(half, fmin(0.75 * g_disp_period, three));
        double due = g_vb_start + (double)g_swap_due * g_vb_period;
        double err = fmod(due + lead - g_disp_vblank, g_disp_period);
        double step = (double)g_qpf.QuadPart * 0.0002;
        if (err < 0)
            err += g_disp_period;
        if (err > 0.5 * g_disp_period)
            err -= g_disp_period;
        g_pacing_err_sum += fabs(err);
        g_pacing_err_n++;
        g_vb_start -= err > step ? step : err < -step ? -step : err;
        if (g_pacing_err_n == 3600) { /* about a minute */
            log_printf("pacing: average phase error %.3f ms\n",
                       g_pacing_err_sum / g_pacing_err_n * 1000.0 / (double)g_qpf.QuadPart);
            g_pacing_err_sum = 0;
            g_pacing_err_n = 0;
        }
    }
}

/* The graffiti warning at start-up ("Graffiti is art. However...") can't be skipped in the
 * original, unlike the logo movies around it. ReJet recognises its picture (texture content
 * name, as for HD replacements) and, when Start or A is pressed while it shows, stops waiting
 * for vblanks until it is gone: the game's own frame-counted timer runs out in a moment and the
 * game carries on as normal. */
#define WARNING_IMAGE 0xC2BC81234870958Aull
static ULONG g_warning_frame;    /* the last frame that drew the warning (0 = not yet) */
static int g_warning_state;      /* 0 waiting for it, 1 skipping it, 2 done with it */

static void warning_check_draw(void)
{
    if (g_warning_state < 2 && g_textures[0] && tex_name(g_textures[0]) == WARNING_IMAGE)
        g_warning_frame = g_frame ? g_frame : 1;
}

static int skip_pressed(void)
{
    for (DWORD i = 0; i < 4; i++) {
        XINPUT_GAMEPAD g;
        if (pads_read(i, &g) && (g.wButtons & (XINPUT_GAMEPAD_START | XINPUT_GAMEPAD_A)))
            return 1;
    }
    return GetForegroundWindow() == g_wnd &&
           ((GetAsyncKeyState(VK_RETURN) | GetAsyncKeyState(VK_SPACE) | GetAsyncKeyState('Z')) & 0x8000);
}

/* 1 = skipping the warning: don't wait for this frame or show it (padkit_warning). */
static int warning_skip(void)
{
    static ULONG skipped, since; /* frames skipped, and from which frame and vblank, for the log */
    int showing = g_warning_frame && g_frame - g_warning_frame <= 2, was = g_warning_state;
    if (g_warning_state == 2)
        return 0;
    static int automatic = -1; /* REJET_SKIPWARNING=1: always, without a press (debugging) */
    if (automatic < 0)
        automatic = env_present("REJET_SKIPWARNING");
    int skipping = padkit_warning(&g_warning_state, showing, showing && (automatic || skip_pressed()));
    if (was == 0 && g_warning_state == 1) {
        since = vblank_now();
        log_printf("d3d: skipping the graffiti warning\n");
    }
    if (skipping)
        skipped++;
    if (was == 1 && g_warning_state == 2) {
        log_printf("d3d: graffiti warning skipped: %lu frames in %lu vblanks\n", skipped, vblank_now() - since);
        g_swap_due = 0; /* a new cadence from here */
    }
    return skipping;
}

/* Textures ahead of their first draw, in the time this frame waits for its moment (if it isn't late). A loading screen
 * may come up to four frames late for them: the game makes many just before the area shows, where the same wait would
 * be a freeze with everything moving. */
#define LOADING_DRAWS 8 /* a loading or black screen draws 0 to 4 things */
#define LOADING_LATE 4
static void prepare_textures(void)
{
    const int loading = g_frame_draws <= LOADING_DRAWS;
    const ULONG now = vblank_now();
    const ULONG target = (now < g_swap_due ? g_swap_due : now + 1) + (loading ? LOADING_LATE : 0); /* as wait_swap will choose */
    if (now == g_swap_due && g_swap_due && !loading)
        return;
    tex_prepare((IDirect3DDevice9 *)g_dev, (LONGLONG)(g_vb_start + (double)target * g_vb_period -
                                                      0.003 * (double)g_qpf.QuadPart), loading);
}

/* Returns 1 when the frame isn't to be shown (skipping the warning). */
static int wait_swap(void)
{
    adx_stress_frame();
    ULONG now;
    if (warning_skip())
        return 1;
    pacing_sync();
    now = vblank_now();
    if (g_swap_due && now < g_swap_due) /* on time: wait for it */
        wait_vblank_until(g_swap_due);
    else if (g_swap_due && now == g_swap_due) /* late by less than a frame: show it now */
        run_vblank_callbacks();
    else { /* the first frame, or a long one: a new cadence */
        g_swap_due = now + 1;
        wait_vblank_until(g_swap_due);
    }
    g_swap_due++;
    return 0;
}

static void XBAPI hle_D3DDevice_BlockUntilVerticalBlank(void)
{
    wait_vblank();
}

static void XBAPI hle_D3DDevice_SetVerticalBlankCallback(void *cb)
{
    vblank_now();
    EnterCriticalSection(&g_vblank_lock);
    g_vblank_callback = cb;
    LeaveCriticalSection(&g_vblank_lock);
    log_printf("d3d: vertical blank callback %p\n", cb);
}

/* A window-sized frame for a picture that doesn't fill the window (issue 5). Presenting the
 * render-sized back buffer with a destination rectangle ran in slow motion under Proton on the
 * Steam Deck, and the bars around it, painted with GDI, never reached DXVK's Vulkan swap chain,
 * so they kept old screens. Instead: an additional swap chain the size of the window, cleared
 * black, with the picture copied into its middle. Presenting it doesn't touch the device's own
 * back buffer, so the boost trails (which read it back) are unaffected. */
static IDirect3DSwapChain9 *g_win_sc;
static IDirect3DSurface9 *g_win_bb;
static LONG g_win_w, g_win_h;
static UINT g_win_interval;
static int g_win_failed;

static void winframe_release(void)
{
    if (g_win_bb)
        IDirect3DSurface9_Release(g_win_bb);
    if (g_win_sc)
        IDirect3DSwapChain9_Release(g_win_sc);
    g_win_bb = NULL;
    g_win_sc = NULL;
    g_win_w = g_win_h = 0;
}

static int winframe_ready(LONG cw, LONG ch)
{
    D3DPRESENT_PARAMETERS p = g_hp;
    HRESULT hr;
    if (g_win_sc && g_win_w == cw && g_win_h == ch && g_win_interval == g_hp.PresentationInterval)
        return 1;
    winframe_release();
    if (g_win_failed)
        return 0;
    p.BackBufferWidth = (UINT)cw;
    p.BackBufferHeight = (UINT)ch;
    p.BackBufferCount = 1;
    p.SwapEffect = D3DSWAPEFFECT_DISCARD; /* cleared and filled every frame */
    p.MultiSampleType = D3DMULTISAMPLE_NONE;
    p.MultiSampleQuality = 0;
    p.EnableAutoDepthStencil = FALSE;
    p.hDeviceWindow = g_wnd;
    p.Windowed = TRUE;
    hr = IDirect3DDevice9Ex_CreateAdditionalSwapChain(g_dev, &p, &g_win_sc);
    if (SUCCEEDED(hr))
        hr = IDirect3DSwapChain9_GetBackBuffer(g_win_sc, 0, D3DBACKBUFFER_TYPE_MONO, &g_win_bb);
    if (FAILED(hr)) {
        log_printf("d3d: window-sized frame %ldx%ld failed (%08lX); presenting with a rectangle\n", cw, ch, hr);
        winframe_release();
        g_win_failed = 1; /* don't retry every frame */
        return 0;
    }
    g_win_w = cw;
    g_win_h = ch;
    g_win_interval = g_hp.PresentationInterval;
    log_printf("d3d: picture %ux%u in a %ldx%ld window: presenting a window-sized frame\n", g_hw, g_hh, cw, ch);
    return 1;
}

/* Present into the window keeping the render's aspect ratio (black bars around it). */
static void present(void)
{
    RECT c, d;
    if (menu_is_open()) {
        smooth_drop();
        capture_menu_shot();
        capture_f12_screenshot(); /* the menu presents here too, so F12 captures it */
    }
    LONG cw, ch;
    static LONG last_cw, last_ch;
    GetClientRect(g_wnd, &c);
    cw = c.right - c.left;
    ch = c.bottom - c.top;
    if (cw != last_cw || ch != last_ch) { /* resized: repaint the bars around the picture black */
        last_cw = cw;
        last_ch = ch;
        InvalidateRect(g_wnd, NULL, TRUE);
    }
    if (cw <= 0 || ch <= 0) {
        IDirect3DDevice9Ex_PresentEx(g_dev, NULL, NULL, NULL, NULL, 0);
        return;
    }
    if (!ws_fit(cw, ch, g_hw, g_hh, &d) && g_real_bb && winframe_ready(cw, ch)) {
        IDirect3DDevice9Ex_ColorFill(g_dev, g_win_bb, NULL, D3DCOLOR_XRGB(0, 0, 0));
        IDirect3DDevice9Ex_StretchRect(g_dev, g_real_bb, NULL, g_win_bb, &d, D3DTEXF_LINEAR);
        IDirect3DSwapChain9_Present(g_win_sc, NULL, NULL, NULL, NULL, 0);
        return;
    }
    if (g_win_sc) /* fills the window again: back to the device's own present */
        winframe_release();
    IDirect3DDevice9Ex_PresentEx(g_dev, NULL, &d, NULL, NULL, 0);
}

/* Swap(Flags): 0 = present at the next vblank. The engine also uses 2 (present and keep the
 * old front buffer readable, for its screenshot path 0x14DBC0) and 4 (0x14DB80). */
static void probe_report(void);

/* Starts the card on everything drawn so far (Direct3D 9 collects commands until it's asked). Doesn't wait for it. */
static void send_to_card(void)
{
    static IDirect3DQuery9 *q;
    static int failed;
    if (!q && !failed)
        failed = FAILED(IDirect3DDevice9Ex_CreateQuery(g_dev, D3DQUERYTYPE_EVENT, &q));
    if (q) {
        BOOL done;
        IDirect3DQuery9_Issue(q, D3DISSUE_END);
        IDirect3DQuery9_GetData(q, &done, sizeof done, D3DGETDATA_FLUSH);
    }
}

/* Sleeps until half a frame after the vblank this frame was due at; 0 if that has gone. */
static int wait_half_frame(void)
{
    const LONGLONG at = (LONGLONG)(g_vb_start + ((double)g_swap_due - 0.5) * g_vb_period);
    LARGE_INTEGER now, due;
    QueryPerformanceCounter(&now);
    if (now.QuadPart >= at)
        return 0;
    for (; now.QuadPart < at; QueryPerformanceCounter(&now)) {
        due.QuadPart = -(LONGLONG)((at - now.QuadPart) * 10000000 / g_qpf.QuadPart);
        if (!due.QuadPart || !t_vblank_timer || !SetWaitableTimer(t_vblank_timer, &due, 0, NULL, NULL, FALSE))
            Sleep(0);
        else
            WaitForSingleObject(t_vblank_timer, INFINITE);
    }
    return 1;
}

/* High frame rate mode (smooth.h). Not in split screen: each view has a camera of its own. A machine that can't draw
 * both pictures in time has the game's own frames for a while: even at 60 is better than uneven above it. */
#define HFR_LATE 10   /* this many late frames ... */
#define HFR_SPAN 600  /* ... in so many, and it rests for as long */
#define HFR_PAUSE 30  /* vblanks without a frame: the menu or loading. The card is slow for a moment after (up to 16 late */
#define HFR_SETTLE 120 /* frames in 17 as the mode was switched on, 2027-01-02), so these frames don't count */
static ULONG g_hfr_rest;  /* until this frame */
static ULONG g_hfr_extra; /* pictures shown between frames */

int d3d_hfr_display(unsigned *hz)
{
    *hz = g_disp_hz;
    return pace_doubles(g_disp_hz);
}

unsigned long d3d_hfr_extra(void)
{
    return g_hfr_extra;
}

static int hfr_running(void)
{
    return smooth_is_set() && pace_doubles(g_disp_hz) && g_frame >= g_hfr_rest && !d3d_split_screen();
}

static int hfr_halfway(void)
{
    static ULONG span, last, settled;
    static int misses;
    const ULONG now = vblank_now();
    const int late = g_swap_due && now >= g_swap_due;
    if (now - last > HFR_PAUSE)
        settled = g_frame + HFR_SETTLE;
    last = now;
    if (!hfr_running()) {
        smooth_drop();
        return 0;
    }
    if (g_frame - span >= HFR_SPAN)
        span = g_frame, misses = 0;
    if (late && g_frame >= settled && g_frame_draws > LOADING_DRAWS && ++misses >= HFR_LATE) {
        log_printf("smooth: %d late frames in %lu: resting\n", misses, g_frame - span);
        g_hfr_rest = g_frame + HFR_SPAN;
        misses = 0;
    }
    return g_real_bb && smooth_halfway(g_real_bb, late);
}

static DWORD XBAPI hle_D3DDevice_Swap(DWORD Flags)
{
    LONGLONG t0;
    int hidden, halfway = 0;
    perf_frame(g_frame, g_frame_draws);
    /* The frame is finished and sent to the card before the wait, so that only the copy to the window is left when it's
     * due. Resolving and drawing the HUD after the wait took a card saving power (a 4070 Ti at 400 MHz) 1 to 6 ms, a
     * different time each frame: on a 240 Hz display up to a third of the frames showed for 3 or 5 refreshes instead of
     * 4, with every Present on time (2026-12-29, gputime.c). */
    t0 = perf_now();
    if (g_dev && g_in_scene) {
        IDirect3DDevice9Ex_EndScene(g_dev);
        g_in_scene = 0;
    }
    msaa_resolve(); /* everything below reads the device's back buffer */
    if (capture_active())
        probe_report();
    photo_before_overlay(); /* a photo: the game's picture alone */
    capture_before_overlay(); /* before Present: the back buffer still holds this frame */
    if (g_dev) {
        menu_frame(g_frame_draws); /* splash, messages, FPS; runs the menu (game paused) when opened */
        capture_after_overlay();
        halfway = hfr_halfway();
        send_to_card();
    }
    perf_end(PERF_PRESENT, t0);
    if (g_dev)
        prepare_textures();
    hidden = wait_swap(); /* presentation interval ONE */
    perf_wait_done();
    t0 = perf_now();
    if (g_dev) {
        g_frame_draws = 0;
        if (!hidden) { /* gputime: when the card finishes it (REJET_PERFLOG) */
            gputime_before_present(g_dev, g_frame, g_vb_start + (double)(g_swap_due - 1) * g_vb_period, g_disp_period,
                                   g_disp_vblank);
            present();
            gputime_after_present(g_dev);
        }
        if (halfway) { /* that was the picture halfway here, and this is the frame */
            smooth_whole(g_real_bb);
            if (!hidden) {
                send_to_card();
                wait_half_frame();
                present();
                g_hfr_extra++;
            }
        }
    }
    perf_end(PERF_PRESENT, t0);
    tex_new_frame();
    st_forget(); /* the overlay and captures have drawn; and a slip lasts a frame at most */
    g_frame++;
    free_finished();
    if (g_dev && hfr_running())
        smooth_frame_begin();
    if (g_frame <= 3 || g_frame % 600 == 0) {
        log_printf("d3d: frame %lu at vblank %lu (Swap flags %lX), draws %lu (untextured %lu), skipped %lu\n", g_frame,
                   vblank_now(), Flags, g_draws, g_untextured, g_skipped);
        g_draws = g_skipped = g_untextured = 0;
    }
    return g_frame;
}

/* ------------------------------------------------------------------ resources */

static unsigned bits_per_pixel(uint32_t xfmt)
{
    switch (xfmt) {
    case XD3DFMT_L8: case XD3DFMT_AL8: case XD3DFMT_P8: case XD3DFMT_LIN_L8: case XD3DFMT_A8:
    case XD3DFMT_LIN_AL8: case XD3DFMT_LIN_A8:
        return 8;
    case XD3DFMT_DXT1:
        return 4;
    case XD3DFMT_DXT2: case XD3DFMT_DXT4:
        return 8;
    case XD3DFMT_A8R8G8B8: case XD3DFMT_X8R8G8B8: case XD3DFMT_LIN_A8R8G8B8: case XD3DFMT_LIN_X8R8G8B8:
    case XD3DFMT_D24S8: case XD3DFMT_F24S8: case XD3DFMT_LIN_D24S8:
        return 32;
    default:
        return 16;
    }
}

static int is_linear_format(uint32_t f)
{
    return f == XD3DFMT_LIN_A8R8G8B8 || f == XD3DFMT_LIN_X8R8G8B8 || f == XD3DFMT_LIN_R5G6B5 ||
           f == XD3DFMT_LIN_A1R5G5B5 || f == XD3DFMT_LIN_A4R4G4B4 || f == XD3DFMT_LIN_L8 || f == XD3DFMT_LIN_A8 ||
           f == XD3DFMT_LIN_AL8 || f == XD3DFMT_LIN_A8L8 || f == XD3DFMT_LIN_X1R5G5B5 ||
           f == XD3DFMT_LIN_D24S8 || f == XD3DFMT_LIN_D16;
}

static int is_dxt(uint32_t xfmt)
{
    return xfmt == XD3DFMT_DXT1 || xfmt == XD3DFMT_DXT2 || xfmt == XD3DFMT_DXT4;
}

/* Bytes of one mip level (DXT: 4x4 blocks). */
static unsigned level_size(uint32_t xfmt, unsigned w, unsigned h, unsigned d)
{
    if (is_dxt(xfmt)) {
        unsigned bw = (w + 3) / 4, bh = (h + 3) / 4;
        return bw * bh * (xfmt == XD3DFMT_DXT1 ? 8 : 16) * d;
    }
    return w * h * d * bits_per_pixel(xfmt) / 8;
}

static unsigned log2u(unsigned v)
{
    unsigned n = 0;
    while ((1u << n) < v)
        n++;
    return n;
}

/* Resource headers ReJet made: their own address follows them, so a header the game copied (flags and all) is never
 * taken for one and freed. */
static void *new_header(size_t size)
{
    unsigned char *h = (unsigned char *)calloc(1, size + sizeof(void *));
    if (h)
        *(void **)(h + size) = h;
    return h;
}

static unsigned resource_type(const XD3DResource *r)
{
    return (r->Common & XD3DCOMMON_TYPE_MASK) >> XD3DCOMMON_TYPE_SHIFT;
}

static int made_here(const XD3DResource *r)
{
    unsigned type = resource_type(r);
    size_t size = type == XD3DCOMMON_TYPE_SURFACE ? sizeof(XD3DSurface)
                  : type == XD3DCOMMON_TYPE_TEXTURE ? sizeof(XD3DPixelContainer) : sizeof(XD3DResource);
    return (r->Common & XD3DCOMMON_D3DCREATED) && *(void *const *)((const unsigned char *)r + size) == (const void *)r;
}

static void *alloc_data(SIZE_T bytes)
{
    mem_add(MEM_CREATED, 1);
    mem_add(MEM_CREATED_BYTES, (LONG)bytes);
    return VirtualAlloc(NULL, bytes ? bytes : 1, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
}

/* An Xbox-layout texture (2D, volume or cube) with its data in game-visible memory. */
static XD3DPixelContainer *make_texture(UINT Width, UINT Height, UINT Depth, UINT Levels, DWORD Format, int volume,
                                        int cube)
{
    XD3DPixelContainer *t = (XD3DPixelContainer *)new_header(sizeof *t);
    unsigned levels = Levels ? Levels : log2u(Width > Height ? Width : Height) + 1, total = 0;
    unsigned faces = cube ? 6 : 1;
    unsigned w = Width, h = Height, d = Depth ? Depth : 1;

    for (unsigned l = 0; l < levels; l++) {
        total += level_size(Format, w, h, d);
        w = w > 1 ? w / 2 : 1;
        h = h > 1 ? h / 2 : 1;
        d = d > 1 ? d / 2 : 1;
    }
    total *= faces;
    if (is_linear_format(Format)) /* rows are padded to a 64-byte pitch */
        total = ((Width * bits_per_pixel(Format) / 8 + 63) & ~63u) * Height;
    t->Resource.Common = 1 | (XD3DCOMMON_TYPE_TEXTURE << XD3DCOMMON_TYPE_SHIFT) | XD3DCOMMON_D3DCREATED;
    t->Resource.Data = (uint32_t)(UINT_PTR)alloc_data(total);
    t->Format = (Format << 8) | ((volume ? 3u : 2u) << 4) | (levels << 16) | (log2u(Width) << 20) |
                (log2u(Height) << 24) | (log2u(Depth ? Depth : 1) << 28) | (cube ? XFMT_CUBEMAP : 0);
    if (is_linear_format(Format)) {
        unsigned pitch = (Width * bits_per_pixel(Format) / 8 + 63) & ~63u;
        t->Format &= ~0xFFF00000u;
        t->Size = (Width - 1) | ((Height - 1) << 12) | ((pitch / 64 - 1) << 24);
    }
    {
        SURVEY(40)
        log_printf("survey: texture %ux%ux%u levels %u fmt %02lX%s -> %p data %08X bytes %u (from %08X)\n", Width,
                   Height, Depth, Levels, Format, volume ? " volume" : cube ? " cube" : "", (void *)t, t->Resource.Data,
                   total, (unsigned)(UINT_PTR)_ReturnAddress());
    }
    return t;
}

static HRESULT XBAPI hle_D3DDevice_CreateTexture(UINT Width, UINT Height, UINT Levels, DWORD Usage, DWORD Format,
                                                 DWORD Pool, XD3DPixelContainer **ppTexture)
{
    (void)Usage;
    (void)Pool;
    *ppTexture = make_texture(Width, Height, 1, Levels, Format, 0, 0);
    tex_expect(*ppTexture);
    return S_OK;
}

static HRESULT XBAPI hle_D3DDevice_CreateVolumeTexture(UINT Width, UINT Height, UINT Depth, UINT Levels, DWORD Usage,
                                                       DWORD Format, DWORD Pool, XD3DPixelContainer **ppVolumeTexture)
{
    (void)Usage;
    (void)Pool;
    *ppVolumeTexture = make_texture(Width, Height, Depth, Levels, Format, 1, 0);
    return S_OK;
}

/* Byte offset of mip level `level` (and cube face) inside a texture's data. */
static unsigned level_offset(const XD3DPixelContainer *t, unsigned face, unsigned level, unsigned *w_out,
                             unsigned *h_out)
{
    uint32_t f = XFMT_FORMAT(t->Format);
    unsigned w = t->Size ? XSIZE_WIDTH(t->Size) : 1u << XFMT_USIZE(t->Format);
    unsigned h = t->Size ? XSIZE_HEIGHT(t->Size) : 1u << XFMT_VSIZE(t->Format);
    unsigned levels = XFMT_MIPMAPS(t->Format) ? XFMT_MIPMAPS(t->Format) : 1, face_size = 0, off = 0;
    unsigned lw = w, lh = h;
    for (unsigned l = 0; l < levels; l++) {
        face_size += level_size(f, lw, lh, 1);
        lw = lw > 1 ? lw / 2 : 1;
        lh = lh > 1 ? lh / 2 : 1;
    }
    off = face * face_size;
    for (unsigned l = 0; l < level; l++) {
        off += level_size(f, w, h, 1);
        w = w > 1 ? w / 2 : 1;
        h = h > 1 ? h / 2 : 1;
    }
    *w_out = w;
    *h_out = h;
    return off;
}

static XD3DSurface *make_surface(XD3DPixelContainer *parent, unsigned face, unsigned level)
{
    XD3DSurface *s = (XD3DSurface *)new_header(sizeof *s);
    unsigned w, h, off = level_offset(parent, face, level, &w, &h);
    s->Container.Resource.Common = 1 | (XD3DCOMMON_TYPE_SURFACE << XD3DCOMMON_TYPE_SHIFT) | XD3DCOMMON_D3DCREATED;
    s->Container.Resource.Data = parent->Resource.Data + off;
    s->Container.Format = (parent->Format & 0x0000FFFFu & ~XFMT_CUBEMAP) | (log2u(w) << 20) | (log2u(h) << 24);
    s->Container.Size = parent->Size;
    s->Parent = parent;
    parent->Resource.Common++;
    return s;
}

static HRESULT XBAPI hle_D3DTexture_GetSurfaceLevel(XD3DPixelContainer *Texture, UINT Level, XD3DSurface **ppSurface)
{
    *ppSurface = make_surface(Texture, 0, Level);
    return S_OK;
}

static ULONG XBAPI hle_D3DResource_Release(XD3DResource *Resource);

/* CreateImageSurface (0x18D710 jumps to 0x18F2C0, ret 16). */
static HRESULT XBAPI hle_D3DDevice_CreateImageSurface(UINT Width, UINT Height, DWORD Format, XD3DSurface **ppSurface)
{
    XD3DPixelContainer *t = make_texture(Width, Height, 1, 1, Format, 0, 0);
    *ppSurface = make_surface(t, 0, 0);
    hle_D3DResource_Release(&t->Resource); /* only the surface holds it */
    return S_OK;
}

typedef struct XLockedRect {
    INT Pitch;
    void *pBits;
} XLockedRect;

static void rt_read_back(DWORD data);

static HRESULT lock_surface(XD3DPixelContainer *c, XLockedRect *pLockedRect, const RECT *pRect)
{
    uint32_t f = XFMT_FORMAT(c->Format);
    unsigned w = c->Size ? XSIZE_WIDTH(c->Size) : 1u << XFMT_USIZE(c->Format);
    unsigned pitch = c->Size ? XSIZE_PITCH(c->Size) : (is_dxt(f) ? (w / 4) * (f == XD3DFMT_DXT1 ? 8 : 16)
                                                                   : w * bits_per_pixel(f) / 8);
    unsigned char *bits = (unsigned char *)(UINT_PTR)c->Resource.Data;
    rt_read_back(c->Resource.Data); /* what the GPU drew there, for the CPU */
    if (!bits) { /* back buffer / depth: no CPU copy yet */
        static unsigned char scratch[2048 * 2048 * 4];
        TODO_ONCE("LockRect on a device surface (returns scratch memory)");
        bits = scratch;
    }
    if (pRect && !is_dxt(f))
        bits += pRect->top * pitch + pRect->left * bits_per_pixel(f) / 8;
    pLockedRect->Pitch = (INT)pitch;
    pLockedRect->pBits = bits;
    return S_OK;
}

static HRESULT XBAPI hle_D3DSurface_LockRect(XD3DSurface *Surface, XLockedRect *pLockedRect, const RECT *pRect,
                                             DWORD Flags)
{
    (void)Flags;
    return lock_surface(&Surface->Container, pLockedRect, pRect);
}

static HRESULT XBAPI hle_D3DTexture_LockRect(XD3DPixelContainer *Texture, UINT Level, XLockedRect *pLockedRect,
                                             const RECT *pRect, DWORD Flags)
{
    XD3DPixelContainer level;
    unsigned w, h, off = level_offset(Texture, 0, Level, &w, &h);
    (void)Flags;
    level = *Texture;
    level.Resource.Data += off;
    level.Format = (Texture->Format & 0x000FFFFFu) | (log2u(w) << 20) | (log2u(h) << 24);
    return lock_surface(&level, pLockedRect, pRect);
}

typedef struct XLockedBox {
    INT RowPitch;
    INT SlicePitch;
    void *pBits;
} XLockedBox;

/* Volume textures: levels are stored one after another, each a stack of depth slices.
 * (0x18F120 jumps to 0x193DA0, ret 20.) */
static HRESULT XBAPI hle_D3DVolumeTexture_LockBox(XD3DPixelContainer *Volume, UINT Level, XLockedBox *pLockedVolume,
                                                  const void *pBox, DWORD Flags)
{
    uint32_t f = XFMT_FORMAT(Volume->Format);
    unsigned w = 1u << XFMT_USIZE(Volume->Format), h = 1u << XFMT_VSIZE(Volume->Format);
    unsigned d = 1u << XFMT_PSIZE(Volume->Format), off = 0;
    (void)Flags;
    if (pBox)
        TODO_ONCE("LockBox with a sub-box (whole level returned)");
    for (UINT l = 0; l < Level; l++) {
        off += level_size(f, w, h, d);
        w = w > 1 ? w / 2 : 1;
        h = h > 1 ? h / 2 : 1;
        d = d > 1 ? d / 2 : 1;
    }
    if (is_dxt(f)) {
        pLockedVolume->RowPitch = (INT)(((w + 3) / 4) * (f == XD3DFMT_DXT1 ? 8 : 16));
        pLockedVolume->SlicePitch = pLockedVolume->RowPitch * (INT)((h + 3) / 4);
    }
    else {
        pLockedVolume->RowPitch = (INT)(w * bits_per_pixel(f) / 8);
        pLockedVolume->SlicePitch = pLockedVolume->RowPitch * (INT)h;
    }
    pLockedVolume->pBits = (BYTE *)(UINT_PTR)Volume->Resource.Data + off;
    return S_OK;
}

static XD3DResource *make_buffer(UINT Length, unsigned type)
{
    XD3DResource *b = (XD3DResource *)new_header(sizeof *b);
    b->Common = 1 | (type << XD3DCOMMON_TYPE_SHIFT) | XD3DCOMMON_D3DCREATED;
    b->Data = (uint32_t)(UINT_PTR)alloc_data(Length);
    return b;
}

static HRESULT XBAPI hle_D3DDevice_CreateVertexBuffer(UINT Length, DWORD Usage, DWORD FVF, DWORD Pool,
                                                      XD3DResource **ppVertexBuffer)
{
    (void)Usage;
    (void)FVF;
    (void)Pool;
    *ppVertexBuffer = make_buffer(Length, XD3DCOMMON_TYPE_VERTEXBUFFER);
    return S_OK;
}

static HRESULT XBAPI hle_D3DDevice_CreateIndexBuffer(UINT Length, DWORD Usage, DWORD Format, DWORD Pool,
                                                     XD3DResource **ppIndexBuffer)
{
    (void)Usage;
    (void)Format;
    (void)Pool;
    *ppIndexBuffer = make_buffer(Length, XD3DCOMMON_TYPE_INDEXBUFFER);
    return S_OK;
}

static HRESULT XBAPI hle_D3DVertexBuffer_Lock(XD3DResource *VertexBuffer, UINT OffsetToLock, UINT SizeToLock,
                                              BYTE **ppbData, DWORD Flags)
{
    (void)SizeToLock;
    (void)Flags;
    *ppbData = (BYTE *)(UINT_PTR)VertexBuffer->Data + OffsetToLock;
    return S_OK;
}

static ULONG XBAPI hle_D3DResource_AddRef(XD3DResource *Resource)
{
    return (++Resource->Common) & XD3DCOMMON_REFCOUNT_MASK;
}

/* Resources the game has let go of, waiting to be freed. The Xbox's D3D waits for the GPU, then frees (0x1932F0), or
 * later if the device still has it set (the internal count in Common, 0x780000). ReJet frees at the end of a frame, a
 * little later: any thread may let go of one, but the host textures belong to the render thread. */
#define FREE_AFTER 120    /* frames */
#define FREE_PER_FRAME 32 /* an area change lets go of about 1,700 at once: a little a frame, so none is late */
typedef struct Freed {
    struct Freed *next;
    XD3DResource *r;
    ULONG frame;
} Freed;
static SRWLOCK g_freed_lock = SRWLOCK_INIT;
static Freed *g_freed, **g_freed_end = &g_freed;

static void free_later(Freed *f)
{
    f->next = NULL;
    f->frame = g_frame;
    AcquireSRWLockExclusive(&g_freed_lock);
    *g_freed_end = f;
    g_freed_end = &f->next;
    ReleaseSRWLockExclusive(&g_freed_lock);
}

static int still_set(const XD3DResource *r)
{
    for (unsigned s = 0; s < 4; s++)
        if (g_textures[s] && &g_textures[s]->Resource == r)
            return 1;
    return g_stream_vb == r ||
           (resource_type(r) == XD3DCOMMON_TYPE_INDEXBUFFER && *(const DWORD *)(UINT_PTR)D3D_INDEX_DATA_GLOBAL == r->Data) ||
           rt_in_use(r->Data);
}

static void free_resource(XD3DResource *r)
{
    if (resource_type(r) != XD3DCOMMON_TYPE_SURFACE) { /* a surface's data is its texture's */
        MEMORY_BASIC_INFORMATION m;
        SIZE_T bytes = VirtualQuery((const void *)(UINT_PTR)r->Data, &m, sizeof m) ? m.RegionSize : 0;
        if (resource_type(r) == XD3DCOMMON_TYPE_TEXTURE) {
            tex_forget((const XD3DPixelContainer *)r);
            rt_forget(r->Data);
        }
        VirtualFree((void *)(UINT_PTR)r->Data, 0, MEM_RELEASE);
        mem_add(MEM_FREED, 1);
        mem_add(MEM_FREED_BYTES, (LONG)bytes);
    }
    memset(r, 0, sizeof *r); /* a stale pointer to it is no longer a resource of ours */
    free(r);
}

/* Once a frame, on the render thread. */
static void free_finished(void)
{
    for (int n = 0; n < FREE_PER_FRAME; n++) {
        Freed *f;
        AcquireSRWLockExclusive(&g_freed_lock);
        f = g_freed;
        if (f && g_frame - f->frame < FREE_AFTER)
            f = NULL;
        if (f && !(g_freed = f->next))
            g_freed_end = &g_freed;
        ReleaseSRWLockExclusive(&g_freed_lock);
        if (!f)
            return;
        if (still_set(f->r)) {
            free_later(f);
            continue;
        }
        free_resource(f->r);
        free(f);
    }
}

static ULONG XBAPI hle_D3DResource_Release(XD3DResource *Resource)
{
    ULONG refs = Resource->Common & XD3DCOMMON_REFCOUNT_MASK;
    if (refs)
        Resource->Common--;
    if (refs == 1 && made_here(Resource)) {
        Freed *f = (Freed *)malloc(sizeof *f);
        if (resource_type(Resource) == XD3DCOMMON_TYPE_SURFACE && ((XD3DSurface *)Resource)->Parent)
            hle_D3DResource_Release(&((XD3DSurface *)Resource)->Parent->Resource); /* as the Xbox's does */
        if (f) {
            f->r = Resource;
            free_later(f);
        }
    }
    return refs ? refs - 1 : 0;
}

/* Xbox D3DSURFACE_DESC (7 dwords; the engine reads Format, Width and Height, 0x14DBC0). */
typedef struct XD3DSURFACE_DESC {
    DWORD Format, Type, Usage, Size, MultiSampleType, Width, Height;
} XD3DSURFACE_DESC;

/* Get2DSurfaceDesc(container, level, desc): the original (0x193A10) reads device fields for
 * device-owned surfaces (back buffer, depth), so it is replaced; the description comes from the
 * container's own Format and Size dwords. */
static void XBAPI hle_Get2DSurfaceDesc(const XD3DPixelContainer *c, DWORD Level, XD3DSURFACE_DESC *d)
{
    uint32_t f = XFMT_FORMAT(c->Format);
    unsigned w = c->Size ? XSIZE_WIDTH(c->Size) : 1u << XFMT_USIZE(c->Format);
    unsigned h = c->Size ? XSIZE_HEIGHT(c->Size) : 1u << XFMT_VSIZE(c->Format);
    for (DWORD l = 0; l < Level; l++) {
        w = w > 1 ? w / 2 : 1;
        h = h > 1 ? h / 2 : 1;
    }
    d->Format = f;
    d->Type = 1; /* D3DRTYPE_SURFACE */
    d->Usage = c == &g_backbuffer.Container ? 1u /* RENDERTARGET */ : c == &g_depth.Container ? 2u /* DEPTHSTENCIL */ : 0u;
    d->Size = c->Size ? XSIZE_PITCH(c->Size) * h : level_size(f, w, h, 1);
    d->MultiSampleType = 0x0011; /* D3DMULTISAMPLE_NONE on the Xbox */
    d->Width = w;
    d->Height = h;
}

static HRESULT XBAPI hle_D3DSurface_GetDesc(const XD3DSurface *Surface, XD3DSURFACE_DESC *pDesc)
{
    hle_Get2DSurfaceDesc(&Surface->Container, 0, pDesc);
    return S_OK;
}

static HRESULT XBAPI hle_D3DDevice_GetBackBuffer(INT BackBuffer, DWORD Type, XD3DSurface **ppBackBuffer)
{
    (void)BackBuffer;
    (void)Type;
    g_backbuffer.Container.Resource.Common++;
    *ppBackBuffer = &g_backbuffer;
    return S_OK;
}

static HRESULT XBAPI hle_D3DDevice_GetDepthStencilSurface(XD3DSurface **ppZStencilSurface)
{
    g_depth.Container.Resource.Common++;
    *ppZStencilSurface = &g_depth;
    return S_OK;
}

/* ------------------------------------------------------------------ shaders */

#define MAX_SHADERS 4096
static const DWORD *g_vs_decl[MAX_SHADERS], *g_vs_func[MAX_SHADERS];
static unsigned g_vs_decl_n[MAX_SHADERS], g_vs_func_n[MAX_SHADERS]; /* dwords, for de-duplication */
static IDirect3DVertexShader9 *g_vs_host[MAX_SHADERS];
static IDirect3DVertexDeclaration9 *g_vs_vdecl[MAX_SHADERS];
static BYTE g_vs_state[MAX_SHADERS]; /* 0 untried, 1 ready, 2 failed */
static short g_vs_t0_off[MAX_SHADERS]; /* byte offset of the input copied to texcoord 0, or -1 */
static BYTE g_vs_2d[MAX_SHADERS];      /* 2D program (screen positions, no viewport constants) */
static unsigned g_vs_count, g_ps_count;

/* Translate and compile program i (once), when the game creates it, so play never waits on the
 * compiler (ReWhacked); prepare_draw retries if needed. */
static void ensure_vs(unsigned i)
{
    static int logged;
    LONGLONG t0;
    if (g_vs_state[i] != 0 || !g_dev || !g_vs_func[i])
        return;
    if (!logged++) { /* show one translation in full */
        static char hlsl[64 * 1024];
        if (vsh_to_hlsl(g_vs_func[i], g_vs_decl[i], hlsl, sizeof hlsl))
            log_printf("vsh: program %u as HLSL:\n%s\n", i, hlsl);
    }
    t0 = perf_now();
    g_vs_host[i] = vsh_compile((IDirect3DDevice9 *)g_dev, g_vs_func[i], g_vs_decl[i], i);
    g_vs_2d[i] = (BYTE)vsh_last_is_2d();
    {
        int reg = vsh_last_t0_input();
        g_vs_t0_off[i] = (short)(reg >= 0 ? vsh_input_offset(g_vs_decl[i], (unsigned)reg) : -1);
    }
    perf_end(PERF_VSC, t0);
    g_vs_vdecl[i] = vsh_declaration((IDirect3DDevice9 *)g_dev, g_vs_decl[i], NULL);
    g_vs_state[i] = (g_vs_host[i] && g_vs_vdecl[i]) ? 1 : 2;
    if (g_vs_state[i] == 2)
        log_printf("vsh: program %u failed (%s)\n", i, g_vs_host[i] ? "declaration" : "translation or compile");
}

/* Handles have bit 0 set so they can't be mistaken for FVF codes. The engine passes buffers it
 * reuses (copied here, as the XDK does); identical programs return the existing handle. */
static HRESULT XBAPI hle_D3DDevice_CreateVertexShader(const DWORD *pDeclaration, const DWORD *pFunction,
                                                      DWORD *pHandle, DWORD Usage)
{
    unsigned decl_n = 0, func_n = pFunction ? 1 + 4 * (pFunction[0] >> 16) : 0;
    DWORD *d, *f = NULL;
    (void)Usage;
    if (g_vs_count >= MAX_SHADERS)
        return E_OUTOFMEMORY;
    {
        /* REJET_DUMPVS=1: write each program (header + microcode) and its declaration. */
        if (pFunction && env_flag("REJET_DUMPVS")) {
            char path[64];
            FILE *fp;
            unsigned n = 0;
            CreateDirectoryA("vsh", NULL);
            snprintf(path, sizeof path, "vsh\\%03u.bin", g_vs_count);
            if ((fp = fopen(path, "wb")) != NULL) {
                fwrite(pFunction, 4, func_n, fp);
                fclose(fp);
            }
            while (pDeclaration && pDeclaration[n] != 0xFFFFFFFF && n < 64)
                n++;
            snprintf(path, sizeof path, "vsh\\%03u.decl", g_vs_count);
            if ((fp = fopen(path, "wb")) != NULL) {
                fwrite(pDeclaration, 4, n, fp);
                fclose(fp);
            }
        }
    }
    while (pDeclaration && pDeclaration[decl_n] != 0xFFFFFFFF && decl_n < 256)
        decl_n++;
    for (unsigned i = 0; i < g_vs_count; i++) {
        if (g_vs_decl_n[i] == decl_n && g_vs_func_n[i] == func_n &&
            (!decl_n || !memcmp(g_vs_decl[i], pDeclaration, decl_n * sizeof(DWORD))) &&
            (!func_n || !memcmp(g_vs_func[i], pFunction, func_n * sizeof(DWORD)))) {
            *pHandle = (i << 1) | 1;
            return S_OK;
        }
    }
    g_vs_decl_n[g_vs_count] = decl_n;
    g_vs_func_n[g_vs_count] = func_n;
    d = (DWORD *)malloc((decl_n + 1) * sizeof *d);
    if (decl_n)
        memcpy(d, pDeclaration, decl_n * sizeof *d);
    d[decl_n] = 0xFFFFFFFF;
    if (func_n) {
        f = (DWORD *)malloc(func_n * sizeof *f);
        memcpy(f, pFunction, func_n * sizeof *f);
    }
    g_vs_decl[g_vs_count] = d;
    g_vs_func[g_vs_count] = f;
    *pHandle = (g_vs_count << 1) | 1;
    ensure_vs(g_vs_count++);
    return S_OK;
}

static HRESULT XBAPI hle_D3DDevice_DeleteVertexShader(DWORD Handle)
{
    (void)Handle;
    return S_OK;
}

static DWORD g_cur_vs;

static HRESULT XBAPI hle_D3DDevice_SetVertexShader(DWORD Handle)
{
    g_cur_vs = Handle;
    return S_OK;
}

/* Pixel shaders: an Xbox D3DPIXELSHADERDEF (register-combiner program, 60 dwords) copied at
 * creation; handle = (index << 1) | 1. */
#define PS_DEF_DWORDS 60
#define MAX_PS 256
static DWORD g_ps_def[MAX_PS][PS_DEF_DWORDS];
/* Compiled variants per shader, keyed by what is bound to each texture stage (PSH_BOUND_*). */
#define PS_VARIANTS 16
typedef struct { unsigned key; BYTE state; IDirect3DPixelShader9 *host; } PsVariant; /* state 0/1 ok/2 failed */
static PsVariant g_ps_var[MAX_PS][PS_VARIANTS];
static DWORD g_cur_ps;
static float g_psconst[16][4];

static HRESULT XBAPI hle_D3DDevice_CreatePixelShader(const void *pDef, DWORD *pHandle)
{
    unsigned i = g_ps_count;
    for (unsigned k = 0; k < g_ps_count; k++) { /* identical definition: reuse */
        if (!memcmp(g_ps_def[k], pDef, sizeof g_ps_def[k])) {
            *pHandle = (k << 1) | 1;
            return S_OK;
        }
    }
    if (i >= MAX_PS)
        return E_OUTOFMEMORY;
    memcpy(g_ps_def[i], pDef, sizeof g_ps_def[i]);
    g_ps_count++;
    *pHandle = (i << 1) | 1;
    return S_OK;
}

static HRESULT XBAPI hle_D3DDevice_DeletePixelShader(DWORD Handle)
{
    (void)Handle;
    return S_OK;
}

/* The active pixel shader's per-stage constants, kept as the Xbox does (see psh_set_constant):
 * a stage mapped to a register the game never sets keeps the definition's value. Sprayed
 * graffiti depends on this: its combiner reads register 2, which the game never sets, and
 * zero there made every tag fully transparent. */
static float g_ps_live[18][4];

static HRESULT XBAPI hle_D3DDevice_SetPixelShader(DWORD Handle)
{
    g_cur_ps = Handle;
    if ((Handle & 1) && (Handle >> 1) < g_ps_count)
        psh_constants(g_ps_def[Handle >> 1], NULL, g_ps_live);
    return S_OK;
}

static HRESULT XBAPI hle_D3DDevice_SetPixelShaderConstant(DWORD Register, const void *pData, DWORD Count)
{
    if (Register + Count <= 16) {
        memcpy(g_psconst[Register], pData, Count * sizeof g_psconst[0]);
        if ((g_cur_ps & 1) && (g_cur_ps >> 1) < g_ps_count)
            for (DWORD k = 0; k < Count; k++)
                psh_set_constant(g_ps_def[g_cur_ps >> 1], Register + k, g_psconst[Register + k], g_ps_live);
    }
    if (capture_active()) {
        const float *f = (const float *)pData;
        capture_printf("SetPixelShaderConstant(%lu, %lu):", Register, Count);
        for (DWORD k = 0; k < Count * 4 && k < 32; k++)
            capture_printf(" %.3f", f[k]);
        capture_printf("\n");
    }
    return S_OK;
}

/* XDK 4134: SetVertexShaderConstant(Register, pData, Count) takes D3D register numbers
 * (-96..95) and Count in registers, and adds 0x60 itself (0x1910C4): c0 is NV2A register 96. */
static HRESULT XBAPI hle_D3DDevice_SetVertexShaderConstant(INT Register, const void *pData, DWORD Count)
{
    INT first = Register + 96;
    if (first < 0 || first + (INT)Count > 192) {
        log_printf("d3d: vertex constant range %d+%lu out of bounds\n", Register, Count);
        return S_OK;
    }
    memcpy(g_vconst[first], pData, Count * sizeof g_vconst[0]);
    return S_OK;
}

/* Mode bit 0x10 = no reserved constants; the rest selects 96/192 constants. Logged for now:
 * the translator assumes the default (96 constants, c-38/c-37 reserved by the viewport). */
static HRESULT XBAPI hle_D3DDevice_SetShaderConstantMode(DWORD Mode)
{
    static DWORD last = 0xFFFFFFFF;
    if (Mode != last)
        log_printf("d3d: SetShaderConstantMode %lX\n", Mode);
    last = Mode;
    return S_OK;
}

/* ------------------------------------------------------------------ render state */

/* ---- NV2A / OpenGL enums (what Xbox D3D passes) -> D3D9 (ReWhacked) ---- */

static DWORD gl_cmp(DWORD v) /* GL_NEVER 0x200 .. GL_ALWAYS 0x207 -> D3DCMP_NEVER 1 .. ALWAYS 8 */
{
    return (v >= 0x200 && v <= 0x207) ? v - 0x200 + 1 : D3DCMP_ALWAYS;
}

static DWORD gl_blend(DWORD v)
{
    switch (v) {
    case 0x0000: return D3DBLEND_ZERO;
    case 0x0001: return D3DBLEND_ONE;
    case 0x0300: return D3DBLEND_SRCCOLOR;
    case 0x0301: return D3DBLEND_INVSRCCOLOR;
    case 0x0302: return D3DBLEND_SRCALPHA;
    case 0x0303: return D3DBLEND_INVSRCALPHA;
    case 0x0304: return D3DBLEND_DESTALPHA;
    case 0x0305: return D3DBLEND_INVDESTALPHA;
    case 0x0306: return D3DBLEND_DESTCOLOR;
    case 0x0307: return D3DBLEND_INVDESTCOLOR;
    case 0x0308: return D3DBLEND_SRCALPHASAT;
    case 0x8001: case 0x8003: return D3DBLEND_BLENDFACTOR; /* constant colour / alpha */
    case 0x8002: case 0x8004: return D3DBLEND_INVBLENDFACTOR;
    default: return D3DBLEND_ONE;
    }
}

static DWORD gl_blendop(DWORD v)
{
    switch (v) {
    case 0x800A: return D3DBLENDOP_SUBTRACT;
    case 0x800B: return D3DBLENDOP_REVSUBTRACT;
    case 0x8007: return D3DBLENDOP_MIN;
    case 0x8008: return D3DBLENDOP_MAX;
    default: return D3DBLENDOP_ADD; /* 0x8006 */
    }
}

static DWORD gl_stencilop(DWORD v)
{
    switch (v) {
    case 0x0000: return D3DSTENCILOP_ZERO;
    case 0x1E01: return D3DSTENCILOP_REPLACE;
    case 0x1E02: return D3DSTENCILOP_INCRSAT;
    case 0x1E03: return D3DSTENCILOP_DECRSAT;
    case 0x150A: return D3DSTENCILOP_INVERT;
    case 0x8507: return D3DSTENCILOP_INCR;
    case 0x8508: return D3DSTENCILOP_DECR;
    default: return D3DSTENCILOP_KEEP; /* 0x1E00 */
    }
}

static DWORD g_rs[256]; /* what rs() last set, for the draw log */

static BYTE g_rs_set[256]; /* states rs() has set: put back after a device reset */

static void rs(D3DRENDERSTATETYPE s, DWORD v)
{
    if ((unsigned)s < 256) {
        g_rs[s] = v;
        g_rs_set[s] = 1;
    }
    if (g_dev)
        st_render(g_dev, s, s == D3DRS_ZFUNC ? depth_func(v) : v);
}

/* SetRenderState_Simple(ecx = NV2A push-buffer method, edx = value). XDK 4134 passes the whole
 * method word, count bits included (0x0004035C = 1 dword to 0x35C), so only the low bits count. */
static void FASTCALL hle_D3DDevice_SetRenderState_Simple(DWORD Method, DWORD Value)
{
    switch (Method & 0x1FFC) {
    case 0x0300: rs(D3DRS_ALPHATESTENABLE, Value != 0); break;
    case 0x0304: rs(D3DRS_ALPHABLENDENABLE, Value != 0); break;
    case 0x030C:
        SURVEY(4) log_printf("d3d: ZENABLE method value %lu\n", Value);
        rs(D3DRS_ZENABLE, Value ? D3DZB_TRUE : D3DZB_FALSE);
        break;
    case 0x0310: rs(D3DRS_DITHERENABLE, Value != 0); break;
    case 0x0314: rs(D3DRS_LIGHTING, Value != 0); break;
    case 0x032C: rs(D3DRS_STENCILENABLE, Value != 0); break;
    case 0x033C: rs(D3DRS_ALPHAFUNC, gl_cmp(Value)); break;
    case 0x0340: rs(D3DRS_ALPHAREF, Value & 0xFF); break;
    case 0x0344: rs(D3DRS_SRCBLEND, gl_blend(Value)); break;
    case 0x0348: rs(D3DRS_DESTBLEND, gl_blend(Value)); break;
    case 0x034C: rs(D3DRS_BLENDFACTOR, Value); break;
    case 0x0350: rs(D3DRS_BLENDOP, gl_blendop(Value)); break;
    case 0x0354: rs(D3DRS_ZFUNC, gl_cmp(Value)); break;
    case 0x0358: /* NV2A colour mask: A 0x01000000, R 0x00010000, G 0x00000100, B 0x00000001 */
        rs(D3DRS_COLORWRITEENABLE, ((Value & 0x00010000) ? D3DCOLORWRITEENABLE_RED : 0) |
                                       ((Value & 0x00000100) ? D3DCOLORWRITEENABLE_GREEN : 0) |
                                       ((Value & 0x00000001) ? D3DCOLORWRITEENABLE_BLUE : 0) |
                                       ((Value & 0x01000000) ? D3DCOLORWRITEENABLE_ALPHA : 0));
        break;
    case 0x035C: rs(D3DRS_ZWRITEENABLE, Value != 0); break;
    case 0x0360: rs(D3DRS_STENCILWRITEMASK, Value); break;
    case 0x0364: rs(D3DRS_STENCILFUNC, gl_cmp(Value)); break;
    case 0x0368: rs(D3DRS_STENCILREF, Value); break;
    case 0x036C: rs(D3DRS_STENCILMASK, Value); break;
    case 0x0370: rs(D3DRS_STENCILFAIL, gl_stencilop(Value)); break;
    case 0x0374: rs(D3DRS_STENCILZFAIL, gl_stencilop(Value)); break;
    case 0x0378: rs(D3DRS_STENCILPASS, gl_stencilop(Value)); break;
    case 0x037C: rs(D3DRS_SHADEMODE, Value == 0x1D00 ? D3DSHADE_FLAT : D3DSHADE_GOURAUD); break;
    default: {
        static DWORD seen[64];
        static unsigned n;
        unsigned i;
        for (i = 0; i < n && seen[i] != (Method & 0x1FFC); i++)
            ;
        if (i == n && n < 64) {
            seen[n++] = Method & 0x1FFC;
            log_printf("d3d: render-state method %04lX not mapped (value %08lX)\n", Method & 0x1FFC, Value);
        }
    }
    }
}

/* Culling: Xbox D3D's own D3DCULL values (NONE 0, CW 0x900, CCW 0x901). */
static DWORD g_x_cull, g_x_front = 0x900; /* Xbox CullMode and FrontFace (default D3DFRONT_CW) */

static void XBAPI hle_D3DDevice_SetRenderState_CullMode(DWORD v)
{
    g_x_cull = v;
    rs(D3DRS_CULLMODE, v == 0x900 ? D3DCULL_CW : v == 0x901 ? D3DCULL_CCW : D3DCULL_NONE);
}

/* FrontFace: only recorded for now (see the draw log); D3D9 has no separate winding state. */
static void XBAPI hle_D3DDevice_SetRenderState_FrontFace(DWORD v)
{
    static DWORD last = 0xFFFFFFFF;
    if (v != last)
        log_printf("d3d: FrontFace %lX (frame %lu, from %08X)\n", v, g_frame, (unsigned)(UINT_PTR)_ReturnAddress());
    last = v;
    g_x_front = v;
}

static void XBAPI hle_D3DDevice_SetRenderState_ZEnable(DWORD v)
{
    static DWORD seen = 0;
    if (!(seen & (1u << (v & 31)))) { /* 2 = D3DZB_USEW (w-buffer) */
        seen |= 1u << (v & 31);
        log_printf("d3d: ZEnable %lu first set (frame %lu, from %08X)\n", v, g_frame, (unsigned)(UINT_PTR)_ReturnAddress());
    }
    rs(D3DRS_ZENABLE, v ? D3DZB_TRUE : D3DZB_FALSE);
}

static void XBAPI hle_D3DDevice_SetRenderState_FillMode(DWORD v)
{
    rs(D3DRS_FILLMODE, v == 0x1B00 ? D3DFILL_POINT : v == 0x1B01 ? D3DFILL_WIREFRAME : D3DFILL_SOLID);
}

static void XBAPI hle_D3DDevice_SetRenderState_StencilEnable(DWORD v)
{
    rs(D3DRS_STENCILENABLE, v != 0);
}

static void XBAPI hle_D3DDevice_SetRenderState_StencilFail(DWORD v)
{
    rs(D3DRS_STENCILFAIL, gl_stencilop(v));
}

static DWORD g_x_tfactor = 0xFFFFFFFF; /* the game's texture factor (apply_lazy_states borrows it) */

static void XBAPI hle_D3DDevice_SetRenderState_TextureFactor(DWORD v)
{
    g_x_tfactor = v;
    rs(D3DRS_TEXTUREFACTOR, v);
}

static void XBAPI hle_D3DDevice_SetRenderState_FogColor(DWORD v)
{
    rs(D3DRS_FOGCOLOR, v);
}

static void XBAPI hle_D3DDevice_SetRenderState_NormalizeNormals(DWORD v)
{
    rs(D3DRS_NORMALIZENORMALS, v != 0);
}

/* ZBias (0-16, higher = nearer) pulls coplanar decals in front of the surface under them:
 * sprayed graffiti on walls. D3D9 has a depth bias added to z instead; the scale is the usual
 * D3D8 to D3D9 one (as d3d8to9). */
static void XBAPI hle_D3DDevice_SetRenderState_ZBias(DWORD v)
{
    float bias = depth_bias((float)v * -0.000005f);
    SURVEY(8) log_printf("d3d: ZBias %lu\n", v);
    rs(D3DRS_DEPTHBIAS, *(DWORD *)&bias);
}

/* Xbox texture-stage state: D3D keeps TextureState[stage][32] at 0x19E9A0 and the engine writes
 * it inline (dirty flags at 0x19E998), as in ReWhacked (4831 had it at 0x2529C0). Indices, as
 * in 4831 (TexCoordIndex 28 at 0x19EA10 and ColorKeyColor 30 at 0x19EA18 confirm the layout):
 * 0 ADDRESSU 1 ADDRESSV 2 ADDRESSW 3 MAGFILTER 4 MINFILTER 5 MIPFILTER 6 MIPMAPLODBIAS
 * 7 MAXMIPLEVEL 8 MAXANISOTROPY 9 COLORKEYOP 10 COLORSIGN 11 ALPHAKILL 12 COLOROP 13 COLORARG0
 * 14 COLORARG1 15 COLORARG2 16 ALPHAOP 17 ALPHAARG0 18 ALPHAARG1 19 ALPHAARG2 20 RESULTARG
 * 21 TEXTURETRANSFORMFLAGS 22..27 bump env 28 TEXCOORDINDEX 29 BORDERCOLOR 30 COLORKEYCOLOR */
#define XTEXTURE_STATE ((DWORD(*)[32])(UINT_PTR)GA(0x0019E9A0u))

static void XBAPI hle_D3DDevice_SetTextureState_TexCoordIndex(DWORD Stage, DWORD Value)
{
    if (Stage < 4)
        XTEXTURE_STATE[Stage][28] = Value;
}

static void XBAPI hle_D3DDevice_SetTextureState_BorderColor(DWORD Stage, DWORD Value)
{
    if (Stage < 4)
        XTEXTURE_STATE[Stage][29] = Value;
}

static void XBAPI hle_D3DDevice_SetTextureState_ColorKeyColor(DWORD Stage, DWORD Value)
{
    if (Stage < 4)
        XTEXTURE_STATE[Stage][30] = Value;
}

/* Type is the texture-state index itself (22..27: BUMPENVMAT00..BUMPENVLOFFSET). */
static void XBAPI hle_D3DDevice_SetTextureState_BumpEnv(DWORD Stage, DWORD Type, DWORD Value)
{
    if (Stage < 4 && Type < 32)
        XTEXTURE_STATE[Stage][Type] = Value;
}

static void apply_texture_stages(void)
{
    for (DWORD s = 0; s < 4; s++) {
        const DWORD *t = XTEXTURE_STATE[s];
        st_sampler(g_dev, s, D3DSAMP_ADDRESSU, xbox_address(t[0]));
        st_sampler(g_dev, s, D3DSAMP_ADDRESSV, xbox_address(t[1]));
        st_sampler(g_dev, s, D3DSAMP_ADDRESSW, xbox_address(t[2]));
        st_sampler(g_dev, s, D3DSAMP_MAGFILTER, xbox_filter(t[3]));
        if (g_settings.anisotropy > 1 && xbox_filter(t[4]) == D3DTEXF_LINEAR) { /* ReJet menu: texture filtering */
            st_sampler(g_dev, s, D3DSAMP_MINFILTER, D3DTEXF_ANISOTROPIC);
            st_sampler(g_dev, s, D3DSAMP_MAXANISOTROPY, (DWORD)g_settings.anisotropy);
        }
        else
            st_sampler(g_dev, s, D3DSAMP_MINFILTER, xbox_filter(t[4]));
        st_sampler(g_dev, s, D3DSAMP_MIPFILTER, xbox_filter(t[5]));
        st_sampler(g_dev, s, D3DSAMP_MIPMAPLODBIAS, t[6]);
        st_sampler(g_dev, s, D3DSAMP_MAXMIPLEVEL, t[7]);
        if (g_settings.anisotropy <= 1 || xbox_filter(t[4]) != D3DTEXF_LINEAR)
            st_sampler(g_dev, s, D3DSAMP_MAXANISOTROPY, t[8] ? t[8] : 1);
        st_sampler(g_dev, s, D3DSAMP_BORDERCOLOR, t[29]);
        st_stage(g_dev, s, D3DTSS_COLOROP, xbox_top(t[12]));
        st_stage(g_dev, s, D3DTSS_COLORARG0, t[13]);
        st_stage(g_dev, s, D3DTSS_COLORARG1, t[14]);
        st_stage(g_dev, s, D3DTSS_COLORARG2, t[15]);
        st_stage(g_dev, s, D3DTSS_ALPHAOP, xbox_top(t[16]));
        st_stage(g_dev, s, D3DTSS_ALPHAARG0, t[17]);
        st_stage(g_dev, s, D3DTSS_ALPHAARG1, t[18]);
        st_stage(g_dev, s, D3DTSS_ALPHAARG2, t[19]);
        st_stage(g_dev, s, D3DTSS_RESULTARG, t[20]);
        st_stage(g_dev, s, D3DTSS_TEXTURETRANSFORMFLAGS,
                                                xbox_texture_transform(t[21], g_cur_vs & 1));
        st_stage(g_dev, s, D3DTSS_TEXCOORDINDEX, s);
    }
}

/* ------------------------------------------------------------------ transforms, lights, viewport */

/* Xbox D3DTRANSFORMSTATETYPE: VIEW 0, PROJECTION 1, TEXTURE0-3 2..5, WORLD 6, WORLD1-3 7..9.
 * Kept for GetTransform (the engine reads non-projection states back, 0x154D00) and passed to
 * the host for fixed-function draws. */
static D3DMATRIX g_xform[10];

static D3DMATRIX mat_mul(const D3DMATRIX *a, const D3DMATRIX *b)
{
    D3DMATRIX out;
    for (int r = 0; r < 4; r++)
        for (int col = 0; col < 4; col++)
            out.m[r][col] = a->m[r][0] * b->m[0][col] + a->m[r][1] * b->m[1][col] + a->m[r][2] * b->m[2][col] +
                            a->m[r][3] * b->m[3][col];
    return out;
}
static WORD g_xform_set; /* bit per state: put back after a device reset */

static D3DTRANSFORMSTATETYPE host_transform(DWORD s)
{
    switch (s) {
    case 0: return D3DTS_VIEW;
    case 1: return D3DTS_PROJECTION;
    case 2: case 3: case 4: case 5: return (D3DTRANSFORMSTATETYPE)(D3DTS_TEXTURE0 + (s - 2));
    case 6: return D3DTS_WORLD;
    default: return (D3DTRANSFORMSTATETYPE)D3DTS_WORLDMATRIX(s - 6);
    }
}

/* Widescreen (Hor+). The game draws for a 640x480 screen, which ReJet stretches over the
 * render target whatever its shape. Its projection fixes the horizontal field of view (m00 = 1;
 * w' = tan(fov / 2) z) and derives the vertical one for 4:3 (m22 = 1.333); dividing m00 by
 * k = (render aspect / 4:3) keeps the vertical view and shows more at the sides once stretched.
 * The engine builds the matrix in its own memory (0x234F58, m00 never rewritten), reuses it for
 * its vertex-program constants and passes it here (from 0x154A39), so it is patched in place; a
 * matrix already patched is recognised, so repeated calls don't compound.
 * The engine's own screen-space values (focal length 0x26B7A8.., used to anchor speech bubbles
 * and the like) are left alone, so that 2D squeezed to 4:3 (squeeze_2d) still meets them. Its
 * culling planes are not: the renderer's SetProjection (vtable 0x1E6BA0 slot 31, 0x154A40,
 * stdcall this/fov/near/far; the vtable is its only reference) derives the horizontal ones
 * (0x26B740..0x26B74C) from tan(fov / 2), so objects just outside the old 4:3 view were culled
 * and popped in at the screen edges. After it runs, those planes are widened by k too. */
#define RENDERER_SET_PROJECTION_SLOT GA(0x001E6C1Cu) /* vtable 0x1E6BA0 + 31 * 4 */
#define RENDERER_SET_PROJECTION GA(0x00154A40u)
#define CULL_PLANES GA(0x0026B740u) /* 4 floats: 1 / cos, -tan, 1 / cos, tan (of fov / 2) */

typedef void(XBAPI *SetProjectionFn)(void *self, int fov, float zn, float zf);
static SetProjectionFn g_orig_set_projection;

/* The game's front-end and pause screens (the load screen, character select, the map) are 3D
 * sets built for a 4:3 view: widened, their unfinished edges show. Their code (ws_is_menu_code:
 * the menu block 0x110000-0x11FFFF, Now Loading's camera, two Garage page functions) is on the
 * stack when they set their camera; gameplay's never is (captures 10-30). Those frames are drawn
 * as the original 4:3 picture stretched to fill: no Hor+ widening and no 2D squeeze. Only the
 * nearest game callers count: deeper, the stack holds stale values, and gameplay matched one
 * every ~2.4 s (a camera jerk as it flicked to 4:3). */
#define GAME_CODE_START GA(0x00011000u)
#define GAME_CODE_END GA(0x0013B010u)
#define MENU_CALLER_DEPTH 3
static ULONG g_menu_frame = (ULONG)-10; /* the last frame a menu screen set its camera */
static DWORD g_menu_code;                /* the menu code that set it (logged) */

/* Where a walk up the stack from sp may read to: `max` DWORDs, or the end of this thread's stack, whichever is first.
 * Reading past it faults (a shallow stack under a deep walk; review 2026-12-14). */
static const DWORD *stack_walk_end(const DWORD *sp, unsigned max)
{
    static __declspec(thread) const DWORD *stack_top; /* the end of this thread's stack region */
    const DWORD *end = sp + max;
    if (!stack_top) {
        MEMORY_BASIC_INFORMATION mi;
        if (VirtualQuery(sp, &mi, sizeof mi))
            stack_top = (const DWORD *)((const BYTE *)mi.BaseAddress + mi.RegionSize);
    }
    return stack_top && end > stack_top ? stack_top : end;
}

static int menu_on_stack(void)
{
    const DWORD *sp = (const DWORD *)_AddressOfReturnAddress(), *end = stack_walk_end(sp, 4096);
    DWORD inner = 0; /* the last return address taken: the next must call into its function (ws_call_links) */
    for (int n = 0; sp < end; sp++) { /* n: game-code return addresses passed, nearest caller first */
        const unsigned char *code = (const unsigned char *)(UINT_PTR)*sp;
        if (*sp < GAME_CODE_START || *sp >= GAME_CODE_END || !ws_after_call(code))
            continue; /* return addresses only (ws_after_call) */
        if (inner && !ws_call_links(code, *sp, inner))
            continue; /* left over from an earlier call */
        inner = *sp;
        if (ws_is_menu_code(*sp)) {
            static ULONG logged_frame = (ULONG)-100;
            if (n < MENU_CALLER_DEPTH) {
                g_menu_code = *sp;
                return 1;
            }
            if (g_frame - logged_frame > 60) { /* stale stack values: gameplay's camera jerks (10-30) */
                logged_frame = g_frame;
                log_printf("widescreen: ignored menu code %08X, caller %d, at frame %lu\n", (unsigned)*sp, n, g_frame);
            }
            return 0;
        }
        n++;
    }
    return 0;
}

static float g_own_view; /* d3d_own_view */

void d3d_own_view(float stretch)
{
    g_own_view = stretch;
    if (stretch > 0)
        g_menu_frame = g_frame; /* what else is in the frame is a menu's: not squeezed */
}

static float g_own_flat; /* d3d_own_flat */

void d3d_own_flat(float stretch) { g_own_flat = stretch; }

static float widescreen_k(void)
{
    if (g_frame - g_menu_frame <= 1) /* a menu screen: stretched 4:3 */
        return 1.0f;
    return ws_k(g_hw, g_hh);
}

static void XBAPI hook_set_projection(void *self, int fov, float zn, float zf)
{
    float *planes = (float *)(UINT_PTR)CULL_PLANES, k = g_own_view > 0 ? g_own_view : ws_k(g_hw, g_hh); /* always wide: no pop-in after a menu */
    fov = photo_fov(fov); /* photo mode's field of view (the game's own otherwise) */
    g_orig_set_projection(self, fov, zn, zf);
    {
        static int logged;
        if (!logged++)
            log_printf("widescreen: culling planes for fov %X: %.4f %.4f %.4f %.4f\n", fov, (double)planes[0],
                       (double)planes[1], (double)planes[2], (double)planes[3]);
    }
    ws_widen_planes(planes, k);
}

static void widescreen_install(void)
{
    void **slot = (void **)(UINT_PTR)RENDERER_SET_PROJECTION_SLOT;
    DWORD old;
    if (g_orig_set_projection)
        return;
    if ((UINT_PTR)*slot != RENDERER_SET_PROJECTION) {
        log_printf("widescreen: renderer vtable not as expected; culling stays 4:3\n");
        return;
    }
    g_orig_set_projection = (SetProjectionFn)*slot;
    VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &old);
    *slot = (void *)hook_set_projection;
    VirtualProtect(slot, sizeof *slot, old, &old);
}

static D3DMATRIX *g_proj; /* the game's projection matrix (its memory), re-patched on display changes */

static void widescreen_projection(D3DMATRIX *m)
{
    static WsProjection st;
    g_proj = m;
    ws_patch_projection(&st, m, g_own_view > 0 ? g_own_view : widescreen_k());
}

static HRESULT XBAPI hle_D3DDevice_SetTransform(DWORD State, const D3DMATRIX *pMatrix)
{
    if (State == 1 && pMatrix) {
        if (capture_active()) { /* who set the camera: finds the code of a menu screen to stretch */
            const DWORD *sp = (const DWORD *)_AddressOfReturnAddress(), *end = stack_walk_end(sp, 512);
            int n = 0;
            capture_printf("projection %.3f %.3f %.3f %.3f, game code on the stack:", pMatrix->_11, pMatrix->_22,
                           pMatrix->_34, pMatrix->_44);
            for (int i = 0; sp + i < end && n < 8; i++)
                if (sp[i] >= GAME_CODE_START && sp[i] < GAME_CODE_END) {
                    capture_printf(" %08X", (unsigned)sp[i]);
                    n++;
                }
            capture_printf("\n");
        }
        if (ws_counts_as_menu(!g_hud_in_draw && menu_on_stack(), g_hud_in_draw)) {
            if (g_frame - g_menu_frame > 60)
                log_printf("widescreen: menu screen at frame %lu (code %08X): stretched 4:3\n", g_frame,
                           (unsigned)g_menu_code);
            g_menu_frame = g_frame;
        }
        widescreen_projection((D3DMATRIX *)pMatrix); /* game memory */
    }
    if (State < 10 && pMatrix) {
        static LONG logged[10];
        if (InterlockedIncrement(&logged[State]) <= 3)
            log_printf("d3d: SetTransform %lu (frame %lu, from %08X): %.3f %.3f %.3f %.3f / %.3f %.3f %.3f %.3f / "
                       "%.3f %.3f %.3f %.3f / %.3f %.3f %.3f %.3f\n", State, g_frame,
                       (unsigned)(UINT_PTR)_ReturnAddress(), pMatrix->_11, pMatrix->_12, pMatrix->_13, pMatrix->_14,
                       pMatrix->_21, pMatrix->_22, pMatrix->_23, pMatrix->_24, pMatrix->_31, pMatrix->_32,
                       pMatrix->_33, pMatrix->_34, pMatrix->_41, pMatrix->_42, pMatrix->_43, pMatrix->_44);
        g_xform[State] = *pMatrix;
        g_xform_set |= (WORD)(1u << State);
        if (g_dev)
            IDirect3DDevice9Ex_SetTransform(g_dev, host_transform(State), pMatrix);
    }
    return S_OK;
}

static HRESULT XBAPI hle_D3DDevice_GetTransform(DWORD State, D3DMATRIX *pMatrix)
{
    if (State < 10 && pMatrix)
        *pMatrix = g_xform[State];
    return S_OK;
}

/* D3DMATERIAL8 and D3DLIGHT8 share D3D9's layouts. Copies are kept for lighting draws without
 * normals (apply_lazy_states). */
#define MAX_LIGHTS 8
static D3DMATERIAL9 g_material;
static D3DLIGHT9 g_light[MAX_LIGHTS];
static BOOL g_light_on[MAX_LIGHTS];

static HRESULT XBAPI hle_D3DDevice_SetMaterial(const D3DMATERIAL9 *pMaterial)
{
    if (pMaterial)
        g_material = *pMaterial;
    if (pMaterial && capture_active())
        capture_printf("material: diffuse %.2f %.2f %.2f %.2f ambient %.2f %.2f %.2f emissive %.2f %.2f %.2f\n",
                pMaterial->Diffuse.r, pMaterial->Diffuse.g, pMaterial->Diffuse.b, pMaterial->Diffuse.a,
                pMaterial->Ambient.r, pMaterial->Ambient.g, pMaterial->Ambient.b, pMaterial->Emissive.r,
                pMaterial->Emissive.g, pMaterial->Emissive.b);
    if (g_dev && pMaterial)
        IDirect3DDevice9Ex_SetMaterial(g_dev, pMaterial);
    return S_OK;
}

static HRESULT XBAPI hle_D3DDevice_SetLight(DWORD Index, const D3DLIGHT9 *pLight)
{
    if (pLight && capture_active())
        capture_printf("light %lu: type %d diffuse %.2f %.2f %.2f ambient %.2f %.2f %.2f dir %.2f %.2f %.2f\n",
                Index, (int)pLight->Type, pLight->Diffuse.r, pLight->Diffuse.g, pLight->Diffuse.b, pLight->Ambient.r,
                pLight->Ambient.g, pLight->Ambient.b, pLight->Direction.x, pLight->Direction.y, pLight->Direction.z);
    if (pLight && Index < MAX_LIGHTS)
        g_light[Index] = *pLight;
    if (g_dev && pLight)
        IDirect3DDevice9Ex_SetLight(g_dev, Index, pLight);
    return S_OK;
}

static HRESULT XBAPI hle_D3DDevice_LightEnable(DWORD Index, BOOL Enable)
{
    if (Index < MAX_LIGHTS)
        g_light_on[Index] = Enable;
    if (g_dev)
        IDirect3DDevice9Ex_LightEnable(g_dev, Index, Enable);
    return S_OK;
}

/* The host viewport stays the full render target: programs output screen-space pixels, which
 * the vertex epilogue maps over the whole target. The Xbox viewport feeds c-38/c-37, and its
 * clipping becomes a scissor rect (split screen; ReWhacked). */
static HRESULT XBAPI hle_D3DDevice_SetViewport(const D3DVIEWPORT9 *pViewport)
{
    const D3DVIEWPORT9 *v = pViewport;
    set_screen_constants(pViewport);
    g_xvp = *pViewport;
    if (g_dev) {
        int full = v->X == 0 && v->Y == 0 && v->Width >= g_tw && v->Height >= g_th;
        g_vp_rect.left = (LONG)(v->X * g_tsx + 0.5f);
        g_vp_rect.top = (LONG)(v->Y * g_tsy + 0.5f);
        g_vp_rect.right = (LONG)((v->X + v->Width) * g_tsx + 0.5f);
        g_vp_rect.bottom = (LONG)((v->Y + v->Height) * g_tsy + 0.5f);
        g_vp_partial = !full;
        if (hudkit_split_viewport(v->Width, v->Height, g_tw, g_th))
            g_split_frame = g_frame;
        if (g_vp_partial)
            IDirect3DDevice9Ex_SetScissorRect(g_dev, &g_vp_rect);
        st_render(g_dev, D3DRS_SCISSORTESTENABLE, g_vp_partial ? TRUE : FALSE);
        {
            SURVEY(16)
            log_printf("d3d: viewport %lu,%lu %lux%lu z %.2f-%.2f%s\n", v->X, v->Y, v->Width, v->Height,
                       (double)v->MinZ, (double)v->MaxZ, g_vp_partial ? " (clipped)" : "");
        }
    }
    return S_OK;
}

/* Render-to-texture. Each Xbox texture used as a render target (the engine's 512x512 and
 * 128x128 LIN_R5G6B5 targets, set through renderer slot 42 and the camera apply methods) gets a
 * host render-target texture at the render scale and its own depth surface (D3D9 needs depth at
 * least as large as the target). It is found by the texture's data address (the same for the
 * texture and its level-0 surface), and prepare_draw binds it wherever the game samples that
 * texture. Linear formats are sampled with texel coordinates, so the game size gives the scale. */
#define MAX_RT 64
typedef struct RenderTarget {
    DWORD data;          /* Xbox texture data address (the key) */
    UINT w, h;           /* game size */
    UINT hw, hh;         /* host size */
    int linear;          /* texel-addressed format */
    uint32_t xfmt;       /* the game's format */
    UINT pitch;          /* the game's row pitch (linear formats) */
    D3DFORMAT format;    /* host format */
    IDirect3DTexture9 *tex;
    IDirect3DSurface9 *surf, *depth;
    IDirect3DSurface9 *shrunk, *sys; /* game-size copy and its CPU side, made at the first read back */
    int read_back;       /* logged once */
} RenderTarget;
static RenderTarget g_rt[MAX_RT];
static unsigned g_rt_count; /* places used so far; some may be empty again (rt_forget) */
static const RenderTarget *g_rt_shrink_to; /* the small target being drawn through the big one */

static void rt_release_host(RenderTarget *r)
{
    if (r->depth)
        IDirect3DSurface9_Release(r->depth);
    if (r->surf)
        IDirect3DSurface9_Release(r->surf);
    if (r->tex)
        IDirect3DTexture9_Release(r->tex);
    r->tex = NULL;
    r->surf = r->depth = NULL;
}

/* (Re)create a render target's host texture and depth at the current render scale. */
static int rt_create_host(RenderTarget *r)
{
    rt_release_host(r);
    r->hw = (UINT)(r->w * g_sx + 0.5f);
    r->hh = (UINT)(r->h * g_sy + 0.5f);
    if (r->hw > 4096)
        r->hw = 4096;
    if (r->hh > 4096)
        r->hh = 4096;
    return SUCCEEDED(IDirect3DDevice9Ex_CreateTexture(g_dev, r->hw, r->hh, 1, D3DUSAGE_RENDERTARGET, r->format,
                                                      D3DPOOL_DEFAULT, &r->tex, NULL)) &&
           SUCCEEDED(IDirect3DTexture9_GetSurfaceLevel(r->tex, 0, &r->surf)) &&
           SUCCEEDED(IDirect3DDevice9Ex_CreateDepthStencilSurface(g_dev, r->hw, r->hh, D3DFMT_D24S8,
                                                                 D3DMULTISAMPLE_NONE, 0, TRUE, &r->depth, NULL));
}

static const RenderTarget *rt_find(DWORD data)
{
    for (unsigned i = 0; i < g_rt_count; i++)
        if (g_rt[i].data == data && data)
            return &g_rt[i];
    return NULL;
}

static int rt_in_use(DWORD data)
{
    return (g_cur_rt && g_cur_rt->data == data) || (g_rt_shrink_to && g_rt_shrink_to->data == data);
}

/* The game has freed the texture: its place in g_rt is empty (data 0) until rt_get needs one. */
static void rt_forget(DWORD data)
{
    RenderTarget *r = (RenderTarget *)rt_find(data);
    if (!r)
        return;
    if (r->shrunk)
        IDirect3DSurface9_Release(r->shrunk);
    if (r->sys)
        IDirect3DSurface9_Release(r->sys);
    rt_release_host(r);
    memset(r, 0, sizeof *r);
}

static const RenderTarget *rt_get(const XD3DSurface *s)
{
    const XD3DPixelContainer *c = &s->Container;
    uint32_t f = XFMT_FORMAT(c->Format);
    RenderTarget *r;
    unsigned n = 0;
    const RenderTarget *found = rt_find(c->Resource.Data);
    D3DFORMAT hf = (f == XD3DFMT_A8R8G8B8 || f == XD3DFMT_LIN_A8R8G8B8 || f == XD3DFMT_A4R4G4B4 ||
                    f == XD3DFMT_LIN_A4R4G4B4 || f == XD3DFMT_A1R5G5B5 || f == XD3DFMT_LIN_A1R5G5B5)
                       ? D3DFMT_A8R8G8B8 : D3DFMT_X8R8G8B8;
    if (found)
        return found;
    while (n < g_rt_count && g_rt[n].data) /* a place rt_forget emptied, or a new one */
        n++;
    if (n >= MAX_RT || !c->Resource.Data)
        return NULL;
    r = &g_rt[n];
    memset(r, 0, sizeof *r);
    r->data = c->Resource.Data;
    r->w = c->Size ? XSIZE_WIDTH(c->Size) : 1u << XFMT_USIZE(c->Format);
    r->h = c->Size ? XSIZE_HEIGHT(c->Size) : 1u << XFMT_VSIZE(c->Format);
    r->linear = c->Size != 0;
    r->xfmt = f;
    r->pitch = c->Size ? XSIZE_PITCH(c->Size) : 0;
    r->format = hf;
    if (!rt_create_host(r)) {
        log_printf("d3d: render target %ux%u (format %02X) could not be created\n", r->w, r->h, f);
        rt_release_host(r);
        memset(r, 0, sizeof *r);
        return NULL;
    }
    log_printf("d3d: render target #%u: %ux%u format %02X%s at %08X -> host %ux%u\n", n, r->w, r->h, f,
               r->linear ? " (linear)" : "", r->data, r->hw, r->hh);
    if (n == g_rt_count)
        g_rt_count++;
    return r;
}

/* The game locks a render target's memory to read what was drawn (on the Xbox a render target
 * is plain memory): the graffiti sheet a stage builds from a custom design at load draws the
 * design into a 1024x1024 target and copies it out with the CPU. Here the drawing is on the
 * host GPU, so it is copied back first: shrunk to the game size, then written in the game's
 * format. Only on a lock, so targets the game only samples cost nothing. */
static void rt_read_back(DWORD data)
{
    RenderTarget *r = NULL;
    D3DLOCKED_RECT lr;
    for (unsigned i = 0; i < g_rt_count && data; i++)
        if (g_rt[i].linear && data >= g_rt[i].data && data < g_rt[i].data + g_rt[i].pitch * g_rt[i].h)
            r = &g_rt[i];
    if (!r || !g_dev || !r->surf)
        return;
    if (!r->shrunk &&
        (FAILED(IDirect3DDevice9Ex_CreateRenderTarget(g_dev, r->w, r->h, r->format, D3DMULTISAMPLE_NONE, 0, FALSE,
                                                      &r->shrunk, NULL)) ||
         FAILED(IDirect3DDevice9Ex_CreateOffscreenPlainSurface(g_dev, r->w, r->h, r->format, D3DPOOL_SYSTEMMEM,
                                                               &r->sys, NULL)))) {
        log_printf("d3d: render target at %08X could not be read back\n", r->data);
        r->pitch = 0; /* not again */
        return;
    }
    if (FAILED(IDirect3DDevice9Ex_StretchRect(g_dev, r->surf, NULL, r->shrunk, NULL, D3DTEXF_LINEAR)) ||
        FAILED(IDirect3DDevice9Ex_GetRenderTargetData(g_dev, r->shrunk, r->sys)) ||
        FAILED(IDirect3DSurface9_LockRect(r->sys, &lr, NULL, D3DLOCK_READONLY)))
        return;
    if (!pack_rt_pixels(r->xfmt, (const DWORD *)lr.pBits, (unsigned)lr.Pitch / 4, r->w, r->h,
                        (unsigned char *)(UINT_PTR)r->data, r->pitch))
        TODO_ONCE("reading back a render target in this format");
    IDirect3DSurface9_UnlockRect(r->sys);
    if (!r->read_back++)
        log_printf("d3d: render target %ux%u format %02X at %08X read back for the CPU\n", r->w, r->h, r->xfmt,
                   r->data);
}

/* Current target's size in game pixels and the host/game scale (Clear, viewport, scissor,
 * pre-transformed vertices). */
static void set_target_metrics(UINT w, UINT h, float sx, float sy)
{
    g_tw = w;
    g_th = h;
    g_tsx = sx;
    g_tsy = sy;
    g_vconst[VSH_C_SCREEN][0] = 2.0f / (float)w;
    g_vconst[VSH_C_SCREEN][1] = -2.0f / (float)h;
    g_vp_partial = 0;
    st_render(g_dev, D3DRS_SCISSORTESTENABLE, FALSE);
}

/* The boost draws the scene into its 512x512 target and its 128x128 one on alternate frames,
 * and its full-screen picture always shows the 512x512: the picture moves at 30 fps while the
 * game runs at 60 (the user: "like half animation speed"). ReJet draws the 128x128
 * frames into the 512x512 target too and shrunk into the small one afterwards, for
 * the blur that samples it: a new picture every frame. */

static const RenderTarget *boost_big_target(const RenderTarget *r)
{
    if (!boost_small_target(d3d_boosting(), r->w, r->h))
        return NULL;
    for (unsigned i = 0; i < g_rt_count; i++)
        if (g_rt[i].w == 512 && g_rt[i].h == 512 && g_rt[i].format == r->format)
            return &g_rt[i];
    return NULL;
}

static void boost_shrink_done(void)
{
    const RenderTarget *big;
    if (!g_rt_shrink_to)
        return;
    big = boost_big_target(g_rt_shrink_to);
    if (big)
        IDirect3DDevice9Ex_StretchRect(g_dev, big->surf, NULL, g_rt_shrink_to->surf, NULL, D3DTEXF_LINEAR);
    g_rt_shrink_to = NULL;
}

static HRESULT XBAPI hle_D3DDevice_SetRenderTarget(XD3DSurface *pRenderTarget, XD3DSurface *pNewZStencil)
{
    const RenderTarget *r, *big;
    {
        SURVEY(12)
        log_printf("survey: SetRenderTarget %p%s fmt %08X size %08X, z %p%s (from %08X)\n", (void *)pRenderTarget,
                   pRenderTarget == &g_backbuffer ? " (back buffer)" : "",
                   pRenderTarget ? pRenderTarget->Container.Format : 0, pRenderTarget ? pRenderTarget->Container.Size : 0,
                   (void *)pNewZStencil, pNewZStencil == &g_depth ? " (depth)" : "",
                   (unsigned)(UINT_PTR)_ReturnAddress());
    }
    if (pRenderTarget && capture_active())
        capture_printf("target: %s, Xbox data %08X, depth %s (from %08X)\n",
                pRenderTarget == &g_backbuffer ? "back buffer" : "texture", pRenderTarget->Container.Resource.Data,
                pNewZStencil ? "yes" : "none", (unsigned)(UINT_PTR)_ReturnAddress());
    if (!g_dev || !pRenderTarget)
        return S_OK;
    boost_shrink_done();
    if (pRenderTarget == &g_backbuffer) {
        if (g_cur_rt) {
            IDirect3DDevice9Ex_SetRenderTarget(g_dev, 0, g_host_bb);
            IDirect3DDevice9Ex_SetDepthStencilSurface(g_dev, pNewZStencil ? g_host_depth : NULL);
            g_cur_rt = NULL;
            set_target_metrics(g_xw, g_xh, g_sx, g_sy);
        }
        else {
            IDirect3DDevice9Ex_SetDepthStencilSurface(g_dev, pNewZStencil ? g_host_depth : NULL);
        }
        return S_OK;
    }
    r = rt_get(pRenderTarget);
    if (!r)
        return S_OK;
    big = boost_big_target(r);
    if (big) {
        IDirect3DDevice9Ex_SetRenderTarget(g_dev, 0, big->surf);
        IDirect3DDevice9Ex_SetDepthStencilSurface(g_dev, pNewZStencil ? big->depth : NULL);
        g_cur_rt = r;
        g_rt_shrink_to = r;
        set_target_metrics(r->w, r->h, (float)big->hw / (float)r->w, (float)big->hh / (float)r->h);
        return S_OK;
    }
    IDirect3DDevice9Ex_SetRenderTarget(g_dev, 0, r->surf);
    IDirect3DDevice9Ex_SetDepthStencilSurface(g_dev, pNewZStencil ? r->depth : NULL);
    g_cur_rt = r;
    set_target_metrics(r->w, r->h, (float)r->hw / (float)r->w, (float)r->hh / (float)r->h);
    return S_OK;
}

/* ReJet menu: resolution or VSync changed. Called on the game thread inside Swap (between
 * frames). ResetEx gives the back buffer and depth their new size; D3D9Ex keeps textures,
 * shaders and buffers, but resets device state, so what ReJet has set is put back, and the
 * render-target textures are recreated at the new scale (the game redraws them every frame). */
static void change_display(void)
{
    D3DPRESENT_PARAMETERS hp = g_hp;
    UINT w, h = (UINT)g_settings.height;
    g_settings.width = ((int)((float)h * settings_aspect_ratio(g_settings.aspect) + 0.5f) + 1) & ~1;
    w = (UINT)g_settings.width;
    HRESULT hr;
    if (!g_dev)
        return;
    hp.BackBufferWidth = w;
    hp.BackBufferHeight = h;
    hp.PresentationInterval = g_settings.vsync ? D3DPRESENT_INTERVAL_ONE : D3DPRESENT_INTERVAL_IMMEDIATE;
    if (hp.BackBufferWidth == g_hp.BackBufferWidth && hp.BackBufferHeight == g_hp.BackBufferHeight &&
        hp.PresentationInterval == g_hp.PresentationInterval && msaa_wanted() == g_ms_type &&
        g_settings.high_frame_rate == smooth_is_set())
        return;
    photo_device_reset();
    smooth_lost();
    msaa_release(); /* the scene surfaces are made again at the new size */
    winframe_release(); /* and the window-sized frame at the next present */
    g_win_failed = 0;
    hr = IDirect3DDevice9Ex_ResetEx(g_dev, &hp, NULL);
    if (FAILED(hr)) {
        log_printf("d3d: ResetEx to %ux%u failed (%08lX); keeping %ux%u\n", w, h, hr, g_hw, g_hh);
        hp = g_hp;
        if (FAILED(IDirect3DDevice9Ex_ResetEx(g_dev, &hp, NULL)))
            log_printf("d3d: ResetEx back to %ux%u failed too\n", g_hw, g_hh);
        g_settings.width = (int)g_hw;
        g_settings.height = (int)g_hh;
    }
    else {
        g_hp = hp;
        g_hw = w;
        g_hh = h;
        g_sx = (float)g_hw / (float)g_xw;
        g_sy = (float)g_hh / (float)g_xh;
    }
    smooth_set(g_dev, g_settings.high_frame_rate); /* before any state is set again */
    msaa_setup();
    for (unsigned i = 0; i < g_rt_count; i++)
        if (g_rt[i].data && !rt_create_host(&g_rt[i]))
            log_printf("d3d: render target #%u could not be recreated\n", i);
    if (g_proj && (g_xform_set & 2)) { /* the new aspect into the game's projection */
        widescreen_projection(g_proj);
        g_xform[1] = *g_proj;
    }
    /* state D3D9 forgot */
    st_forget();
    st_render(g_dev, D3DRS_ZFUNC, depth_func(D3DCMP_LESSEQUAL));
    for (unsigned i = 0; i < 256; i++)
        if (g_rs_set[i])
            st_render(g_dev, (D3DRENDERSTATETYPE)i, i == D3DRS_ZFUNC ? depth_func(g_rs[i]) : g_rs[i]);
    for (DWORD i = 0; i < 10; i++)
        if (g_xform_set & (1u << i))
            IDirect3DDevice9Ex_SetTransform(g_dev, host_transform(i), &g_xform[i]);
    IDirect3DDevice9Ex_SetMaterial(g_dev, &g_material);
    for (DWORD i = 0; i < MAX_LIGHTS; i++) {
        if (g_light[i].Type)
            IDirect3DDevice9Ex_SetLight(g_dev, i, &g_light[i]);
        IDirect3DDevice9Ex_LightEnable(g_dev, i, g_light_on[i]);
    }
    g_rt_shrink_to = NULL; /* the rest of this pass goes to the small target itself */
    if (g_cur_rt) {
        IDirect3DDevice9Ex_SetRenderTarget(g_dev, 0, g_cur_rt->surf);
        IDirect3DDevice9Ex_SetDepthStencilSurface(g_dev, g_cur_rt->depth);
        set_target_metrics(g_cur_rt->w, g_cur_rt->h, (float)g_cur_rt->hw / (float)g_cur_rt->w,
                           (float)g_cur_rt->hh / (float)g_cur_rt->h);
    }
    else
        set_target_metrics(g_xw, g_xh, g_sx, g_sy);
    log_printf("d3d: display changed: rendering at %ux%u, vsync %s\n", g_hw, g_hh, g_settings.vsync ? "on" : "off");
}

void d3d_capture_details(const char *dir, FILE *f)
{
    char path[MAX_PATH];
    for (unsigned i = 0; i < g_rt_count; i++) {
        if (!g_rt[i].data)
            continue;
        snprintf(path, sizeof path, "%s\\rendertarget%u_%ux%u.bmp", dir, i, g_rt[i].w, g_rt[i].h);
        capture_save_surface(g_rt[i].surf, path);
    }
    if (!f)
        return;
    fprintf(f, "frame %lu, vblank %lu, %lu draws\nrender %ux%u, game %ux%u\nrender targets: %u\n", g_frame,
            vblank_now(), g_draws, g_hw, g_hh, g_xw, g_xh, g_rt_count);
    for (unsigned i = 0; i < g_rt_count; i++)
        fprintf(f, "  #%u: %ux%u%s, Xbox data %08lX, host %ux%u\n", i, g_rt[i].w, g_rt[i].h,
                g_rt[i].linear ? " linear" : "", g_rt[i].data, g_rt[i].hw, g_rt[i].hh);
    fprintf(f, "Xbox render-state array at 0x19EBA0 (index: values), at the end of the frame:\n");
    for (unsigned i = 0; i < 0xC0; i += 8) {
        const DWORD *x = (const DWORD *)(UINT_PTR)GA(0x0019EBA0u) + i;
        fprintf(f, "  %3u: %08lX %08lX %08lX %08lX %08lX %08lX %08lX %08lX\n", i, x[0], x[1], x[2], x[3], x[4],
                x[5], x[6], x[7]);
    }
}

/* CopyRects(src, rects, count, dst, points): surface-to-surface copies on the GPU. JSRF's boost
 * effect copies the picture into its 512x512 / 128x128 textures this way; without the copy
 * they kept old contents and the screen went grey and red. Sources: the back buffer or a
 * render-target texture; the destination becomes (or is) a render-target texture, which later
 * draws sample. Rectangles are in game pixels of each surface and scaled to host pixels. */
static HRESULT XBAPI hle_D3DDevice_CopyRects(XD3DSurface *pSrc, const RECT *pSrcRects, UINT cRects, XD3DSurface *pDst,
                                             const POINT *pDstPoints)
{
    IDirect3DSurface9 *src;
    const RenderTarget *s = NULL, *d;
    float ssx, ssy;
    UINT sw, sh;
    {
        SURVEY(12)
        log_printf("survey: CopyRects %p%s -> %p, %u rects (first %ld,%ld-%ld,%ld) (from %08X)\n", (void *)pSrc,
                   pSrc == &g_backbuffer ? " (back buffer)" : "", (void *)pDst, cRects,
                   pSrcRects ? pSrcRects->left : 0, pSrcRects ? pSrcRects->top : 0, pSrcRects ? pSrcRects->right : 0,
                   pSrcRects ? pSrcRects->bottom : 0, (unsigned)(UINT_PTR)_ReturnAddress());
    }
    if (pSrc && pDst && capture_active())
        capture_printf("copyrects: %08X%s -> %08X%s, %u rects (from %08X)\n", pSrc->Container.Resource.Data,
                pSrc == &g_backbuffer ? " (back buffer)" : "", pDst->Container.Resource.Data,
                pDst == &g_backbuffer ? " (back buffer)" : "", cRects, (unsigned)(UINT_PTR)_ReturnAddress());
    if (!g_dev || !pSrc || !pDst)
        return S_OK;
    if (pSrc == &g_backbuffer) {
        src = g_host_bb;
        ssx = g_sx;
        ssy = g_sy;
        sw = g_xw;
        sh = g_xh;
    }
    else if ((s = rt_find(pSrc->Container.Resource.Data)) != NULL) {
        src = s->surf;
        ssx = (float)s->hw / (float)s->w;
        ssy = (float)s->hh / (float)s->h;
        sw = s->w;
        sh = s->h;
    }
    else {
        TODO_ONCE("CopyRects from a texture the GPU has not drawn");
        return S_OK;
    }
    if (pDst == &g_backbuffer || !(d = rt_get(pDst))) {
        TODO_ONCE("CopyRects to the back buffer");
        return S_OK;
    }
    if (g_in_scene) { /* copies go between scenes */
        IDirect3DDevice9Ex_EndScene(g_dev);
        g_in_scene = 0;
    }
    if (src == g_ms_bb && g_ms_bb) { /* a multisampled surface can't be copied part by part: resolve it */
        msaa_resolve();
        src = g_real_bb;
    }
    {
        float dsx = (float)d->hw / (float)d->w, dsy = (float)d->hh / (float)d->h;
        UINT n = (cRects && pSrcRects) ? cRects : 1;
        for (UINT i = 0; i < n; i++) {
            RECT sr = pSrcRects && cRects ? pSrcRects[i] : (RECT){0, 0, (LONG)sw, (LONG)sh};
            POINT p = pDstPoints ? pDstPoints[i] : (POINT){sr.left, sr.top};
            RECT hs = {(LONG)(sr.left * ssx), (LONG)(sr.top * ssy), (LONG)(sr.right * ssx), (LONG)(sr.bottom * ssy)};
            RECT hd = {(LONG)(p.x * dsx), (LONG)(p.y * dsy), (LONG)((p.x + sr.right - sr.left) * dsx),
                       (LONG)((p.y + sr.bottom - sr.top) * dsy)};
            if (hd.right > (LONG)d->hw)
                hd.right = (LONG)d->hw;
            if (hd.bottom > (LONG)d->hh)
                hd.bottom = (LONG)d->hh;
            if (hs.right > hs.left && hs.bottom > hs.top && hd.right > hd.left && hd.bottom > hd.top)
                IDirect3DDevice9Ex_StretchRect(g_dev, src, &hs, d->surf, &hd, D3DTEXF_LINEAR);
        }
    }
    return S_OK;
}

/* ------------------------------------------------------------------ textures and streams */

static HRESULT XBAPI hle_D3DDevice_SetTexture(DWORD Stage, const XD3DPixelContainer *pTexture)
{
    {
        SURVEY(24)
        if (pTexture)
            log_printf("survey: SetTexture stage %lu %p data %08X format %08X (fmt %02X dim %u mips %u %ux%u) size "
                       "%08X\n", Stage, (const void *)pTexture, pTexture->Resource.Data, pTexture->Format,
                       XFMT_FORMAT(pTexture->Format), XFMT_DIMENSION(pTexture->Format), XFMT_MIPMAPS(pTexture->Format),
                       1u << XFMT_USIZE(pTexture->Format), 1u << XFMT_VSIZE(pTexture->Format), pTexture->Size);
    }
    if (Stage < 4)
        g_textures[Stage] = pTexture;
    return S_OK;
}

/* The texture set on a stage, with a reference for the caller (0x18E990). The game's one use (0x151A50) puts stage 0's
 * texture on stage 3 as well, for a lightning effect (issue 13), then releases it. */
static void XBAPI hle_D3DDevice_GetTexture2(DWORD Stage, XD3DPixelContainer **ppTexture)
{
    XD3DPixelContainer *t = Stage < 4 ? (XD3DPixelContainer *)g_textures[Stage] : NULL;
    if (t && (t->Resource.Common & XD3DCOMMON_REFCOUNT_MASK)) /* at 0 it already waits to be freed: once is enough */
        hle_D3DResource_AddRef(&t->Resource);
    *ppTexture = t;
}

/* Xbox index buffers are plain memory. The engine computes the index pointer for
 * DrawIndexedVertices as D3D__IndexData + start (0x15697A), so SetIndices sets it, as the
 * original does. */
static HRESULT XBAPI hle_D3DDevice_SetIndices(const XD3DResource *pIndexData, UINT BaseVertexIndex)
{
    *(DWORD *)(UINT_PTR)D3D_INDEX_DATA_GLOBAL = pIndexData ? pIndexData->Data : 0;
    g_base_vertex = BaseVertexIndex;
    return S_OK;
}

static HRESULT XBAPI hle_D3DDevice_SetStreamSource(UINT Stream, XD3DResource *pStreamData, UINT Stride)
{
    if (Stream == 0) {
        g_stream_vb = pStreamData;
        g_stream_stride = Stride;
    }
    else {
        TODO_ONCE("SetStreamSource on streams other than 0");
    }
    return S_OK;
}

/* ------------------------------------------------------------------ drawing */

/* Debugging: REJET_DRAWLOG=<frame> lists that frame's draws with the states that decide how
 * they look (shader, texture, blend, alpha test, depth, stencil, cull). */
static DWORD g_dl_prim, g_dl_count;
static const BYTE *g_dl_verts; /* a small draw-up's vertices, dumped into captures */
static UINT g_dl_stride;
static const WORD *g_dl_idx; /* its indices, if indexed */
static DWORD g_dl_callers[8]; /* the game functions behind this draw (find_game_callers) */


/* Bug captures: where two draws meet at the same depth (2026-12-16, the shimmering windows). Every 8 game pixels,
 * each fixed-function 3D draw on the back buffer that covers the point is noted with its depth; at the end of the
 * frame, pairs of draws whose depths there differ by less than PROBE_EPS are listed with how often and by how much.
 * A later draw only shows through where its depth is <= the earlier one's (ZFUNC 4, LESSEQUAL), so a pair with
 * mixed signs is two surfaces fighting. */
#define PROBE_STEP 4
#define PROBE_W (1920 / PROBE_STEP)
#define PROBE_H (1080 / PROBE_STEP)
#define PROBE_HITS 6
#define PROBE_EPS 1e-6f /* a few steps of a 24-bit depth buffer */
typedef struct { ULONG draw; float depth; float tri[3][3]; WORD idx[3]; } ProbeHit; /* its triangle, model space */
static ProbeHit g_probe[PROBE_H][PROBE_W][PROBE_HITS];
static BYTE g_probe_n[PROBE_H][PROBE_W];
static ULONG g_probe_frame = (ULONG)-1;

typedef struct { ULONG a, b; unsigned points, later_behind; float min_d, max_d; int px, py; DWORD ta, tb; ProbeHit ha, hb; } ProbePair;
#define PROBE_MAX_DRAWS 4096
static DWORD g_probe_tex[PROBE_MAX_DRAWS]; /* each draw's stage 0 texture, by draw number - first */
static ULONG g_probe_first;

static void probe_draw(void)
{
    D3DMATRIX wv, wvp;
    int gw = (int)g_xw, gh = (int)g_xh, nw, nh;
    DWORD tris, k;
    if (g_cur_rt || (g_cur_vs & 1) || (g_cur_vs & D3DFVF_POSITION_MASK) != D3DFVF_XYZ || (g_xform_set & 3) != 3 ||
        !g_dl_verts || g_dl_stride < 12 || !g_rs[D3DRS_ZENABLE])
        return;
    if (g_probe_frame != g_frame) {
        memset(g_probe_n, 0, sizeof g_probe_n);
        g_probe_frame = g_frame;
        g_probe_first = g_draws;
    }
    if (g_draws - g_probe_first < PROBE_MAX_DRAWS)
        g_probe_tex[g_draws - g_probe_first] = g_textures[0] ? g_textures[0]->Resource.Data : 0;
    nw = gw / PROBE_STEP < PROBE_W ? gw / PROBE_STEP : PROBE_W;
    nh = gh / PROBE_STEP < PROBE_H ? gh / PROBE_STEP : PROBE_H;
    wv = mat_mul(&g_xform[6], &g_xform[0]);
    wvp = mat_mul(&wv, &g_xform[1]);
    switch (g_dl_prim) {
    case 5: tris = g_dl_count / 3; break;
    case 6: case 7: tris = g_dl_count >= 3 ? g_dl_count - 2 : 0; break;
    case 8: tris = g_dl_count / 4 * 2; break;
    default: return;
    }
    for (k = 0; k < tris; k++) {
        DWORD v[3];
        float sx[3], sy[3], sz[3], m[3][3];
        WORD mi[3];
        int ok = 1;
        switch (g_dl_prim) {
        case 5: v[0] = 3 * k, v[1] = 3 * k + 1, v[2] = 3 * k + 2; break;
        case 6: v[0] = k, v[1] = k + 1, v[2] = k + 2; break;
        case 7: v[0] = 0, v[1] = k + 1, v[2] = k + 2; break;
        default: v[0] = 4 * (k / 2), v[1] = v[0] + 1 + (k & 1), v[2] = v[0] + 2 + (k & 1); break;
        }
        for (int i = 0; i < 3 && ok; i++) {
            const float *q = (const float *)(g_dl_verts + (SIZE_T)(g_dl_idx ? g_dl_idx[v[i]] : v[i]) * g_dl_stride);
            memcpy(m[i], q, sizeof m[i]);
            mi[i] = (WORD)(g_dl_idx ? g_dl_idx[v[i]] : v[i]);
            float x = q[0] * wvp._11 + q[1] * wvp._21 + q[2] * wvp._31 + wvp._41;
            float y = q[0] * wvp._12 + q[1] * wvp._22 + q[2] * wvp._32 + wvp._42;
            float z = q[0] * wvp._13 + q[1] * wvp._23 + q[2] * wvp._33 + wvp._43;
            float w = q[0] * wvp._14 + q[1] * wvp._24 + q[2] * wvp._34 + wvp._44;
            if (!(w > 1e-6f))
                ok = 0;
            else {
                sx[i] = (x / w + 1.0f) * 0.5f * gw, sy[i] = (1.0f - y / w) * 0.5f * gh, sz[i] = z / w;
            }
        }
        if (!ok)
            continue;
        {
            float area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (sy[1] - sy[0]);
            float x0 = fminf(sx[0], fminf(sx[1], sx[2])), x1 = fmaxf(sx[0], fmaxf(sx[1], sx[2]));
            float y0 = fminf(sy[0], fminf(sy[1], sy[2])), y1 = fmaxf(sy[0], fmaxf(sy[1], sy[2]));
            int i0, i1, j0, j1;
            if (fabsf(area) < 1e-6f)
                continue;
            i0 = (int)ceilf(x0 / PROBE_STEP - 0.5f), i1 = (int)floorf(x1 / PROBE_STEP - 0.5f);
            j0 = (int)ceilf(y0 / PROBE_STEP - 0.5f), j1 = (int)floorf(y1 / PROBE_STEP - 0.5f);
            i0 = i0 < 0 ? 0 : i0, j0 = j0 < 0 ? 0 : j0;
            i1 = i1 >= nw ? nw - 1 : i1, j1 = j1 >= nh ? nh - 1 : j1;
            for (int j = j0; j <= j1; j++)
                for (int i = i0; i <= i1; i++) {
                    float px = (i + 0.5f) * PROBE_STEP, py = (j + 0.5f) * PROBE_STEP;
                    float b0 = ((sx[1] - px) * (sy[2] - py) - (sx[2] - px) * (sy[1] - py)) / area;
                    float b1 = ((sx[2] - px) * (sy[0] - py) - (sx[0] - px) * (sy[2] - py)) / area;
                    float b2 = 1.0f - b0 - b1, d;
                    BYTE *n = &g_probe_n[j][i];
                    if (b0 < 0 || b1 < 0 || b2 < 0)
                        continue;
                    d = b0 * sz[0] + b1 * sz[1] + b2 * sz[2];
                    if (d < 0.0f || d > 1.0f)
                        continue;
                    if (*n && g_probe[j][i][*n - 1].draw == g_draws) /* the same draw again (overlapping triangles) */
                        continue;
                    if (*n < PROBE_HITS) {
                        g_probe[j][i][*n].draw = g_draws, g_probe[j][i][*n].depth = d;
                        memcpy(g_probe[j][i][*n].tri, m, sizeof m);
                        memcpy(g_probe[j][i][*n].idx, mi, sizeof mi);
                        (*n)++;
                    }
                }
        }
    }
}

static void probe_report(void)
{
    static ProbePair pairs[256];
    unsigned np = 0;
    if (g_probe_frame != g_frame)
        return;
    for (int j = 0; j < PROBE_H; j++)
        for (int i = 0; i < PROBE_W; i++)
            for (int a = 0; a < g_probe_n[j][i]; a++)
                for (int b = a + 1; b < g_probe_n[j][i]; b++) {
                    const ProbeHit *ha = &g_probe[j][i][a], *hb = &g_probe[j][i][b];
                    float d = hb->depth - ha->depth;
                    unsigned p;
                    if (fabsf(d) >= PROBE_EPS)
                        continue;
                    for (p = 0; p < np && (pairs[p].a != ha->draw || pairs[p].b != hb->draw); p++)
                        ;
                    if (p == np) {
                        if (np == 256)
                            continue;
                        memset(&pairs[np], 0, sizeof pairs[np]);
                        pairs[np].a = ha->draw, pairs[np].b = hb->draw;
                        pairs[np].min_d = pairs[np].max_d = d;
                        pairs[np].ha = *ha, pairs[np].hb = *hb;
                        pairs[np].px = i * PROBE_STEP + PROBE_STEP / 2, pairs[np].py = j * PROBE_STEP + PROBE_STEP / 2;
                        pairs[np].ta = ha->draw - g_probe_first < PROBE_MAX_DRAWS ? g_probe_tex[ha->draw - g_probe_first] : 0;
                        pairs[np].tb = hb->draw - g_probe_first < PROBE_MAX_DRAWS ? g_probe_tex[hb->draw - g_probe_first] : 0;
                        np++;
                    }
                    pairs[p].points++;
                    pairs[p].later_behind += d > 0.0f;
                    pairs[p].min_d = fminf(pairs[p].min_d, d), pairs[p].max_d = fmaxf(pairs[p].max_d, d);
                }
    capture_printf("\nsame-depth pairs (every %d game pixels, depth within %g; later draw behind = it loses there):\n",
                   PROBE_STEP, PROBE_EPS);
    for (unsigned p = 0; p < np; p++)
        capture_printf("  draws %lu (t0 @%08lX) and %lu (t0 @%08lX): %u points, later behind at %u, depth diff %.3g .. %.3g, "
                       "e.g. at %d,%d\n", pairs[p].a, pairs[p].ta, pairs[p].b, pairs[p].tb, pairs[p].points,
                       pairs[p].later_behind, pairs[p].min_d, pairs[p].max_d, pairs[p].px, pairs[p].py);
    for (unsigned p = 0; p < np; p++) { /* their triangles where they tie: the same corners, or one lying on another */
        const ProbeHit *h[2] = {&pairs[p].ha, &pairs[p].hb};
        if (pairs[p].points < 4)
            continue;
        capture_printf("  draws %lu / %lu at %d,%d:\n", pairs[p].a, pairs[p].b, pairs[p].px, pairs[p].py);
        for (int s = 0; s < 2; s++)
            capture_printf("    %lu: v%u (%.9g %.9g %.9g) v%u (%.9g %.9g %.9g) v%u (%.9g %.9g %.9g)\n", h[s]->draw,
                           h[s]->idx[0], h[s]->tri[0][0], h[s]->tri[0][1], h[s]->tri[0][2], h[s]->idx[1],
                           h[s]->tri[1][0], h[s]->tri[1][1], h[s]->tri[1][2], h[s]->idx[2], h[s]->tri[2][0],
                           h[s]->tri[2][1], h[s]->tri[2][2]);
    }
    if (!np)
        capture_printf("  none\n");
}

static void draw_log(void)
{
    static long at = -2;
    const XD3DPixelContainer *t = g_textures[0];
    char line[512];
    int capture = capture_active();
    if (at == -2) {
        at = env_long("REJET_DRAWLOG", -1);
    }
    if (!capture && (at < 0 || g_frame != (ULONG)at))
        return;
    snprintf(line, sizeof line,
             "drawlog %4lu: prim %lu x%-5lu %s %-4lu ps %-3ld t0 %02X %4ux%-4u%s @%08X blend %lu %lu/%lu at %lu/%lu "
             "z %lu/%lu/%lu st %lu/%lu/%lu/%lu cull %lX front %lX%s",
             g_draws, g_dl_prim, g_dl_count, (g_cur_vs & 1) ? "vs " : "fvf", (g_cur_vs & 1) ? g_cur_vs >> 1 : g_cur_vs,
             (g_cur_ps & 1) ? (long)(g_cur_ps >> 1) : -1L, t ? XFMT_FORMAT(t->Format) : 0,
             t ? (t->Size ? XSIZE_WIDTH(t->Size) : 1u << XFMT_USIZE(t->Format)) : 0,
             t ? (t->Size ? XSIZE_HEIGHT(t->Size) : 1u << XFMT_VSIZE(t->Format)) : 0,
             t && rt_find(t->Resource.Data) ? " (rt)" : "", t ? t->Resource.Data : 0, g_rs[D3DRS_ALPHABLENDENABLE],
             g_rs[D3DRS_SRCBLEND], g_rs[D3DRS_DESTBLEND], g_rs[D3DRS_ALPHATESTENABLE], g_rs[D3DRS_ALPHAREF],
             g_rs[D3DRS_ZENABLE], g_rs[D3DRS_ZWRITEENABLE], g_rs[D3DRS_ZFUNC], g_rs[D3DRS_STENCILENABLE],
             g_rs[D3DRS_STENCILFUNC], g_rs[D3DRS_STENCILREF], g_rs[D3DRS_STENCILPASS], g_x_cull, g_x_front,
             g_cur_rt ? " -> rt" : "");
    if (capture) {
        probe_draw();
        capture_printf("%s\n", line + 8);
        capture_printf(
                "      stage0 colorop %lu args %lX %lX alphaop %lu args %lX %lX transform %lX | viewport %ld,%ld-%ld,%ld%s | lighting %lu\n",
                XTEXTURE_STATE[0][12], XTEXTURE_STATE[0][14], XTEXTURE_STATE[0][15], XTEXTURE_STATE[0][16],
                XTEXTURE_STATE[0][18], XTEXTURE_STATE[0][19], XTEXTURE_STATE[0][21], g_vp_rect.left, g_vp_rect.top, g_vp_rect.right,
                g_vp_rect.bottom, g_vp_partial ? " (clipped)" : "", g_rs[D3DRS_LIGHTING]);
        if (t) /* how the texture is sampled when small on screen: shimmer comes from too few mip levels or none used */
            capture_printf("      stage0 mips %u filter mag %lu min %lu mip %lu bias %lX maxlevel %lu\n",
                           t->Size ? 1u : (XFMT_MIPMAPS(t->Format) ? XFMT_MIPMAPS(t->Format) : 1u), XTEXTURE_STATE[0][3],
                           XTEXTURE_STATE[0][4], XTEXTURE_STATE[0][5], XTEXTURE_STATE[0][6], XTEXTURE_STATE[0][7]);
        for (int s = 1; s < 4; s++) { /* the other stages: multi-texture draws (decals, effects) */
            const XD3DPixelContainer *ts = g_textures[s];
            if (!ts && XTEXTURE_STATE[s][12] <= 1) /* empty and disabled */
                continue;
            capture_printf("      stage%d t %02X %ux%u%s @%08X colorop %lu args %lX %lX alphaop %lu texcoord %lX\n",
                    s, ts ? XFMT_FORMAT(ts->Format) : 0,
                    ts ? (ts->Size ? XSIZE_WIDTH(ts->Size) : 1u << XFMT_USIZE(ts->Format)) : 0,
                    ts ? (ts->Size ? XSIZE_HEIGHT(ts->Size) : 1u << XFMT_VSIZE(ts->Format)) : 0,
                    ts && rt_find(ts->Resource.Data) ? " (rt)" : "", ts ? ts->Resource.Data : 0,
                    XTEXTURE_STATE[s][12], XTEXTURE_STATE[s][14], XTEXTURE_STATE[s][15], XTEXTURE_STATE[s][16],
                    XTEXTURE_STATE[s][28]);
        }
        if (g_cur_vs & 1) { /* a vertex program: its declaration and constants c[96..135] once per program, then
                             * the constants that changed since the last listing (an object's colour, position) */
            static unsigned char listed[MAX_SHADERS];
            static ULONG listed_frame;
            static float last[136][4];
            unsigned i = g_cur_vs >> 1;
            if (listed_frame != g_frame) {
                memset(listed, 0, sizeof listed);
                listed_frame = g_frame;
            }
            if (i < MAX_SHADERS && !listed[i]) {
                listed[i] = 1;
                capture_printf("      vs %u declaration:", i);
                for (unsigned k = 0; k < g_vs_decl_n[i]; k++)
                    capture_printf(" %08lX", g_vs_decl[i][k]);
                capture_printf("\n");
                for (unsigned r = 96; r < 136; r++)
                    capture_printf("      c%u: %g %g %g %g\n", r, g_vconst[r][0], g_vconst[r][1],
                            g_vconst[r][2], g_vconst[r][3]);
            }
            else
                for (unsigned r = 96; r < 136; r++)
                    if (memcmp(last[r], g_vconst[r], sizeof last[r]))
                        capture_printf("      c%u: %g %g %g %g (changed)\n", r, g_vconst[r][0],
                                g_vconst[r][1], g_vconst[r][2], g_vconst[r][3]);
            memcpy(last[96], g_vconst[96], sizeof(float[4]) * 40);
        }
        if (g_textures[0] && tex_name(g_textures[0]))
            capture_printf("      t0 name %016llX\n", tex_name(g_textures[0]));
        if (g_dl_callers[0]) {
            capture_printf("      game callers:");
            for (int k = 0; k < 8 && g_dl_callers[k]; k++)
                capture_printf(" %08lX", g_dl_callers[k]);
            capture_printf("\n");
        }
        if (g_dl_verts && g_dl_stride >= 12 && g_dl_count) { /* the model-space z of the vertices drawn */
            float z0 = 1e30f, z1 = -1e30f;
            for (DWORD k = 0; k < g_dl_count; k++) {
                const float *q = (const float *)(g_dl_verts + (SIZE_T)(g_dl_idx ? g_dl_idx[k] : k) * g_dl_stride);
                z0 = q[2] < z0 ? q[2] : z0;
                z1 = q[2] > z1 ? q[2] : z1;
            }
            capture_printf("      z range %.7g .. %.7g%s\n", z0, z1, g_dl_idx ? " (indexed)" : "");
        }
        if (g_dl_verts && !(g_cur_vs & 1) && (g_cur_vs & D3DFVF_POSITION_MASK) == D3DFVF_XYZ &&
            (g_xform_set & 3) == 3) { /* where 3D vertices land: screen x, y in game pixels and depth 0..1 */
            D3DMATRIX wv = mat_mul(&g_xform[6], &g_xform[0]), wvp = mat_mul(&wv, &g_xform[1]);
            for (DWORD v = 0; v < g_dl_count && v < 4; v++) {
                const float *q = (const float *)(g_dl_verts + v * g_dl_stride);
                float x = q[0] * wvp._11 + q[1] * wvp._21 + q[2] * wvp._31 + wvp._41;
                float y = q[0] * wvp._12 + q[1] * wvp._22 + q[2] * wvp._32 + wvp._42;
                float z = q[0] * wvp._13 + q[1] * wvp._23 + q[2] * wvp._33 + wvp._43;
                float w = q[0] * wvp._14 + q[1] * wvp._24 + q[2] * wvp._34 + wvp._44;
                if (w != 0.0f)
                    capture_printf("      v%lu on screen: %.1f, %.1f depth %.7f\n", v, (x / w + 1.0f) * 0.5f * g_xw,
                                   (1.0f - y / w) * 0.5f * g_xh, z / w);
            }
        }
        if (g_dl_verts) /* raw vertices: all of small draws, the first 8 of others */
            for (DWORD v = 0; v < g_dl_count && v < 8; v++) {
                const DWORD *d = (const DWORD *)(g_dl_verts + v * g_dl_stride);
                capture_printf("      v%lu:", v);
                for (UINT k = 0; k < g_dl_stride / 4; k++)
                    capture_printf(" %08lX", d[k]);
                capture_printf("\n");
            }
    }
    else {
        log_printf("%s\n", line);
    }
}

/* Lighting states that D3D applies lazily at draw time: the engine writes them straight into
 * D3D's render-state array at 0x19EBA0 (XDK order: fog start/end at 84/85 and the 64.0 maximum
 * point size at 113 confirm the indices). Only fixed-function draws use them; the map screen is
 * drawn lit with materials, and came out white without them.
 * Lit vertices without a normal: D3D9 gives them ambient light only (black here), while the
 * NV2A keeps the last normal, which faces the light (the map's counter panel and icons). They
 * are drawn unlit with the material's fully lit colour as the texture factor instead. */
#define XRENDER_STATE ((const DWORD *)(UINT_PTR)GA(0x0019EBA0u))

static DWORD lit_colour_facing_light(void)
{
    const D3DMATERIAL9 *m = &g_material;
    DWORD a = XRENDER_STATE[105];
    float c[3] = {m->Emissive.r + m->Ambient.r * ((a >> 16) & 0xFF) / 255.0f,
                  m->Emissive.g + m->Ambient.g * ((a >> 8) & 0xFF) / 255.0f,
                  m->Emissive.b + m->Ambient.b * (a & 0xFF) / 255.0f};
    DWORD out = 0;
    for (unsigned i = 0; i < MAX_LIGHTS; i++) {
        if (!g_light_on[i])
            continue;
        c[0] += g_light[i].Ambient.r * m->Ambient.r + g_light[i].Diffuse.r * m->Diffuse.r;
        c[1] += g_light[i].Ambient.g * m->Ambient.g + g_light[i].Diffuse.g * m->Diffuse.g;
        c[2] += g_light[i].Ambient.b * m->Ambient.b + g_light[i].Diffuse.b * m->Diffuse.b;
    }
    for (unsigned i = 0; i < 3; i++)
        out |= (DWORD)(c[i] < 0 ? 0 : c[i] > 1 ? 255 : c[i] * 255 + 0.5f) << (16 - 8 * i);
    return out | (DWORD)(m->Diffuse.a < 0 ? 0 : m->Diffuse.a > 1 ? 255 : m->Diffuse.a * 255 + 0.5f) << 24;
}

static void apply_lazy_states(void)
{
    int lit = XRENDER_STATE[92] != 0 && (g_cur_vs & D3DFVF_POSITION_MASK) != D3DFVF_XYZRHW;
    if (lit && !(g_cur_vs & D3DFVF_NORMAL)) {
        rs(D3DRS_LIGHTING, FALSE);
        if (!(g_cur_vs & D3DFVF_DIFFUSE)) {
            rs(D3DRS_TEXTUREFACTOR, lit_colour_facing_light());
            for (DWORD s = 0; s < 4 && XTEXTURE_STATE[s][12] > 1; s++) { /* 1 = disable */
                static const D3DTEXTURESTAGESTATETYPE arg[6] = {D3DTSS_COLORARG0, D3DTSS_COLORARG1,
                    D3DTSS_COLORARG2, D3DTSS_ALPHAARG0, D3DTSS_ALPHAARG1, D3DTSS_ALPHAARG2};
                static const int idx[6] = {13, 14, 15, 17, 18, 19};
                if (s == 0 && !g_textures[0]) { /* the empty-stage rule disabled it: vertex colour */
                    st_stage(g_dev, s, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
                    st_stage(g_dev, s, D3DTSS_COLORARG1, D3DTA_TFACTOR);
                    st_stage(g_dev, s, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
                    st_stage(g_dev, s, D3DTSS_ALPHAARG1, D3DTA_TFACTOR);
                    break;
                }
                for (int k = 0; k < 6; k++) {
                    DWORD v = XTEXTURE_STATE[s][idx[k]];
                    if ((v & D3DTA_SELECTMASK) == D3DTA_DIFFUSE)
                        st_stage(g_dev, s, arg[k], (v & ~D3DTA_SELECTMASK) | D3DTA_TFACTOR);
                }
            }
        }
        return;
    }
    if (g_rs[D3DRS_TEXTUREFACTOR] != g_x_tfactor)
        rs(D3DRS_TEXTUREFACTOR, g_x_tfactor);
    rs(D3DRS_LIGHTING, lit);
    rs(D3DRS_SPECULARENABLE, XRENDER_STATE[93] != 0);
    rs(D3DRS_LOCALVIEWER, XRENDER_STATE[94] != 0);
    rs(D3DRS_COLORVERTEX, XRENDER_STATE[95] != 0);
    rs(D3DRS_SPECULARMATERIALSOURCE, XRENDER_STATE[100]);
    rs(D3DRS_DIFFUSEMATERIALSOURCE, XRENDER_STATE[101]);
    rs(D3DRS_AMBIENTMATERIALSOURCE, XRENDER_STATE[102]);
    rs(D3DRS_EMISSIVEMATERIALSOURCE, XRENDER_STATE[103]);
    rs(D3DRS_AMBIENT, XRENDER_STATE[105]);
}

static struct { /* d3d_own_paint */
    D3dPaintFn f;
    float scale, dx, dy;
    int depth;
    float grow, cx, cy; /* this draw: larger, about its origin's place in the view (-1 to 1) */
} g_paint;

#define PAINT_GROW 1.8f

void d3d_own_paint(D3dPaintFn f, float scale, float dx, float dy, int depth)
{
    if (!f && g_paint.f && g_dev) { /* back to what the game set */
        IDirect3DDevice9Ex_SetMaterial(g_dev, &g_material);
        st_render(g_dev, D3DRS_ZENABLE, g_rs[D3DRS_ZENABLE]);
        st_render(g_dev, D3DRS_ZWRITEENABLE, g_rs[D3DRS_ZWRITEENABLE]);
    }
    if (depth == 2 && g_dev)
        IDirect3DDevice9Ex_Clear(g_dev, 0, NULL, D3DCLEAR_ZBUFFER, 0, depth_value(1.0f), 0);
    g_paint.f = f;
    g_paint.scale = scale;
    g_paint.dx = dx;
    g_paint.dy = dy;
    g_paint.depth = depth;
    g_paint.grow = 1;
}

static void paint_place(D3DMATRIX *p)
{
    for (int r = 0; r < 4; r++) {
        p->m[r][0] = p->m[r][0] * g_paint.scale + p->m[r][3] * g_paint.dx;
        p->m[r][1] = p->m[r][1] * g_paint.scale + p->m[r][3] * g_paint.dy;
        p->m[r][0] = p->m[r][0] * g_paint.grow + p->m[r][3] * g_paint.cx * (1 - g_paint.grow);
        p->m[r][1] = p->m[r][1] * g_paint.grow + p->m[r][3] * g_paint.cy * (1 - g_paint.grow);
    }
}

/* 0: leave this draw out. */
static int paint_draw(void)
{
    D3DMATRIX p = g_xform[1], wv = mat_mul(&g_xform[6], &g_xform[0]), wvp;
    D3DMATERIAL9 m = {0};
    DWORD c = 0;
    float flat = 1, w;
    int kind;
    g_paint.grow = 1;
    paint_place(&p);
    wvp = mat_mul(&wv, &p);
    w = wvp._44 > 0.001f || wvp._44 < -0.001f ? wvp._44 : 1;
    kind = g_paint.f(&g_material.Diffuse.r, (wvp._41 / w + 1) / 2 * (float)g_hw, (1 - wvp._42 / w) / 2 * (float)g_hh, &c, &flat);
    if (!kind)
        return 0;
    if (kind == 2) {
        g_paint.grow = PAINT_GROW;
        g_paint.cx = wvp._41 / w;
        g_paint.cy = wvp._42 / w;
    }
    m.Emissive.r = (float)((c >> 16) & 255) / 255 * flat;
    m.Emissive.g = (float)((c >> 8) & 255) / 255 * flat;
    m.Emissive.b = (float)(c & 255) / 255 * flat;
    m.Diffuse.r = (float)((c >> 16) & 255) / 255 * (1 - flat);
    m.Diffuse.g = (float)((c >> 8) & 255) / 255 * (1 - flat);
    m.Diffuse.b = (float)(c & 255) / 255 * (1 - flat);
    m.Diffuse.a = (float)(c >> 24) / 255;
    IDirect3DDevice9Ex_SetMaterial(g_dev, &m);
    st_render(g_dev, D3DRS_ZENABLE, g_paint.depth ? g_rs[D3DRS_ZENABLE] : FALSE);
    st_render(g_dev, D3DRS_ZWRITEENABLE, g_paint.depth ? g_rs[D3DRS_ZWRITEENABLE] : FALSE);
    return 1;
}

/* Bind the current vertex program (or FVF), constants, textures and pixel shader (ReWhacked).
 * Returns 0 to skip the draw. */
static int after_call(DWORD a);

volatile int g_drop_draws; /* the game's item slot is drawing, and ReJet draws its own (hud.c, item_slot_draw) */

IDirect3DBaseTexture9 *g_dropped_tex;
static const XD3DPixelContainer *g_dropped_sheet;
static float g_dropped_place[9];
static int g_dropped_placed, g_dropped_first;

int d3d_dropped_place(float place[9])
{
    const int is = g_dropped_placed;
    memcpy(place, g_dropped_place, sizeof g_dropped_place);
    g_dropped_placed = g_dropped_first = 0;
    return is;
}

/* Where the game's transforms put a point of a flat model (its z 0) in its viewport. */
static void dropped_place(void)
{
    const D3DMATRIX wv = mat_mul(&g_xform[6], &g_xform[0]), m = mat_mul(&wv, &g_xform[1]);
    const int row[3] = {0, 1, 3};
    for (int i = 0; i < 3; i++) {
        const float *r = m.m[row[i]];
        g_dropped_place[3 * i] = (r[0] + r[3]) / 2;
        g_dropped_place[3 * i + 1] = (r[3] - r[1]) / 2;
        g_dropped_place[3 * i + 2] = r[3];
    }
    g_dropped_placed = 1;
}

static int prepare_draw(void)
{
    if (!g_dev)
        return 0;
    if (g_drop_draws) {
        float scale[2];
        if ((g_drop_draws == 3 || (g_drop_draws == 5 && g_dropped_first)) && !g_dropped_placed && !(g_cur_vs & 1))
            dropped_place();
        g_dropped_first = 1;
        if (g_drop_draws != 4)
            g_dropped_sheet = NULL;
        else if (!g_dropped_sheet)
            g_dropped_sheet = g_textures[0]; /* a match call's box: its first picture is the box's own, the next the face */
        if (!g_dropped_tex && (g_drop_draws == 2 || (g_drop_draws == 4 && g_textures[0] != g_dropped_sheet)) && g_textures[0])
            g_dropped_tex = tex_get((IDirect3DDevice9 *)g_dev, g_textures[0], scale);
        return 0;
    }
    g_paint.grow = 1; /* only what paint_draw enlarges */
    if (g_paint.f && !(g_cur_vs & 1) && (g_cur_vs & D3DFVF_NORMAL) && !paint_draw())
        return 0;
    { /* REJET_HIDEPATH=vs or ff: hide every draw by vertex programs, or every fixed-function draw (debugging which
       * path a layer is drawn by, 2026-12-16: the shimmering shop front in Chuo Street) */
        static char hide = -1;
        if (hide == -1)
            hide = (char)env_char("REJET_HIDEPATH");
        if ((hide == 'v' && (g_cur_vs & 1)) || (hide == 'f' && !(g_cur_vs & 1)))
            return 0;
    }
    if (!g_in_scene) {
        IDirect3DDevice9Ex_BeginScene(g_dev);
        g_in_scene = 1;
    }
    if (g_cur_vs & 1) {
        unsigned i = g_cur_vs >> 1;
        if (i >= g_vs_count || !g_vs_func[i])
            return 0;
        ensure_vs(i);
        if (g_vs_state[i] != 1) {
            g_skipped++;
            return 0;
        }
        st_vertex_shader(g_dev, g_vs_host[i]);
        st_declaration(g_dev, g_vs_vdecl[i]);
    }
    else {
        st_vertex_shader(g_dev, NULL);
        st_fvf(g_dev, g_cur_vs);
    }
    for (DWORD s = 0; s < 4; s++) {
        float scale[2] = {1.0f, 1.0f};
        LONGLONG t0 = perf_now();
        const RenderTarget *rt = g_textures[s] ? rt_find(g_textures[s]->Resource.Data) : NULL;
        IDirect3DBaseTexture9 *t;
        if (rt) { /* drawn by the game into a render target: sample the host copy */
            t = (IDirect3DBaseTexture9 *)rt->tex;
            if (rt->linear) {
                scale[0] = 1.0f / (float)rt->w;
                scale[1] = 1.0f / (float)rt->h;
            }
        }
        else {
            t = g_textures[s] ? tex_get((IDirect3DDevice9 *)g_dev, g_textures[s], scale) : NULL;
            if (g_hud_in_draw && g_textures[s]) { /* REJET_HUDTEX=1: the HUD's textures as PNGs, once each */
                static int on = -1;
                static unsigned long long done[64];
                static unsigned ndone;
                unsigned long long name = tex_name(g_textures[s]);
                unsigned k = 0;
                if (on < 0)
                    on = env_present("REJET_HUDTEX");
                while (on && k < ndone && done[k] != name)
                    k++;
                if (on && k == ndone && ndone < 64) {
                    char path[MAX_PATH];
                    done[ndone++] = name;
                    CreateDirectoryA("hud_textures", NULL);
                    snprintf(path, sizeof path, "hud_textures\\%016llX.png", name);
                    log_printf("hud: texture %s %s\n", path, tex_dump_png(g_textures[s], path) ? "saved" : "not saved");
                }
            }
        }
        perf_end(PERF_TEX, t0);
        st_texture(g_dev, s, t);
        g_vconst[VSH_C_TEXSCALE + s][0] = scale[0];
        g_vconst[VSH_C_TEXSCALE + s][1] = scale[1];
        g_vconst[VSH_C_TEXSCALE + s][2] = g_vconst[VSH_C_TEXSCALE + s][3] = 1.0f;
        if (s == 0 && !t)
            g_untextured++;
    }
    apply_texture_stages();
    /* Pixel shader: register combiners when the game set one, else fixed-function stages. */
    {
        IDirect3DPixelShader9 *ps = NULL;
        if (g_cur_ps & 1) {
            unsigned i = g_cur_ps >> 1;
            if (i < g_ps_count) {
                unsigned bound = 0, v;
                PsVariant *pv;
                for (unsigned k = 0; k < 4; k++) {
                    const XD3DPixelContainer *t = g_textures[k];
                    if (t)
                        bound |= (tex_is_depth(t) ? PSH_BOUND_DEPTH
                                  : (t->Format & XFMT_CUBEMAP) ? PSH_BOUND_CUBE
                                  : XFMT_DIMENSION(t->Format) == 3 ? PSH_BOUND_VOLUME : PSH_BOUND_2D) << (2 * k);
                    if (!(g_cur_vs & 1) && !(XTEXTURE_STATE[k][21] & D3DTTFF_PROJECTED))
                        bound |= PSH_NO_Q(k);
                }
                for (v = 0; v < PS_VARIANTS && g_ps_var[i][v].state && g_ps_var[i][v].key != bound; v++)
                    ;
                if (v == PS_VARIANTS)
                    v = PS_VARIANTS - 1; /* full: recompile into the last slot */
                pv = &g_ps_var[i][v];
                if (!pv->state || pv->key != bound) {
                    static char hlsl[32 * 1024];
                    LONGLONG t0;
                    if (pv->host)
                        IDirect3DPixelShader9_Release(pv->host);
                    pv->key = bound;
                    t0 = perf_now();
                    pv->host = psh_compile((IDirect3DDevice9 *)g_dev, g_ps_def[i], bound, i);
                    perf_end(PERF_PSC, t0);
                    pv->state = pv->host ? 1 : 2;
                    if (psh_to_hlsl(g_ps_def[i], bound, hlsl, sizeof hlsl))
                        log_printf("psh: shader %u (bound %02X) first used at frame %lu (%s):\n%s\n", i, bound,
                                   g_frame, pv->host ? "ok" : "FAILED", hlsl);
                }
                ps = pv->state == 1 ? pv->host : NULL;
                if (ps) {
                    float (*pc)[4] = g_ps_live;
                    float bump[4];
                    psh_bump_matrix(XTEXTURE_STATE[1], bump);
                    st_pixel_constants(g_dev, 0, pc[0], 18);
                    st_pixel_constants(g_dev, PSH_C_BUMP, bump, 1);
                    if (capture_active()) { /* captures: what each draw gets */
                        const DWORD *def = g_ps_def[i];
                        capture_printf("      ps %u: count %08lX c0map %08lX c1map %08lX fcmap %08lX, constants:",
                                i, def[53], def[57], def[58], def[59]);
                        for (unsigned k = 0; k < 18; k++)
                            capture_printf(" c%u(%.2f %.2f %.2f %.2f)", k, pc[k][0], pc[k][1], pc[k][2],
                                    pc[k][3]);
                        capture_printf("\n");
                    }
                }
            }
        }
        st_pixel_shader(g_dev, ps);
        /* A fixed-function stage with no Xbox texture whose operation reads the texture is switched
         * off, so the colour passes through (the vertex colour at stage 0) and later stages are off
         * too. That is the one rule that fits every JSRF case: the shadow quad (MODULATE texture x
         * diffuse, black at alpha 0.5) darkens, the cutscene sky strip keeps its vertex colours,
         * and untextured cel-outline hulls stay their own colour. Reading the empty stage as
         * D3D9's default made the quad and sky vanish, as white made outlines white and covered
         * the speech bubbles, and as opaque black blacked out the cutscene backgrounds. */
        if (!ps) {
            for (DWORD s2 = 0; s2 < 4; s2++) {
                const DWORD *t = XTEXTURE_STATE[s2];
                int reads_texture = (t[13] & 0xF) == D3DTA_TEXTURE || (t[14] & 0xF) == D3DTA_TEXTURE ||
                                    (t[15] & 0xF) == D3DTA_TEXTURE || (t[17] & 0xF) == D3DTA_TEXTURE ||
                                    (t[18] & 0xF) == D3DTA_TEXTURE || (t[19] & 0xF) == D3DTA_TEXTURE;
                if (!g_textures[s2] && reads_texture) {
                    st_stage(g_dev, s2, D3DTSS_COLOROP, D3DTOP_DISABLE);
                    st_stage(g_dev, s2, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
                    break; /* D3D9 ignores every stage after a disabled one */
                }
            }
        }
    }
    if (g_cur_vs & 1)
        st_vertex_constants(g_dev, 0, g_vconst[0], VSH_CONSTANTS);
    else
        apply_lazy_states();
    if ((g_cur_vs & 1) && g_rs[D3DRS_STENCILENABLE] && g_rs[D3DRS_STENCILPASS] >= D3DSTENCILOP_INCRSAT) {
        static BYTE seen[MAX_SHADERS];
        unsigned i = g_cur_vs >> 1;
        if (i < MAX_SHADERS && !seen[i]) { /* stencil-counting programs (shadow volumes) */
            seen[i] = 1;
            log_printf("d3d: vertex program %u first counts stencil at frame %lu\n", i, g_frame);
        }
    }
    draw_log();
    g_dl_verts = NULL;
    g_draws++;
    g_frame_draws++;
    return 1;
}

/* Xbox primitive type -> D3D9. Quad lists become indexed triangle lists (*quads = 1). */
static int convert_prim(DWORD xprim, UINT count, D3DPRIMITIVETYPE *pt, UINT *prims, int *quads)
{
    *quads = 0;
    switch (xprim) {
    case 1: *pt = D3DPT_POINTLIST; *prims = count; break;
    case 2: *pt = D3DPT_LINELIST; *prims = count / 2; break;
    case 3: /* line loop: closing segment missing for now */
    case 4: *pt = D3DPT_LINESTRIP; *prims = count > 1 ? count - 1 : 0; break;
    case 5: *pt = D3DPT_TRIANGLELIST; *prims = count / 3; break;
    case 6: case 9: *pt = D3DPT_TRIANGLESTRIP; *prims = count > 2 ? count - 2 : 0; break;
    case 7: case 10: *pt = D3DPT_TRIANGLEFAN; *prims = count > 2 ? count - 2 : 0; break;
    case 8: *pt = D3DPT_TRIANGLELIST; *prims = count / 4 * 2; *quads = 1; break;
    default: return 0;
    }
    return *prims > 0;
}

static WORD g_quad_idx[65536 / 4 * 6];

/* Byte offset of texture coordinate set `set` in an FVF vertex, or -1. */
static int fvf_texcoord_offset(DWORD fvf, unsigned set)
{
    int off;
    unsigned n = (fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
    static const int size[4] = {8, 12, 16, 4}; /* D3DFVF_TEXCOORDSIZE2, 3, 4, 1 */
    switch (fvf & D3DFVF_POSITION_MASK) {
    case D3DFVF_XYZ: off = 12; break;
    case D3DFVF_XYZRHW: off = 16; break;
    case D3DFVF_XYZB1: off = 16; break;
    case D3DFVF_XYZB2: off = 20; break;
    case D3DFVF_XYZB3: off = 24; break;
    case D3DFVF_XYZB4: off = 28; break;
    case D3DFVF_XYZB5: off = 32; break;
    default: return -1;
    }
    if (fvf & D3DFVF_NORMAL)
        off += 12;
    if (fvf & D3DFVF_PSIZE)
        off += 4;
    if (fvf & D3DFVF_DIFFUSE)
        off += 4;
    if (fvf & D3DFVF_SPECULAR)
        off += 4;
    if (set >= n)
        return -1;
    for (unsigned i = 0; i < set; i++)
        off += size[(fvf >> (16 + 2 * i)) & 3];
    return off;
}

/* Fixed-function vertices that need converting for the host, copied first..last (the returned
 * pointer is used with the same indices):
 * - pre-transformed (XYZRHW) positions are in Xbox screen pixels: x and y scaled to the render
 *   resolution. Their z is already 0..1, as on the PC (scaling it as depth-buffer units hid the
 *   speech bubbles behind the letterbox bars);
 * - stages sampling a linear (texel-addressed) texture, render targets included, have their
 *   texture coordinates scaled to 0..1. Vertex programs get this through VSH_C_TEXSCALE; JSRF's
 *   boost draws its render target onto the screen with a fixed-function quad in texels, which
 *   read a single edge texel (a flat grey screen) until this. */
/* Widescreen, 2D. The game's 640x480 screen space is stretched over a wide screen, while its
 * perspective 3D is widened instead (widescreen_projection). UI drawn both ways (a dialogue box
 * in 3D-projected pieces, its text in screen pixels; the game's menus) then disagreed, the text
 * running out of its box. So 2D keeps 4:3 proportions in the middle of the screen, where
 * projected UI lands too: each 2D draw's x is squeezed by 1/k around the centre, unless it
 * spans the whole width (fades, cutscene bars, the boost and shadow overlays), which stays
 * stretched. 2D here: pre-transformed vertices (screen pixels, squeezed on the CPU), 2D vertex
 * programs (screen pixels in, the c[197] epilogue constant) and fixed-function geometry under
 * an orthographic projection (a narrowed host projection). Render targets aren't touched. */
static float g_squeeze = 1.0f; /* this draw's squeeze for pre-transformed vertices (1 = none) */

/* A 2D draw from a menu screen that sets no camera of its own (ws_is_flat_menu_code): stretched
 * like its frame. Only the nearest few game-code callers count (a shared text or sprite routine
 * first, then the screen), and only for draws that would otherwise be squeezed. */
volatile int g_flat_page; /* such a screen is drawing: said by what wraps it (ui/versusmenus.c) */
static int drawn_by_flat_menu(void)
{
    const DWORD *sp = (const DWORD *)_AddressOfReturnAddress(), *end = stack_walk_end(sp, 1024);
    int n = 0;
    if (g_flat_page)
        return 1;
    for (int i = 0; sp + i < end && n < 3; i++) /* real return addresses only: a stale value isn't a caller */
        if (sp[i] >= GAME_CODE_START && sp[i] < GAME_CODE_END && after_call(sp[i])) {
            if (ws_is_flat_menu_code(sp[i]))
                return 1;
            n++;
        }
    return 0;
}

/* The viewport's left and right edges in host pixels (0, 0: the whole screen), for ws_2d_pivot / ws_2d_band. */
static void vp_span(long *l, long *r)
{
    *l = g_vp_partial ? g_vp_rect.left : 0;
    *r = g_vp_partial ? g_vp_rect.right : 0;
}

static int squeeze_2d_draw(const BYTE *verts, UINT first, UINT last, UINT stride)
{
    float k = widescreen_k(), mn = 1e30f, mx = -1e30f, sq, c[4] = {1.0f, 0.0f, 0.0f, 1.0f}; /* 2D scale, pivot (ndc) */
    int fvf = !(g_cur_vs & 1), rhw = fvf && (g_cur_vs & D3DFVF_POSITION_MASK) == D3DFVF_XYZRHW;
    /* full width: the whole screen, or in split screen the whole of this player's viewport */
    float lo = g_vp_partial ? (float)g_xvp.X : 0.0f, hi = g_vp_partial ? (float)(g_xvp.X + g_xvp.Width) : (float)g_xw;
    g_squeeze = 1.0f;
    if (!fvf) { /* 2D programs get the constant (reset for everything else) */
        unsigned i = g_cur_vs >> 1;
        if (k > 1.01f && !g_cur_rt && verts && i < MAX_SHADERS && g_vs_2d[i]) {
            for (UINT v = first; v <= last; v++) {
                float x = *(const float *)(verts + (SIZE_T)v * stride);
                mn = x < mn ? x : mn;
                mx = x > mx ? x : mx;
            }
            if (!(mn <= lo + 2.0f && mx >= hi - 2.0f) && !drawn_by_flat_menu()) {
                long vl, vr;
                vp_span(&vl, &vr);
                c[0] = 1.0f / k;
                c[1] = ws_2d_pivot(vl, vr, (long)g_hw) / (float)g_hw * 2.0f - 1.0f;
            }
        }
        st_vertex_constants(g_dev, VSH_C_2D, c, 1);
        return c[0] != 1.0f;
    }
    if (rhw) {
        if (g_own_flat > 0 && !g_cur_rt) {
            g_squeeze = 1.0f / g_own_flat;
            return g_squeeze != 1.0f;
        }
        if (k <= 1.01f || g_cur_rt || !verts)
            return 0;
        for (UINT v = first; v <= last; v++) {
            float x = *(const float *)(verts + (SIZE_T)v * stride);
            mn = x < mn ? x : mn;
            mx = x > mx ? x : mx;
        }
        if (!(mn <= lo + 2.0f && mx >= hi - 2.0f) && !drawn_by_flat_menu())
            g_squeeze = 1.0f / k;
        return g_squeeze != 1.0f;
    }
    { /* fixed-function geometry: only orthographic projections are 2D */
        D3DMATRIX p = g_xform[1], wvp;
        const D3DMATRIX *w = &g_xform[6], *vw = &g_xform[0];
        const float pivot = 0.0f; /* clip-space x: the centre */
        if (!(g_xform_set & 2))
            return 0;
        sq = 1.0f;
        if (k > 1.01f && !g_cur_rt && verts && p._34 == 0.0f && p._44 != 0.0f) {
            /* clip-space x extent through world, view and projection */
            D3DMATRIX wv = mat_mul(w, vw);
            wvp = mat_mul(&wv, &p);
            for (UINT v = first; v <= last; v++) {
                const float *q = (const float *)(verts + (SIZE_T)v * stride);
                float cx = q[0] * wvp._11 + q[1] * wvp._21 + q[2] * wvp._31 + wvp._41;
                float cw = q[0] * wvp._14 + q[1] * wvp._24 + q[2] * wvp._34 + wvp._44;
                float x = cw != 0.0f ? cx / cw : cx;
                mn = x < mn ? x : mn;
                mx = x > mx ? x : mx;
            }
            if (!(mn <= -0.98f && mx >= 0.98f) && !drawn_by_flat_menu())
                sq = 1.0f / k;
        }
        if (sq != 1.0f) { /* x' = (x - pivot) * sq + pivot, in clip space */
            p._11 = p._11 * sq + pivot * (1.0f - sq) * p._14;
            p._21 = p._21 * sq + pivot * (1.0f - sq) * p._24;
            p._31 = p._31 * sq + pivot * (1.0f - sq) * p._34;
            p._41 = p._41 * sq + pivot * (1.0f - sq) * p._44;
        }
        if (g_vp_partial) { /* the Xbox viewport, which programs get from c-38/c-37 */
            float vsx = g_xvp.Width / (float)g_tw, vox = (2.0f * g_xvp.X + g_xvp.Width) / g_tw - 1.0f;
            float vsy = g_xvp.Height / (float)g_th, voy = 1.0f - (2.0f * g_xvp.Y + g_xvp.Height) / g_th;
            static DWORD logged_w, logged_h;
            for (int r = 0; r < 4; r++) {
                p.m[r][0] = p.m[r][0] * vsx + p.m[r][3] * vox;
                p.m[r][1] = p.m[r][1] * vsy + p.m[r][3] * voy;
            }
            if (g_xvp.Width != logged_w || g_xvp.Height != logged_h) {
                logged_w = g_xvp.Width;
                logged_h = g_xvp.Height;
                log_printf("d3d: viewport %lu,%lu %lux%lu applied to fixed-function draws at frame %lu\n", g_xvp.X, g_xvp.Y,
                           g_xvp.Width, g_xvp.Height, g_frame);
            }
        }
        if (capture_active() && p._34 == 0.0f) /* where 2D lands */
            capture_printf("      squeeze: x %.3f..%.3f, scale %.3f, projection _31 %.3f\n", mn, mx, sq, p._31);
        if (g_paint.f)
            paint_place(&p);
        depth_projection(&p.m[0][0]);
        IDirect3DDevice9Ex_SetTransform(g_dev, D3DTS_PROJECTION, &p);
        return sq != 1.0f;
    }
}

/* Squeezed 2D is also clipped to the middle 4:3, the original screen's edges: the game's 2D
 * screens assume anything past them is hidden (the load screen's sliding stripes, character
 * select's neighbouring preview, the map's scrolling mission text). Full-width 2D and 3D aren't
 * clipped. The scissor is combined with the viewport's (split screen). */
static void squeeze_2d(const BYTE *verts, UINT first, UINT last, UINT stride)
{
    static int clipped;
    int squeezed = squeeze_2d_draw(verts, first, last, stride);
    if (squeezed) {
        float k = widescreen_k();
        RECT r = g_vp_partial ? g_vp_rect : (RECT){0, 0, (LONG)g_hw, (LONG)g_hh};
        long vl, vr, bl, br;
        vp_span(&vl, &vr);
        ws_2d_band(vl, vr, (long)g_hw, k, &bl, &br); /* this viewport's own middle 4:3 */
        r.left = r.left > bl ? r.left : bl;
        r.right = r.right < br ? r.right : br;
        IDirect3DDevice9Ex_SetScissorRect(g_dev, &r);
        st_render(g_dev, D3DRS_SCISSORTESTENABLE, TRUE);
        clipped = 1;
    }
    else if (clipped) { /* back to the viewport's own clipping */
        if (g_vp_partial)
            IDirect3DDevice9Ex_SetScissorRect(g_dev, &g_vp_rect);
        st_render(g_dev, D3DRS_SCISSORTESTENABLE, g_vp_partial ? TRUE : FALSE);
        clipped = 0;
    }
}

static const BYTE *fix_ff_vertices(const BYTE *verts, UINT first, UINT last, UINT stride)
{
    static BYTE *buf;
    static size_t cap;
    size_t need = (size_t)(last + 1) * stride;
    int rhw, nscale = 0, off[4];
    float su[4], sv[4];
    if (g_cur_vs & 1)
        return verts;
    rhw = (g_cur_vs & D3DFVF_POSITION_MASK) == D3DFVF_XYZRHW &&
          (g_tsx != 1.0f || g_tsy != 1.0f || g_squeeze != 1.0f || (g_ms_type && !g_cur_rt) || depth_reversed());
    for (unsigned s = 0; s < 4; s++) {
        const XD3DPixelContainer *t = g_textures[s];
        const RenderTarget *r = t ? rt_find(t->Resource.Data) : NULL;
        UINT w = 0, h = 0;
        if (r && r->linear) {
            w = r->w;
            h = r->h;
        }
        else if (t && !r && t->Size) {
            w = XSIZE_WIDTH(t->Size);
            h = XSIZE_HEIGHT(t->Size);
        }
        if (!w || !h)
            continue;
        off[nscale] = fvf_texcoord_offset(g_cur_vs, XTEXTURE_STATE[s][28] & 0xFFFF);
        if (off[nscale] < 0 || off[nscale] + 8 > (int)stride)
            continue;
        su[nscale] = 1.0f / (float)w;
        sv[nscale] = 1.0f / (float)h;
        nscale++;
    }
    if (!rhw && !nscale)
        return verts;
    if (need > cap) {
        BYTE *n = (BYTE *)realloc(buf, need);
        if (!n)
            return verts;
        buf = n;
        cap = need;
    }
    for (UINT i = first; i <= last; i++) {
        BYTE *v = buf + (size_t)i * stride;
        memcpy(v, verts + (size_t)i * stride, stride);
        if (rhw) {
            long vl, vr;
            float at;
            vp_span(&vl, &vr);
            at = ws_2d_pivot(vl, vr, (long)g_hw); /* around the viewport's centre; only on the back buffer */
            /* With anti-aliasing, edges on pixel boundaries (D3D9 puts pixel centres there) left the
             * top and left edge pixels half covered: a seam along the cutscene bars at the screen's
             * top and left. Half a pixel up and left covers them, as Direct3D 9 expects. */
            float half_px = g_ms_type && !g_cur_rt ? 0.5f : 0.0f;
            ((float *)v)[0] = (g_squeeze != 1.0f ? (((float *)v)[0] * g_tsx - at) * g_squeeze + at
                                                 : ((float *)v)[0] * g_tsx) - half_px;
            ((float *)v)[1] = ((float *)v)[1] * g_tsy - half_px;
            ((float *)v)[2] = depth_value(((float *)v)[2]);
        }
        for (int k = 0; k < nscale; k++) {
            float *uv = (float *)(v + off[k]);
            uv[0] *= su[k];
            uv[1] *= sv[k];
        }
    }
    return buf;
}

/* Textured quads (2D art: text boxes, "Press Start", icons) drawn above 640x480: their
 * outermost pixels sample up to half a texel past the quad's edge, into the next image of the
 * game's texture atlases (a thin coloured line along the edge; at 640x480 the Xbox samples
 * texel centres there). Pull each quad's texture coordinates in by half a texel. Vertex
 * programs whose texcoord 0 is a copy of an input register only, a single quad or a batch of
 * them (`group` vertices each: 6 for triangle-list pairs, 4 for quad lists); a copy is drawn,
 * the game's vertices are untouched. */
static const BYTE *inset_quad_texcoords(const BYTE *verts, UINT first, UINT last, UINT stride, UINT group)
{
    static BYTE copy[96 * 128];
    const XD3DPixelContainer *t = g_textures[0];
    unsigned i = g_cur_vs >> 1, n = last - first + 1, changed = 0;
    int off;
    float du, dv;
    if (!group && n >= 3 && n <= 6)
        group = n; /* one quad (fan, strip, or indexed) */
    if (!(g_cur_vs & 1) || !t || !group || n % group || n > 96 || stride > 128 || g_tsx <= 1.01f ||
        i >= MAX_SHADERS || (off = g_vs_t0_off[i]) < 0 || (UINT)off + 8 > stride)
        return verts;
    if (t->Size) /* linear: texel coordinates */
        du = dv = 0.5f;
    else {
        du = 0.5f / (float)(1u << XFMT_USIZE(t->Format));
        dv = 0.5f / (float)(1u << XFMT_VSIZE(t->Format));
    }
    memcpy(copy, verts + (SIZE_T)first * stride, (SIZE_T)n * stride);
    for (unsigned q = 0; q < n; q += group) {
        float u0 = 1e30f, u1 = -1e30f, v0 = 1e30f, v1 = -1e30f;
        for (unsigned k = q; k < q + group; k++) {
            const float *uv = (const float *)(copy + k * stride + off);
            u0 = uv[0] < u0 ? uv[0] : u0;
            u1 = uv[0] > u1 ? uv[0] : u1;
            v0 = uv[1] < v0 ? uv[1] : v0;
            v1 = uv[1] > v1 ? uv[1] : v1;
        }
        if (u1 - u0 < 4 * du || v1 - v0 < 4 * dv) /* not a whole image (or degenerate) */
            continue;
        for (unsigned k = q; k < q + group; k++) {
            float *uv = (float *)(copy + k * stride + off);
            uv[0] += uv[0] == u0 ? du : uv[0] == u1 ? -du : 0;
            uv[1] += uv[1] == v0 ? dv : uv[1] == v1 ? -dv : 0;
        }
        changed++;
    }
    if (capture_active())
        capture_printf("      inset: %u of %u quads, half texel %.4f,%.4f, texcoord offset %d\n", changed,
                n / group, (double)du, (double)dv, off);
    return changed ? copy - (SIZE_T)first * stride : verts;
}

/* Draw `count` vertices from `verts` (optionally indexed by 16-bit `idx`). */
/* The game functions behind a draw: return addresses into game code (0x11000-0x13B010) found on
 * the stack, each just after a CALL (the game has no frame pointers to walk). For captures. */

static int after_call(DWORD a)
{
    return ws_after_call((const unsigned char *)(UINT_PTR)a);
}

static void find_game_callers(const void *frame)
{
    const DWORD *sp = (const DWORD *)frame, *end = stack_walk_end(sp, 2048);
    unsigned n = 0;
    memset(g_dl_callers, 0, sizeof g_dl_callers);
    for (unsigned i = 0; sp + i < end && n < 8; i++) {
        DWORD v = sp[i];
        if (v >= GAME_CODE_START + 5 && v < GAME_CODE_END && after_call(v) && (n == 0 || g_dl_callers[n - 1] != v))
            g_dl_callers[n++] = v;
    }
}

/* The boost's speed trails: while boosting the game draws the scene into a render target, then
 * lays it over the previous frame at half opacity as one full-screen pre-transformed quad
 * (FVF 0x1C4). Half of each frame is the last one, so motion smears (the user: it makes the
 * boost look slower), and the half that should be the last frame comes out darker here.
 * ReJet draws that quad opaque: the plain scene (the user's choice; no setting brings the trails back). */
static int boost_composite(const BYTE *verts, UINT count, UINT stride, const WORD *idx)
{
    float x0 = 1e30f, x1 = -1e30f, y0 = 1e30f, y1 = -1e30f;
    if (g_cur_rt || g_cur_vs != 0x1C4 || count != 4 || idx || !g_rs[D3DRS_ALPHABLENDENABLE] || !g_textures[0] ||
        !rt_find(g_textures[0]->Resource.Data))
        return 0;
    for (UINT v = 0; v < 4; v++) {
        const float *q = (const float *)(verts + (SIZE_T)v * stride);
        x0 = q[0] < x0 ? q[0] : x0;
        x1 = q[0] > x1 ? q[0] : x1;
        y0 = q[1] < y0 ? q[1] : y0;
        y1 = q[1] > y1 ? q[1] : y1;
    }
    return x0 <= 0.5f && y0 <= 0.5f && x1 >= (float)g_xw - 0.5f && y1 >= (float)g_xh - 0.5f;
}

static float *g_measure; /* d3d_measure */

void d3d_measure(float box[4])
{
    g_measure = box;
    if (box) {
        box[0] = box[1] = 1e30f;
        box[2] = box[3] = -1e30f;
    }
}

static void draw_up(DWORD xprim, UINT count, const BYTE *verts, UINT stride, const WORD *idx)
{
    D3DPRIMITIVETYPE pt;
    UINT prims, lo = 0, hi = 0;
    int boost_clear;
    /* quad batches for inset_quad_texcoords: triangle-list pairs, or quad lists */
    UINT group = idx ? 0 : (xprim == 5 && count % 6 == 0) ? 6 : (xprim == 8 && count % 4 == 0) ? 4 : 0;
    int quads;
    LONGLONG t0 = perf_now();
    g_dl_prim = xprim;
    g_dl_count = count;
    warning_check_draw();
    if (capture_active())
        find_game_callers(_AddressOfReturnAddress());
    if (stride <= 64) { /* captures list the first vertices (in buffer order) */
        g_dl_verts = verts;
        g_dl_stride = stride;
        g_dl_idx = idx;
    }
    else
        g_dl_verts = NULL; /* not the last draw's vertices with this draw's count */
    if (g_measure) {
        for (UINT i = 0; verts && stride >= 12 && i < count; i++) {
            const float *q = (const float *)(verts + (SIZE_T)(idx ? idx[i] : i) * stride);
            for (int k = 0; k < 2; k++) {
                g_measure[k] = q[k] < g_measure[k] ? q[k] : g_measure[k];
                g_measure[2 + k] = q[k] > g_measure[2 + k] ? q[k] : g_measure[2 + k];
            }
        }
        return;
    }
    if (!verts || !stride || !convert_prim(xprim, count, &pt, &prims, &quads) || !prepare_draw())
        return;
    if (!g_cur_rt) /* the boost's blur overlay, drawn from the small target */
        for (int s = 0; s < 4; s++) {
            const RenderTarget *r = g_textures[s] ? rt_find(g_textures[s]->Resource.Data) : NULL;
            if (r && boost_big_target(r))
                return;
        }
    boost_clear = boost_composite(verts, count, stride, idx);
    if (boost_clear)
        g_boost_frame = g_frame;
    if (boost_clear)
        st_render(g_dev, D3DRS_ALPHABLENDENABLE, FALSE);
    if (quads) {
        UINT q = count / 4;
        if (q > 65536 / 4)
            return;
        for (UINT i = 0; i < q; i++) {
            WORD *d = g_quad_idx + i * 6;
            WORD a = idx ? idx[i * 4] : (WORD)(i * 4), b = idx ? idx[i * 4 + 1] : (WORD)(i * 4 + 1);
            WORD c = idx ? idx[i * 4 + 2] : (WORD)(i * 4 + 2), e = idx ? idx[i * 4 + 3] : (WORD)(i * 4 + 3);
            d[0] = a; d[1] = b; d[2] = c;
            d[3] = a; d[4] = c; d[5] = e;
        }
        idx = g_quad_idx;
        count = q * 6;
    }
    if (idx) {
        lo = 0xFFFF;
        for (UINT i = 0; i < count; i++) {
            if (idx[i] < lo)
                lo = idx[i];
            if (idx[i] > hi)
                hi = idx[i];
        }
        squeeze_2d(verts, lo, hi, stride);
        verts = inset_quad_texcoords(verts, lo, hi, stride, group);
        verts = fix_ff_vertices(verts, lo, hi, stride);
        IDirect3DDevice9Ex_DrawIndexedPrimitiveUP(g_dev, pt, lo, hi - lo + 1, prims, idx, D3DFMT_INDEX16, verts, stride);
    }
    else {
        squeeze_2d(verts, 0, count - 1, stride);
        verts = inset_quad_texcoords(verts, 0, count - 1, stride, group);
        verts = fix_ff_vertices(verts, 0, count - 1, stride);
        IDirect3DDevice9Ex_DrawPrimitiveUP(g_dev, pt, prims, verts, stride);
    }
    if (boost_clear)
        st_render(g_dev, D3DRS_ALPHABLENDENABLE, g_rs[D3DRS_ALPHABLENDENABLE]);
    perf_end(PERF_DRAW, t0);
}

static void XBAPI hle_D3DDevice_DrawVerticesUP(DWORD PrimitiveType, UINT VertexCount, const void *pData, UINT Stride)
{
    draw_up(PrimitiveType, VertexCount, (const BYTE *)pData, Stride, NULL);
}

static void XBAPI hle_D3DDevice_DrawIndexedVerticesUP(DWORD PrimitiveType, UINT VertexCount, const WORD *pIndexData,
                                                      const void *pVertexData, UINT Stride)
{
    draw_up(PrimitiveType, VertexCount, (const BYTE *)pVertexData, Stride, pIndexData);
}

static const BYTE *stream_data(void)
{
    if (!g_stream_vb || !g_stream_vb->Data || !g_stream_stride) {
        SURVEY(5)
        log_printf("survey: draw from stream 0 skipped: vb %p stride %u\n", (void *)g_stream_vb, g_stream_stride);
        return NULL;
    }
    return (const BYTE *)(UINT_PTR)g_stream_vb->Data;
}

/* DrawVertices(type, start vertex, count): non-indexed, from stream 0. */
static void XBAPI hle_D3DDevice_DrawVertices(DWORD PrimitiveType, UINT StartVertex, UINT VertexCount)
{
    const BYTE *v = stream_data();
    if (v)
        draw_up(PrimitiveType, VertexCount, v + (SIZE_T)StartVertex * g_stream_stride, g_stream_stride, NULL);
}

/* DrawIndexedVertices(type, count, indices): indices already offset by the engine; vertices
 * from stream 0 with SetIndices' base vertex. */
static void XBAPI hle_D3DDevice_DrawIndexedVertices(DWORD PrimitiveType, UINT VertexCount, const WORD *pIndexData)
{
    const BYTE *v = stream_data();
    if (v && pIndexData)
        draw_up(PrimitiveType, VertexCount, v + (SIZE_T)g_base_vertex * g_stream_stride, g_stream_stride, pIndexData);
}

/* ------------------------------------------------------------------ immediate mode */

/* Begin(type) / SetVertexData*(register, ...) / End(): the engine draws full-screen fades
 * (0x151DA0, a strip with diffuse colour and stencil) and debug text (0x1522B0, textured quads)
 * this way, with FVF 0x1C4 (XYZRHW, diffuse, specular, one texcoord). Registers are the Xbox
 * D3DVSDE_* numbers: 0 position, 2 normal, 3 diffuse, 4 specular, 9..12 texcoords; -1 (VERTEX)
 * sets the position and emits a vertex with the current values of the others. At End the
 * vertices are packed in the current FVF's layout and drawn like DrawVerticesUP. */
#define IMM_MAX 4096
static float g_imm_reg[16][4];
static float g_imm_vtx[IMM_MAX][16][4];
static UINT g_imm_count;
static DWORD g_imm_prim;

static void XBAPI hle_D3DDevice_Begin(DWORD PrimitiveType)
{
    g_imm_prim = PrimitiveType;
    g_imm_count = 0;
}

static void imm_set(INT Register, float a, float b, float c, float d)
{
    int r = Register < 0 ? 0 : Register;
    if (r >= 16)
        return;
    g_imm_reg[r][0] = a;
    g_imm_reg[r][1] = b;
    g_imm_reg[r][2] = c;
    g_imm_reg[r][3] = d;
    if (Register < 0 && g_imm_count < IMM_MAX) /* D3DVSDE_VERTEX: emit */
        memcpy(g_imm_vtx[g_imm_count++], g_imm_reg, sizeof g_imm_reg);
}

static void XBAPI hle_D3DDevice_SetVertexData2f(INT Register, float a, float b)
{
    imm_set(Register, a, b, 0.0f, 1.0f);
}

static void XBAPI hle_D3DDevice_SetVertexData4f(INT Register, float a, float b, float c, float d)
{
    imm_set(Register, a, b, c, d);
}

static DWORD imm_color(const float *v) /* (r, g, b, a) in 0..1 -> D3DCOLOR */
{
    DWORD out = 0;
    static const int shift[4] = {16, 8, 0, 24};
    for (int i = 0; i < 4; i++) {
        float x = v[i] < 0.0f ? 0.0f : v[i] > 1.0f ? 1.0f : v[i];
        out |= (DWORD)(x * 255.0f + 0.5f) << shift[i];
    }
    return out;
}

static void XBAPI hle_D3DDevice_End(void)
{
    static BYTE buf[IMM_MAX * 64];
    DWORD fvf = g_cur_vs;
    UINT stride = 0, ntex;
    BYTE *p = buf;
    if (!g_imm_count)
        return;
    if (fvf & 1) { /* a vertex program: not used this way by JSRF so far */
        TODO_ONCE("immediate mode with a vertex program");
        return;
    }
    ntex = (fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
    for (UINT i = 0; i < g_imm_count; i++) {
        float (*v)[4] = g_imm_vtx[i];
        BYTE *start = p;
        switch (fvf & D3DFVF_POSITION_MASK) {
        case D3DFVF_XYZRHW: memcpy(p, v[0], 16); p += 16; break;
        case D3DFVF_XYZ: memcpy(p, v[0], 12); p += 12; break;
        default: TODO_ONCE("immediate mode with this FVF position type"); return;
        }
        if (fvf & D3DFVF_NORMAL) {
            memcpy(p, v[2], 12);
            p += 12;
        }
        if (fvf & D3DFVF_DIFFUSE) {
            *(DWORD *)p = imm_color(v[3]);
            p += 4;
        }
        if (fvf & D3DFVF_SPECULAR) {
            *(DWORD *)p = imm_color(v[4]);
            p += 4;
        }
        for (UINT t = 0; t < ntex && t < 4; t++) {
            memcpy(p, v[9 + t], 8);
            p += 8;
        }
        stride = (UINT)(p - start);
    }
    draw_up(g_imm_prim, g_imm_count, buf, stride, NULL);
    g_imm_count = 0;
}

/* ------------------------------------------------------------------ not yet implemented */

/* Typed stubs: each pops exactly the argument bytes the original does (config/d3d_abi.csv),
 * logs its first call and returns `ret` (S_OK for HRESULTs). */
#pragma warning(push)
#pragma warning(disable : 4100) /* unreferenced parameters */
#define STUB(name, ret, ...)                                  \
    static DWORD XBAPI stub_##name(__VA_ARGS__)              \
    {                                                         \
        TODO_ONCE(#name);                                     \
        return ret;                                           \
    }
#define D DWORD
STUB(SetGammaRamp, 0, D a, D b)
STUB(GetGammaRamp, 0, D a)
STUB(GetTile, 0, D a, D b)
STUB(SetTile, 0, D a, D b)
STUB(DisplayQuery_18E120, 0, D a)
#undef D
#undef STUB
#pragma warning(pop)

/* Render states ReJet doesn't apply yet, one function each so the log names them: the first
 * calls of each, with the value and caller. */
#define RS_STUB(name)                                                                              \
    static void XBAPI stub_rs_##name(DWORD v)                                                      \
    {                                                                                              \
        static LONG n;                                                                             \
        if (InterlockedIncrement(&n) <= 4)                                                         \
            log_printf("d3d: SetRenderState_" #name "(%lX) not applied (from %08X)\n", v,          \
                       (unsigned)(UINT_PTR)_ReturnAddress());                                       \
    }
RS_STUB(MultiSampleMode)
RS_STUB(MultiSampleRenderTargetMode)
RS_STUB(PSTextureModes)
RS_STUB(EdgeAntiAlias)
RS_STUB(ShadowFunc)
RS_STUB(LineWidth)
RS_STUB(Dxt1NoiseEnable)
RS_STUB(LogicOp)
RS_STUB(BackFillMode)
RS_STUB(TwoSidedLighting)
RS_STUB(VertexBlend)
RS_STUB(YuvEnable)
RS_STUB(OcclusionCullEnable)
RS_STUB(StencilCullEnable)
RS_STUB(RopZCmpAlwaysRead)
RS_STUB(RopZRead)
RS_STUB(DoNotCullUncompressed)
RS_STUB(MultiSampleAntiAlias)
RS_STUB(MultiSampleMask)
#undef RS_STUB

/* ------------------------------------------------------------------ patch table */

#define P(name, impl) {XDK_D3D8_##name, (void *)(impl), #name}
const HlePatch g_d3d_patches[] = {
    /* device, frames */
    P(Direct3D_CreateDevice, hle_Direct3D_CreateDevice),
    P(D3DDevice_Reset, hle_D3DDevice_Reset),
    P(D3DDevice_AddRef, hle_D3DDevice_AddRef),
    P(D3DDevice_Release, hle_D3DDevice_Release),
    P(D3DDevice_Clear, hle_D3DDevice_Clear),
    P(D3DDevice_Swap, hle_D3DDevice_Swap),
    P(D3DDevice_BlockUntilVerticalBlank, hle_D3DDevice_BlockUntilVerticalBlank),
    P(D3DDevice_SetVerticalBlankCallback, hle_D3DDevice_SetVerticalBlankCallback),
    P(D3DDevice_GetBackBuffer, hle_D3DDevice_GetBackBuffer),
    P(D3DDevice_GetDepthStencilSurface, hle_D3DDevice_GetDepthStencilSurface),
    {PA(0x0018E120u), (void *)stub_DisplayQuery_18E120, "D3D 0x18E120 (reads NV2A registers)"},
    /* resources */
    P(D3DDevice_CreateTexture, hle_D3DDevice_CreateTexture),
    P(D3DDevice_CreateVolumeTexture, hle_D3DDevice_CreateVolumeTexture),
    P(D3DDevice_CreateImageSurface, hle_D3DDevice_CreateImageSurface),
    P(D3DDevice_CreateVertexBuffer, hle_D3DDevice_CreateVertexBuffer),
    P(D3DDevice_CreateIndexBuffer, hle_D3DDevice_CreateIndexBuffer),
    P(D3DTexture_GetSurfaceLevel, hle_D3DTexture_GetSurfaceLevel),
    P(D3DTexture_LockRect, hle_D3DTexture_LockRect),
    P(D3DSurface_LockRect, hle_D3DSurface_LockRect),
    P(D3DVolumeTexture_LockBox, hle_D3DVolumeTexture_LockBox),
    P(D3DVertexBuffer_Lock, hle_D3DVertexBuffer_Lock),
    P(D3DSurface_GetDesc, hle_D3DSurface_GetDesc),
    /* two entries named Get2DSurfaceDesc: the engine's jmp stub 0x18F090 and the body, patched here */
    {PA(0x00193A10u), (void *)hle_Get2DSurfaceDesc, "Get2DSurfaceDesc"},
    P(D3DResource_AddRef, hle_D3DResource_AddRef),
    P(D3DResource_Release, hle_D3DResource_Release),
    /* shaders */
    P(D3DDevice_CreateVertexShader, hle_D3DDevice_CreateVertexShader),
    P(D3DDevice_DeleteVertexShader, hle_D3DDevice_DeleteVertexShader),
    P(D3DDevice_SetVertexShader, hle_D3DDevice_SetVertexShader),
    P(D3DDevice_SetVertexShaderConstant, hle_D3DDevice_SetVertexShaderConstant),
    P(D3DDevice_SetShaderConstantMode, hle_D3DDevice_SetShaderConstantMode),
    P(D3DDevice_CreatePixelShader, hle_D3DDevice_CreatePixelShader),
    P(D3DDevice_DeletePixelShader, hle_D3DDevice_DeletePixelShader),
    P(D3DDevice_SetPixelShader, hle_D3DDevice_SetPixelShader),
    P(D3DDevice_SetPixelShaderConstant, hle_D3DDevice_SetPixelShaderConstant),
    /* transforms, lights, viewport, targets */
    P(D3DDevice_SetGammaRamp, stub_SetGammaRamp),
    P(D3DDevice_GetGammaRamp, stub_GetGammaRamp),
    P(D3DDevice_SetTransform, hle_D3DDevice_SetTransform),
    P(D3DDevice_GetTransform, hle_D3DDevice_GetTransform),
    P(D3DDevice_SetMaterial, hle_D3DDevice_SetMaterial),
    P(D3DDevice_SetLight, hle_D3DDevice_SetLight),
    P(D3DDevice_LightEnable, hle_D3DDevice_LightEnable),
    P(D3DDevice_SetViewport, hle_D3DDevice_SetViewport),
    P(D3DDevice_SetRenderTarget, hle_D3DDevice_SetRenderTarget),
    P(D3DDevice_CopyRects, hle_D3DDevice_CopyRects),
    P(D3DDevice_GetTile, stub_GetTile),
    P(D3DDevice_SetTile, stub_SetTile),
    /* textures and streams */
    P(D3DDevice_GetTexture2, hle_D3DDevice_GetTexture2),
    P(D3DDevice_SetTexture, hle_D3DDevice_SetTexture),
    P(D3DDevice_SetIndices, hle_D3DDevice_SetIndices),
    P(D3DDevice_SetStreamSource, hle_D3DDevice_SetStreamSource),
    /* draws */
    P(D3DDevice_DrawVerticesUP, hle_D3DDevice_DrawVerticesUP),
    P(D3DDevice_DrawIndexedVerticesUP, hle_D3DDevice_DrawIndexedVerticesUP),
    P(D3DDevice_DrawVertices, hle_D3DDevice_DrawVertices),
    P(D3DDevice_DrawIndexedVertices, hle_D3DDevice_DrawIndexedVertices),
    P(D3DDevice_SetVertexData2f, hle_D3DDevice_SetVertexData2f),
    P(D3DDevice_SetVertexData4f, hle_D3DDevice_SetVertexData4f),
    P(D3DDevice_Begin, hle_D3DDevice_Begin),
    P(D3DDevice_End, hle_D3DDevice_End),
    /* render and texture state */
    P(D3DDevice_SetRenderState_Simple, hle_D3DDevice_SetRenderState_Simple),
    P(D3DDevice_SetRenderState_CullMode, hle_D3DDevice_SetRenderState_CullMode),
    P(D3DDevice_SetRenderState_FrontFace, hle_D3DDevice_SetRenderState_FrontFace),
    P(D3DDevice_SetRenderState_ZEnable, hle_D3DDevice_SetRenderState_ZEnable),
    P(D3DDevice_SetRenderState_FillMode, hle_D3DDevice_SetRenderState_FillMode),
    P(D3DDevice_SetRenderState_StencilEnable, hle_D3DDevice_SetRenderState_StencilEnable),
    P(D3DDevice_SetRenderState_StencilFail, hle_D3DDevice_SetRenderState_StencilFail),
    P(D3DDevice_SetRenderState_TextureFactor, hle_D3DDevice_SetRenderState_TextureFactor),
    P(D3DDevice_SetRenderState_FogColor, hle_D3DDevice_SetRenderState_FogColor),
    P(D3DDevice_SetRenderState_NormalizeNormals, hle_D3DDevice_SetRenderState_NormalizeNormals),
    P(D3DDevice_SetRenderState_MultiSampleMode, stub_rs_MultiSampleMode),
    P(D3DDevice_SetRenderState_MultiSampleRenderTargetMode, stub_rs_MultiSampleRenderTargetMode),
    P(D3DDevice_SetRenderState_PSTextureModes, stub_rs_PSTextureModes),
    P(D3DDevice_SetRenderState_EdgeAntiAlias, stub_rs_EdgeAntiAlias),
    P(D3DDevice_SetRenderState_ShadowFunc, stub_rs_ShadowFunc),
    P(D3DDevice_SetRenderState_LineWidth, stub_rs_LineWidth),
    P(D3DDevice_SetRenderState_Dxt1NoiseEnable, stub_rs_Dxt1NoiseEnable),
    P(D3DDevice_SetRenderState_ZBias, hle_D3DDevice_SetRenderState_ZBias),
    P(D3DDevice_SetRenderState_LogicOp, stub_rs_LogicOp),
    P(D3DDevice_SetRenderState_BackFillMode, stub_rs_BackFillMode),
    P(D3DDevice_SetRenderState_TwoSidedLighting, stub_rs_TwoSidedLighting),
    P(D3DDevice_SetRenderState_VertexBlend, stub_rs_VertexBlend),
    P(D3DDevice_SetRenderState_YuvEnable, stub_rs_YuvEnable),
    P(D3DDevice_SetRenderState_OcclusionCullEnable, stub_rs_OcclusionCullEnable),
    P(D3DDevice_SetRenderState_StencilCullEnable, stub_rs_StencilCullEnable),
    P(D3DDevice_SetRenderState_RopZCmpAlwaysRead, stub_rs_RopZCmpAlwaysRead),
    P(D3DDevice_SetRenderState_RopZRead, stub_rs_RopZRead),
    P(D3DDevice_SetRenderState_DoNotCullUncompressed, stub_rs_DoNotCullUncompressed),
    P(D3DDevice_SetRenderState_MultiSampleAntiAlias, stub_rs_MultiSampleAntiAlias),
    P(D3DDevice_SetRenderState_MultiSampleMask, stub_rs_MultiSampleMask),
    P(D3DDevice_SetTextureState_TexCoordIndex, hle_D3DDevice_SetTextureState_TexCoordIndex),
    P(D3DDevice_SetTextureState_BorderColor, hle_D3DDevice_SetTextureState_BorderColor),
    P(D3DDevice_SetTextureState_ColorKeyColor, hle_D3DDevice_SetTextureState_ColorKeyColor),
    P(D3DDevice_SetTextureState_BumpEnv, hle_D3DDevice_SetTextureState_BumpEnv),
};
#undef P
const unsigned g_d3d_patch_count = sizeof g_d3d_patches / sizeof g_d3d_patches[0];

void d3d_clip_sides(float how)
{
    RECT r = {0, 0, (LONG)g_hw, (LONG)g_hh};
    LONG side = ((LONG)g_hw - (LONG)g_hh * 4 / 3) / 2;
    if (!g_dev)
        return;
    side = side > 0 && how > 0 ? (LONG)((float)side * how) : 0;
    r.left += side;
    r.right -= side;
    if (side)
        IDirect3DDevice9Ex_SetScissorRect(g_dev, &r);
    st_render(g_dev, D3DRS_SCISSORTESTENABLE, side != 0);
}

int d3d_begin_overlay(void)
{
    if (!g_dev || g_cur_rt)
        return 0;
    if (!g_in_scene) {
        IDirect3DDevice9Ex_BeginScene(g_dev);
        g_in_scene = 1;
    }
    return 1;
}

void d3d_viewport(unsigned long *x, unsigned long *y, unsigned long *w, unsigned long *h, unsigned long *sw,
                  unsigned long *sh)
{
    *x = g_xvp.X, *y = g_xvp.Y, *w = g_xvp.Width, *h = g_xvp.Height;
    *sw = g_tw, *sh = g_th;
}
