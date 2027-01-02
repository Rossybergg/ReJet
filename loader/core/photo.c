/* Photo mode (photo.h). */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <shlobj.h>
#include <knownfolders.h>
#include <wincodec.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <math.h>

#include "photo.h"
#include "photokit.h"
#include "d3d/d3d.h"
#include "d3d/shadercache.h"
#include "d3d/statecache.h"
#include "disc.h"
#include "input/pads.h"
#include "env.h"
#include "kernel.h"
#include "ui/menu.h"

#define FREEZE_CALL GA(0x1248Eu) /* in the frame (0x123B0): call 0x11070, the object tree's update walk */
#define UPDATE_WALK GA(0x11070u)
#define STEP_CALL GA(0x12517u) /* further on: call 0x11CE0, the second pass */
#define STEP_WALK GA(0x11CE0u)
#define MATRIX_RESET GA(0x1BB360u) /* the matrix stack's top to identity, as the second pass does before each step */
#define CAMERA_STEP_SLOT GA(0x1CED10u) /* the camera's vtable (0x1CED08) slot 2 (camera.c wraps it) */
#define OBJ_FLAGS 0x04 /* an object in the tree: negative once it's to be deleted */
#define OBJ_CHILD 0x28
#define OBJ_NEXT 0x30
#define SKATER_STEP_SLOT GA(0x1CE7F0u) /* the player's vtable (0x1CE7E8) slot 2: its second-pass step (0x81470) */
#define SKATER_STEP GA(0x81470u)
#define TRAIL_DRAW_SLOT GA(0x1C4FCCu) /* the skate trails' vtable (0x1C4FC0) slot 3: their draw (0x146F0, ret 4) */
#define TRAIL_DRAW GA(0x146F0u)
#define CAM_EYE 0x20C
#define CAM_TARGET 0x218
#define ENTER_TIMEOUT 10 /* frames to wait for the follow camera before saying photo mode can't start */

static volatile LONG g_want;    /* asked for: 1 in, 0 out */
static volatile LONG g_active;  /* the game is frozen and the camera is ours */
static volatile LONG g_shot;    /* a photo asked for */
static int g_waiting;           /* frames g_want has waited for the follow camera */
static unsigned char g_kept[5]; /* the update call, put back on leaving */
static unsigned char g_kept_step[5]; /* and the second pass's */
static float g_game_eye[3], g_game_target[3];
static PhotoCam g_cam;
static int g_help = 1;          /* the controls line shows */
static WORD g_prev_buttons;
static int g_prev_keys;
static PhotoLook g_look;        /* the panel's settings, kept until ReJet closes */
static int g_row;               /* the panel's selected row */
static int g_repeat;            /* frames a change has been held (left / right repeat) */
static volatile LONG g_game_fov; /* the game's last field of view (binary angle, 0x10000 a turn) */

void photo_toggle(void)
{
    InterlockedExchange(&g_want, !g_want);
    g_waiting = 0;
}

int photo_active(void)
{
    return g_active != 0;
}

int photo_wanted(void)
{
    return g_want || g_active;
}

int photo_fov(int game_fov)
{
    InterlockedExchange(&g_game_fov, game_fov);
    float want = (float)game_fov * photokit_fov_scale(&g_look) + 0.5f;
    return !g_active ? game_fov : want > PHOTO_FOV_LIMIT ? PHOTO_FOV_LIMIT : (int)want;
}

int photo_panel_row(void)
{
    return g_row;
}

void photo_panel_text(int row, const char **name, char *value, unsigned n)
{
    *name = photokit_row_name(row);
    photokit_row_value(&g_look, row, (float)g_game_fov * 360.0f / 65536.0f, value, n);
}

static void __fastcall skater_still(void *self, void *edx)
{
    (void)self, (void)edx;
}

static void __fastcall trails_hidden(void *self, void *edx, void *arg)
{
    (void)self, (void)edx, (void)arg;
}

/* Swaps a vtable slot between the game's method and ReJet's stand-in. */
static int swap_slot(UINT_PTR at, UINT_PTR game, void *ours, int on)
{
    void **slot = (void **)at;
    DWORD old;
    if (*slot != (on ? (void *)game : ours) || !VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &old))
        return 0;
    *slot = on ? ours : (void *)game;
    VirtualProtect(slot, sizeof *slot, old, &old);
    return 1;
}

/* The player's own step (movement, collision) runs in the second pass, not the update walk: while frozen its slot
 * holds a step that does nothing. */
static int hold_skater(int on)
{
    return swap_slot(SKATER_STEP_SLOT, SKATER_STEP, (void *)skater_still, on);
}

/* The second pass while frozen: the camera's step alone (the photo camera is set in it). Other objects' steps read the
 * lists of what touches them that the collision manager (0x236588) fills each frame, for the objects the update walk
 * gave it: with no update walk, an object first seen as photo mode's camera turned to it read a list from long ago,
 * its memory used again since (crashes at 0xB0320, 2026-12-22 and 2027-01-02). The game's own pass also deletes what
 * is marked for it; that waits until photo mode closes. */
static void __fastcall step_camera_only(unsigned char *obj, void *edx)
{
    (void)edx;
    for (; obj; obj = *(unsigned char **)(obj + OBJ_NEXT)) {
        void **vtable = *(void ***)obj;
        if (*(int *)(obj + OBJ_FLAGS) < 0)
            continue;
        if ((UINT_PTR)(vtable + 2) == CAMERA_STEP_SLOT) {
            ((void(__cdecl *)(void))MATRIX_RESET)();
            ((void(__fastcall *)(void *, void *))vtable[2])(obj, NULL);
        }
        step_camera_only(*(unsigned char **)(obj + OBJ_CHILD), NULL);
    }
}

static int is_call(UINT_PTR at, UINT_PTR target)
{
    return *(unsigned char *)at == 0xE8 && at + 5 + *(int *)(at + 1) == target;
}

/* Five bytes of the game's code: `with` in, or what was kept back. */
static int swap_code(UINT_PTR at, const unsigned char with[5], unsigned char kept[5], int on)
{
    DWORD old;
    if (!VirtualProtect((void *)at, 5, PAGE_EXECUTE_READWRITE, &old))
        return 0;
    if (on)
        memcpy(kept, (void *)at, 5);
    memcpy((void *)at, on ? with : kept, 5);
    VirtualProtect((void *)at, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void *)at, 5);
    return 1;
}

/* Leaves out the object tree's update call, has the second pass step the camera alone, and holds the player still
 * (the game has other second passes, for its own pauses, that still run whole). All put back on leaving. */
static int freeze(int on)
{
    static const unsigned char none[5] = {0x90, 0x90, 0x90, 0x90, 0x90};
    unsigned char ours[5] = {0xE8};
    const int to = (int)((UINT_PTR)step_camera_only - (STEP_CALL + 5));
    memcpy(ours + 1, &to, sizeof to);
    if (on && (!is_call(FREEZE_CALL, UPDATE_WALK) || !is_call(STEP_CALL, STEP_WALK))) {
        log_printf("photo: the game's update calls aren't where expected; no photo mode\n");
        return 0;
    }
    if (!hold_skater(on) && on) {
        log_printf("photo: the player's step isn't where expected; no photo mode\n");
        return 0;
    }
    /* no skate trails: once the camera is ours their far end follows its aim point (the user, 2026-12-22) */
    swap_slot(TRAIL_DRAW_SLOT, TRAIL_DRAW, (void *)trails_hidden, on);
    return swap_code(FREEZE_CALL, none, g_kept, on) && swap_code(STEP_CALL, ours, g_kept_step, on);
}

/* Keys count only while ReJet's window is in front. */
static int key(int vk)
{
    HWND w = GetForegroundWindow();
    DWORD pid = 0;
    if (!w || (GetWindowThreadProcessId(w, &pid), pid != GetCurrentProcessId()))
        return 0;
    return (GetAsyncKeyState(vk) & 0x8000) != 0;
}

/* The first connected controller's state (photo mode is single player). */
static int pad(XINPUT_GAMEPAD *g)
{
    for (unsigned p = 0; p < PAD_PORTS; p++)
        if (pads_read(p, g))
            return 1;
    return 0;
}

static float axis(int plus, int minus)
{
    return (float)(key(plus) - key(minus));
}

static void read_input(PhotoInput *in)
{
    XINPUT_GAMEPAD g;
    pad(&g);
    in->move_x = photokit_stick(g.sThumbLX, XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE) + axis('D', 'A');
    in->move_y = photokit_stick(g.sThumbLY, XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE) + axis('W', 'S');
    in->look_x = photokit_stick(g.sThumbRX, XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE) + axis(VK_RIGHT, VK_LEFT);
    in->look_y = photokit_stick(g.sThumbRY, XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE) + axis(VK_UP, VK_DOWN);
    in->rise = (g.bRightTrigger - g.bLeftTrigger) / 255.0f + axis('E', 'Q');
    in->fast = (g.wButtons & XINPUT_GAMEPAD_LEFT_THUMB) || key(VK_SHIFT);
}

int photo_camera(unsigned char *cam, const float centre[3])
{
    float *eye = (float *)(cam + CAM_EYE), *target = (float *)(cam + CAM_TARGET);
    if (g_want && !g_active) {
        if (d3d_split_screen()) {
            InterlockedExchange(&g_want, 0);
            menu_toast("Photo mode is for one player");
            return 0;
        }
        if (!freeze(1)) {
            InterlockedExchange(&g_want, 0);
            menu_toast("Photo mode isn't available on this disc yet");
            return 0;
        }
        memcpy(g_game_eye, eye, sizeof g_game_eye);
        memcpy(g_game_target, target, sizeof g_game_target);
        photokit_begin(&g_cam, eye, target);
        g_help = 1; /* the controls show each time photo mode opens (the user, 2026-12-22) */
        g_prev_buttons = 0xFFFF, g_prev_keys = ~0; /* what's held as it opens isn't a press */
        InterlockedExchange(&g_active, 1);
        log_printf("photo: on, frame %lu\n", d3d_frame());
    }
    else if (!g_want && g_active) {
        freeze(0);
        memcpy(eye, g_game_eye, sizeof g_game_eye); /* the game's camera as it was */
        memcpy(target, g_game_target, sizeof g_game_target);
        InterlockedExchange(&g_active, 0);
        log_printf("photo: off, frame %lu\n", d3d_frame());
        return 0;
    }
    if (!g_active)
        return 0;
    {
        PhotoInput in;
        read_input(&in);
        photokit_step(&g_cam, &in, centre);
        memcpy(eye, g_cam.eye, sizeof g_cam.eye);
        photokit_target(&g_cam, target);
    }
    return 1;
}

/* REJET_PHOTO=<frame>: photo mode at that frame, a photo 60 frames later and one after turning, out 60 after that
 * (scripted checks, docs/TESTING.md). */
static void scripted(void)
{
    static long at = -2;
    long f;
    if (at == -2) {
        char v[16];
        at = env_get("REJET_PHOTO", v, sizeof v) ? atol(v) : -1;
    }
    if (at < 0)
        return;
    f = (long)d3d_frame();
    if (f == at) {
        char v[64];
        if (env_get("REJET_PHOTOLOOK", v, sizeof v)) /* fov,roll,lens,filter,vignette in steps */
            sscanf(v, "%d,%d,%d,%d,%d", &g_look.fov, &g_look.roll, &g_look.lens, &g_look.filter, &g_look.vignette);
        photo_toggle();
    }
    else if (f == at + 60 || f == at + 180)
        InterlockedExchange(&g_shot, 1);
    else if (f > at + 60 && f < at + 180 && g_active) /* turn and climb a little */
        g_cam.heading += 0.01f, g_cam.eye[1] += 0.3f;
    else if (f == at + 240 && g_want)
        photo_toggle();
}

int photo_frame(int back_pressed)
{
    XINPUT_GAMEPAD g;
    WORD b, pressed;
    int keys, kp;
    scripted();
    if (g_want && !g_active && ++g_waiting > ENTER_TIMEOUT) { /* the follow camera never came: not skating */
        InterlockedExchange(&g_want, 0);
        menu_toast("Photo mode works while you're skating");
    }
    if (!g_active)
        return 0;
    pad(&g);
    b = g.wButtons;
    pressed = (WORD)(b & ~g_prev_buttons);
    g_prev_buttons = b;
    keys = key(VK_SPACE) | key(VK_RETURN) << 1 | key('H') << 2 | key(VK_ESCAPE) << 3 | key(VK_F8) << 4 |
           key('I') << 5 | key('K') << 6 | key('J') << 7 | key('L') << 8;
    kp = keys & ~g_prev_keys;
    g_prev_keys = keys;
    /* the panel: up / down picks a row, left / right changes it (held: repeats after a moment) */
    if ((pressed & XINPUT_GAMEPAD_DPAD_UP) || (kp & 0x20))
        g_row = (g_row + PHOTO_ROWS - 1) % PHOTO_ROWS;
    if ((pressed & XINPUT_GAMEPAD_DPAD_DOWN) || (kp & 0x40))
        g_row = (g_row + 1) % PHOTO_ROWS;
    {
        int left = (b & XINPUT_GAMEPAD_DPAD_LEFT) || (keys & 0x80), right = (b & XINPUT_GAMEPAD_DPAD_RIGHT) || (keys & 0x100);
        int dir = right - left;
        if (!dir)
            g_repeat = 0;
        else if (g_repeat++ == 0 || (g_repeat > 24 && g_repeat % 5 == 0))
            photokit_change(&g_look, g_row, dir);
    }
    if ((pressed & XINPUT_GAMEPAD_A) || (kp & 3))
        InterlockedExchange(&g_shot, 1);
    if ((pressed & XINPUT_GAMEPAD_Y) || (kp & 4))
        g_help = !g_help;
    if (back_pressed || (pressed & XINPUT_GAMEPAD_B) || (kp & 8)) /* F8 is handled by the window's keys */
        InterlockedExchange(&g_want, 0);
    return g_help;
}

/* Pictures\ReJet\rejet_<date>_<time>.png */
static int photo_path(WCHAR *out, size_t n)
{
    PWSTR pics = NULL;
    SYSTEMTIME t;
    char dir[MAX_PATH];
    if (env_get("REJET_PHOTODIR", dir, sizeof dir)) /* scripted checks keep their photos apart (docs/TESTING.md) */
        swprintf(out, n, L"%hs", dir);
    else {
        if (FAILED(SHGetKnownFolderPath(&FOLDERID_Pictures, KF_FLAG_CREATE, NULL, &pics)))
            return 0;
        swprintf(out, n, L"%ls\\ReJet", pics);
        CoTaskMemFree(pics);
    }
    CreateDirectoryW(out, NULL);
    GetLocalTime(&t);
    swprintf(out + wcslen(out), n - wcslen(out), L"\\rejet_%04u%02u%02u_%02u%02u%02u_%03u.png", t.wYear, t.wMonth,
             t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    return 1;
}

/* B8G8R8X8 rows as a 24-bit PNG through WIC. */
static int save_png(const WCHAR *path, const BYTE *px, UINT pitch, UINT w, UINT h)
{
    IWICImagingFactory *wic = NULL;
    IWICStream *stream = NULL;
    IWICBitmapEncoder *enc = NULL;
    IWICBitmapFrameEncode *frame = NULL;
    WICPixelFormatGUID fmt = GUID_WICPixelFormat24bppBGR;
    BYTE *row = (BYTE *)malloc((size_t)w * 3);
    int ok = 0;
    CoInitializeEx(NULL, COINIT_MULTITHREADED); /* this thread may not have COM yet */
    if (row && SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory,
                                          (void **)&wic)) &&
        SUCCEEDED(IWICImagingFactory_CreateStream(wic, &stream)) &&
        SUCCEEDED(IWICStream_InitializeFromFilename(stream, path, GENERIC_WRITE)) &&
        SUCCEEDED(IWICImagingFactory_CreateEncoder(wic, &GUID_ContainerFormatPng, NULL, &enc)) &&
        SUCCEEDED(IWICBitmapEncoder_Initialize(enc, (IStream *)stream, WICBitmapEncoderNoCache)) &&
        SUCCEEDED(IWICBitmapEncoder_CreateNewFrame(enc, &frame, NULL)) && SUCCEEDED(IWICBitmapFrameEncode_Initialize(frame, NULL)) &&
        SUCCEEDED(IWICBitmapFrameEncode_SetSize(frame, w, h)) &&
        SUCCEEDED(IWICBitmapFrameEncode_SetPixelFormat(frame, &fmt)) && IsEqualGUID(&fmt, &GUID_WICPixelFormat24bppBGR)) {
        ok = 1;
        for (UINT y = 0; y < h && ok; y++) {
            const BYTE *src = px + (size_t)y * pitch;
            for (UINT x = 0; x < w; x++)
                row[x * 3] = src[x * 4], row[x * 3 + 1] = src[x * 4 + 1], row[x * 3 + 2] = src[x * 4 + 2];
            ok = SUCCEEDED(IWICBitmapFrameEncode_WritePixels(frame, 1, w * 3, w * 3, row));
        }
        ok = ok && SUCCEEDED(IWICBitmapFrameEncode_Commit(frame)) && SUCCEEDED(IWICBitmapEncoder_Commit(enc));
    }
    if (frame)
        IWICBitmapFrameEncode_Release(frame);
    if (enc)
        IWICBitmapEncoder_Release(enc);
    if (stream)
        IWICStream_Release(stream);
    if (wic)
        IWICImagingFactory_Release(wic);
    free(row);
    if (!ok)
        DeleteFileW(path);
    return ok;
}

/* The picture pass: the frame copied to a texture, then drawn back turned (roll), through the lens and the filter. */
static const char PASS_HLSL[] =
    "sampler2D s0 : register(s0);\n"
    "float4 c0 : register(c0); /* cos, sin of the roll, its zoom, the aspect */\n"
    "float4 c1 : register(c1); /* lens strength, filter, vignette, the lens's corner scale */\n"
    "float4 c2 : register(c2); /* one texel, the picture's size */\n"
    "/* Catmull-Rom in 9 bilinear reads: enlarged parts (the fisheye's middle, roll) stay sharp */\n"
    "float3 cubic(float2 uv) {\n"
    "  float2 sp = uv * c2.zw, t1 = floor(sp - 0.5) + 0.5, f = sp - t1;\n"
    "  float2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f)), w1 = 1.0 + f * f * (-2.5 + 1.5 * f);\n"
    "  float2 w2 = f * (0.5 + f * (2.0 - 1.5 * f)), w3 = f * f * (-0.5 + 0.5 * f);\n"
    "  float2 w12 = w1 + w2, a = (t1 - 1.0) * c2.xy, b = (t1 + w2 / w12) * c2.xy, d = (t1 + 2.0) * c2.xy;\n"
    "  float3 r = 0;\n"
    "  r += tex2D(s0, float2(a.x, a.y)).rgb * w0.x * w0.y + tex2D(s0, float2(b.x, a.y)).rgb * w12.x * w0.y + tex2D(s0, float2(d.x, a.y)).rgb * w3.x * w0.y;\n"
    "  r += tex2D(s0, float2(a.x, b.y)).rgb * w0.x * w12.y + tex2D(s0, float2(b.x, b.y)).rgb * w12.x * w12.y + tex2D(s0, float2(d.x, b.y)).rgb * w3.x * w12.y;\n"
    "  r += tex2D(s0, float2(a.x, d.y)).rgb * w0.x * w3.y + tex2D(s0, float2(b.x, d.y)).rgb * w12.x * w3.y + tex2D(s0, float2(d.x, d.y)).rgb * w3.x * w3.y;\n"
    "  return saturate(r);\n"
    "}\n"
    "float4 main(float2 uv : TEXCOORD0) : COLOR {\n"
    "  float2 p = (uv - 0.5) * 2.0; p.x *= c0.w;\n"
    "  float r2 = dot(p, p), rn = r2 / (c0.w * c0.w + 1.0);\n"
    "  p *= (1.0 + c1.x * r2) / c1.w;\n"
    "  p = float2(p.x * c0.x - p.y * c0.y, p.x * c0.y + p.y * c0.x) / c0.z;\n"
    "  p.x /= c0.w;\n"
    "  float3 col = cubic(p * 0.5 + 0.5);\n"
    "  float l = dot(col, float3(0.299, 0.587, 0.114));\n"
    "  float f = c1.y;\n"
    "  if (f > 0.5 && f < 1.5) col = saturate(lerp(l.xxx, col, 1.5) * 1.04);\n"
    "  else if (f > 1.5 && f < 2.5) col = l.xxx;\n"
    "  else if (f > 2.5 && f < 3.5) col = saturate((l.xxx - 0.5) * 1.7 + 0.45);\n"
    "  else if (f > 3.5 && f < 4.5) col = saturate(float3(l * 1.07 + 0.06, l * 0.9 + 0.02, l * 0.68));\n"
    "  else if (f > 4.5 && f < 5.5) col = saturate(float3(l * 0.55, l * 1.0 + 0.06, l * 1.05 + 0.12));\n"
    "  else if (f > 5.5) col = lerp(col, l.xxx, 0.35) * 0.82 + float3(0.12, 0.11, 0.13);\n"
    "  if (c1.z > 0.5) col *= 1.0 - 0.8 * smoothstep(0.1, 1.0, rn);\n"
    "  return float4(col, 1.0);\n"
    "}\n";
static IDirect3DPixelShader9 *g_ps;
static IDirect3DTexture9 *g_copy;
static UINT g_copy_w, g_copy_h;
static int g_pass_failed;
static IDirect3DStateBlock9 *sb;

void photo_device_reset(void)
{
    if (sb)
        IDirect3DStateBlock9_Release(sb);
    sb = NULL;
}

static void look_pass(IDirect3DDevice9Ex *dev, IDirect3DSurface9 *bb, const D3DSURFACE_DESC *d)
{
    IDirect3DSurface9 *copy = NULL, *rt = NULL, *ds = NULL;
    float aspect = (float)d->Width / (float)d->Height, rad = (float)(g_look.roll * PHOTO_ROLL_STEP) * 3.14159265f / 180.0f;
    float k = photokit_lens_strength(g_look.lens);
    float c[12] = {cosf(rad), sinf(rad), photokit_roll_zoom(rad, aspect), aspect,
                   k, (float)g_look.filter, (float)g_look.vignette, 1.0f + k * (aspect * aspect + 1.0f),
                   1.0f / (float)d->Width, 1.0f / (float)d->Height, (float)d->Width, (float)d->Height};
    struct { float x, y, z, w, u, v; } q[4] = {
        {-0.5f, -0.5f, 0, 1, 0, 0}, {(float)d->Width - 0.5f, -0.5f, 0, 1, 1, 0},
        {-0.5f, (float)d->Height - 0.5f, 0, 1, 0, 1}, {(float)d->Width - 0.5f, (float)d->Height - 0.5f, 0, 1, 1, 1}};
    D3DVIEWPORT9 vp = {0, 0, d->Width, d->Height, 0, 1};
    if (g_pass_failed)
        return;
    if (!g_ps) {
        char err[512];
        void *code = shader_compile(PASS_HLSL, "photo_pass", "ps_2_b", err, sizeof err);
        if (!code || FAILED(IDirect3DDevice9Ex_CreatePixelShader(dev, (const DWORD *)code, &g_ps))) {
            log_printf("photo: the picture pass didn't compile: %s\n", code ? "CreatePixelShader failed" : err);
            g_pass_failed = 1;
            free(code);
            return;
        }
        free(code);
    }
    if (g_copy && (g_copy_w != d->Width || g_copy_h != d->Height)) { /* the screen's size changed */
        IDirect3DTexture9_Release(g_copy);
        g_copy = NULL;
    }
    if (!g_copy) {
        if (FAILED(IDirect3DDevice9Ex_CreateTexture(dev, d->Width, d->Height, 1, D3DUSAGE_RENDERTARGET, d->Format,
                                                   D3DPOOL_DEFAULT, &g_copy, NULL)))
            return;
        g_copy_w = d->Width, g_copy_h = d->Height;
    }
    if (FAILED(IDirect3DTexture9_GetSurfaceLevel(g_copy, 0, &copy)))
        return;
    if (SUCCEEDED(IDirect3DDevice9Ex_StretchRect(dev, bb, NULL, copy, NULL, D3DTEXF_NONE)) &&
        (sb || SUCCEEDED(IDirect3DDevice9Ex_CreateStateBlock(dev, D3DSBT_ALL, &sb)))) {
        IDirect3DStateBlock9_Capture(sb);
        IDirect3DDevice9Ex_GetRenderTarget(dev, 0, &rt);
        IDirect3DDevice9Ex_GetDepthStencilSurface(dev, &ds);
        IDirect3DDevice9Ex_SetRenderTarget(dev, 0, bb);
        IDirect3DDevice9Ex_SetDepthStencilSurface(dev, NULL);
        IDirect3DDevice9Ex_SetViewport(dev, &vp);
        IDirect3DDevice9Ex_SetRenderState(dev, D3DRS_ZENABLE, FALSE);
        IDirect3DDevice9Ex_SetRenderState(dev, D3DRS_ALPHABLENDENABLE, FALSE);
        IDirect3DDevice9Ex_SetRenderState(dev, D3DRS_ALPHATESTENABLE, FALSE);
        IDirect3DDevice9Ex_SetRenderState(dev, D3DRS_STENCILENABLE, FALSE);
        IDirect3DDevice9Ex_SetRenderState(dev, D3DRS_SCISSORTESTENABLE, FALSE);
        IDirect3DDevice9Ex_SetRenderState(dev, D3DRS_CULLMODE, D3DCULL_NONE);
        IDirect3DDevice9Ex_SetRenderState(dev, D3DRS_FOGENABLE, FALSE);
        IDirect3DDevice9Ex_SetRenderState(dev, D3DRS_SRGBWRITEENABLE, FALSE);
        IDirect3DDevice9Ex_SetRenderState(dev, D3DRS_COLORWRITEENABLE, 0xF);
        IDirect3DDevice9Ex_SetVertexShader(dev, NULL);
        IDirect3DDevice9Ex_SetPixelShader(dev, g_ps);
        IDirect3DDevice9Ex_SetPixelShaderConstantF(dev, 0, c, 3);
        IDirect3DDevice9Ex_SetTexture(dev, 0, (IDirect3DBaseTexture9 *)g_copy);
        IDirect3DDevice9Ex_SetSamplerState(dev, 0, D3DSAMP_ADDRESSU, D3DTADDRESS_BORDER);
        IDirect3DDevice9Ex_SetSamplerState(dev, 0, D3DSAMP_ADDRESSV, D3DTADDRESS_BORDER);
        IDirect3DDevice9Ex_SetSamplerState(dev, 0, D3DSAMP_BORDERCOLOR, 0xFF000000u);
        IDirect3DDevice9Ex_SetSamplerState(dev, 0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
        IDirect3DDevice9Ex_SetSamplerState(dev, 0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
        IDirect3DDevice9Ex_SetSamplerState(dev, 0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
        IDirect3DDevice9Ex_SetSamplerState(dev, 0, D3DSAMP_SRGBTEXTURE, FALSE);
        IDirect3DDevice9Ex_SetFVF(dev, D3DFVF_XYZRHW | D3DFVF_TEX1);
        if (SUCCEEDED(IDirect3DDevice9Ex_BeginScene(dev))) {
            IDirect3DDevice9Ex_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, q, sizeof q[0]);
            IDirect3DDevice9Ex_EndScene(dev);
        }
        IDirect3DDevice9Ex_SetTexture(dev, 0, NULL);
        IDirect3DDevice9Ex_SetRenderTarget(dev, 0, rt);
        IDirect3DDevice9Ex_SetDepthStencilSurface(dev, ds);
        IDirect3DStateBlock9_Apply(sb);
        st_forget();
        if (rt)
            IDirect3DSurface9_Release(rt);
        if (ds)
            IDirect3DSurface9_Release(ds);
    }
    IDirect3DSurface9_Release(copy);
}

void photo_before_overlay(void)
{
    IDirect3DDevice9Ex *dev = d3d_device();
    IDirect3DSurface9 *bb = NULL, *sys = NULL;
    D3DSURFACE_DESC desc;
    D3DLOCKED_RECT lr;
    WCHAR path[MAX_PATH];
    int ok = 0;
    if (!g_active || !dev)
        return;
    if (photokit_needs_pass(&g_look) && SUCCEEDED(IDirect3DDevice9Ex_GetBackBuffer(dev, 0, 0, D3DBACKBUFFER_TYPE_MONO, &bb))) {
        IDirect3DSurface9_GetDesc(bb, &desc);
        look_pass(dev, bb, &desc);
        IDirect3DSurface9_Release(bb);
        bb = NULL;
    }
    if (!InterlockedExchange(&g_shot, 0))
        return;
    if (SUCCEEDED(IDirect3DDevice9Ex_GetBackBuffer(dev, 0, 0, D3DBACKBUFFER_TYPE_MONO, &bb))) {
        IDirect3DSurface9_GetDesc(bb, &desc);
        if ((desc.Format == D3DFMT_X8R8G8B8 || desc.Format == D3DFMT_A8R8G8B8) &&
            SUCCEEDED(IDirect3DDevice9Ex_CreateOffscreenPlainSurface(dev, desc.Width, desc.Height, desc.Format,
                                                                     D3DPOOL_SYSTEMMEM, &sys, NULL)) &&
            SUCCEEDED(IDirect3DDevice9Ex_GetRenderTargetData(dev, bb, sys)) &&
            SUCCEEDED(IDirect3DSurface9_LockRect(sys, &lr, NULL, D3DLOCK_READONLY))) {
            ok = photo_path(path, MAX_PATH) && save_png(path, (const BYTE *)lr.pBits, (UINT)lr.Pitch, desc.Width, desc.Height);
            IDirect3DSurface9_UnlockRect(sys);
        }
    }
    if (sys)
        IDirect3DSurface9_Release(sys);
    if (bb)
        IDirect3DSurface9_Release(bb);
    if (ok) {
        log_printf("photo: saved %ls\n", wcsrchr(path, L'\\') + 1); /* the name only: no user folders in logs */
        menu_toast("Photo saved to Pictures\\ReJet");
    }
    else
        menu_toast("Couldn't save the photo");
}
