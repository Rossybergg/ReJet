/* Every controller (pads.h). A thread of ReJet's own looks for controllers and reads SDL's, so the game never waits
 * for either: asking XInput about an empty slot is slow, and SDL has to be used from one thread. */
#include "input/pads.h"

#include <stdio.h>
#include <string.h>

#include "env.h"
#include "input/inputscript.h"
#include "input/sdl3.h"
#include "kernel.h"
#include "platform.h"
#include "settings.h"

#define SDL_PADS 4
#define SCAN_MS 500          /* how often new controllers are looked for */
#define READ_MS 3            /* how often SDL's controllers are read */
#define RUMBLE_MS 60000u     /* SDL stops the motors after this, */
#define RUMBLE_AGAIN 30000u  /* so they are asked for again sooner */
#define STICK_USED 16000     /* a stick pushed this far counts as using the controller */

typedef struct SdlPad {
    SDL_Gamepad *pad; /* the pads thread only */
    unsigned source;  /* PADSRC_SDL, 0 = free */
    XINPUT_GAMEPAD now;
    WORD extra; /* BindPad's: paddles, touchpad */
    PadLook look;
    WORD want_l, want_r;
    DWORD sent;
    ULONGLONG sent_at;
} SdlPad;

static SRWLOCK g_lock = SRWLOCK_INIT; /* everything below that both sides use */
static unsigned g_port[PAD_PORTS];
static int g_xinput[4]; /* connected */
static PadLook g_xinput_look[4];
static SdlPad g_sdl[SDL_PADS];
static PadLook g_used;     /* the controller used last */
static unsigned g_used_by; /* its source */
static DWORD g_thread;                /* the pads thread, once it has SDL */
static volatile LONG g_stop, g_stopped; /* pads_stop: asked, done */

static struct {
#define X(ret, name, args) ret(SDLCALL *name) args;
    SDL3_FUNCTIONS(X)
#undef X
} S;

static int in_use(const XINPUT_GAMEPAD *g)
{
    return g->wButtons || g->bLeftTrigger > 64 || g->bRightTrigger > 64 || g->sThumbLX > STICK_USED ||
           g->sThumbLX < -STICK_USED || g->sThumbLY > STICK_USED || g->sThumbLY < -STICK_USED ||
           g->sThumbRX > STICK_USED || g->sThumbRX < -STICK_USED || g->sThumbRY > STICK_USED || g->sThumbRY < -STICK_USED;
}

/* The lock is held. */
static PadLook look_of(unsigned source)
{
    if (PADSRC_IS_XINPUT(source))
        return g_xinput_look[source - 1];
    for (int i = 0; i < SDL_PADS; i++)
        if (g_sdl[i].source == source)
            return g_sdl[i].look;
    return padmap_look(PADKIND_XBOX);
}

/* Who plays as whom, after a change. The lock is held. */
static void assign(void)
{
    unsigned present[4 + SDL_PADS];
    int n = 0;
    for (int i = 0; i < 4; i++)
        if (g_xinput[i])
            present[n++] = PADSRC_XINPUT(i);
    for (int i = 0; i < SDL_PADS; i++)
        if (g_sdl[i].source)
            present[n++] = g_sdl[i].source;
    padmap_assign(g_port, present, n);
    { /* icons: the one used last while it's there, else the first player's */
        int there = 0;
        for (int i = 0; i < n; i++)
            there |= present[i] == g_used_by;
        if (!there) {
            g_used_by = 0;
            for (int p = 0; p < PAD_PORTS && !g_used_by; p++)
                g_used_by = g_port[p];
        }
        g_used = look_of(g_used_by);
    }
}

static void scan_xinput(void)
{
    int now[4], changed = 0;
    XINPUT_STATE s;
    for (int i = 0; i < 4; i++)
        now[i] = XInputGetState((DWORD)i, &s) == ERROR_SUCCESS;
    AcquireSRWLockExclusive(&g_lock);
    for (int i = 0; i < 4; i++)
        if (now[i] != g_xinput[i])
            changed = 1, g_xinput[i] = now[i];
    if (changed)
        assign();
    ReleaseSRWLockExclusive(&g_lock);
}

/* ------------------------------------------------------------------ SDL (the pads thread only) */

static int sdl_load(void)
{
    WCHAR path[MAX_PATH], *slash;
    DWORD n = GetModuleFileNameW(NULL, path, MAX_PATH);
    HMODULE dll;
    if (!n || n >= MAX_PATH || !(slash = wcsrchr(path, L'\\')) || (size_t)(slash - path) + 10 >= MAX_PATH)
        return 0;
    wcscpy_s(slash + 1, MAX_PATH - (size_t)(slash + 1 - path), L"SDL3.dll"); /* ours only, never the PATH's */
    dll = LoadLibraryExW(path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!dll) {
        log_printf("pads: no SDL3.dll beside ReJet.exe (%lu): Xbox controllers and the keyboard only\n", GetLastError());
        return 0;
    }
#define X(ret, name, args)                                                     \
    S.name = (ret(SDLCALL *) args)(void *)GetProcAddress(dll, #name);          \
    if (!S.name) {                                                             \
        log_printf("pads: SDL3.dll has no " #name ": not used\n");             \
        return 0;                                                              \
    }
    SDL3_FUNCTIONS(X)
#undef X
    /* Xbox pads stay XInput's (SDL then names them "XInput#<slot>", so they are told apart), and reading goes on in the
     * background, as XInput's does. */
    S.SDL_SetHint("SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS", "1");
    S.SDL_SetHint("SDL_XINPUT_ENABLED", "1");
    S.SDL_SetHint("SDL_JOYSTICK_RAWINPUT", "0");
    S.SDL_SetHint("SDL_JOYSTICK_WGI", "0");
    S.SDL_SetHint("SDL_JOYSTICK_GAMEINPUT", "0");
    S.SDL_SetHint("SDL_JOYSTICK_HIDAPI_XBOX", "0");
    if (!S.SDL_Init(SDL_INIT_GAMEPAD)) {
        log_printf("pads: SDL didn't start: %s\n", S.SDL_GetError());
        return 0;
    }
    S.SDL_SetGamepadEventsEnabled(false); /* read directly: nothing empties SDL's event queue */
    S.SDL_SetJoystickEventsEnabled(false);
    n = (DWORD)S.SDL_GetVersion();
    log_printf("pads: SDL %lu.%lu.%lu for controllers that aren't XInput\n", n / 1000000, n / 1000 % 1000, n % 1000);
    return 1;
}

static void sdl_scan(void)
{
    int n = 0, changed = 0;
    SDL_JoystickID *ids = S.SDL_GetGamepads(&n);
    PadLook xlook[4];
    for (int i = 0; i < 4; i++)
        xlook[i] = padmap_look(PADKIND_XBOX);
    for (int k = 0; k < SDL_PADS; k++) { /* unplugged */
        int there = 0;
        for (int i = 0; ids && i < n; i++)
            there |= g_sdl[k].source == PADSRC_SDL(ids[i]);
        if (g_sdl[k].source && !there) {
            SDL_Gamepad *old = g_sdl[k].pad;
            log_printf("pads: controller %u gone\n", PADSRC_SDL_ID(g_sdl[k].source));
            AcquireSRWLockExclusive(&g_lock);
            memset(&g_sdl[k], 0, sizeof g_sdl[k]);
            ReleaseSRWLockExclusive(&g_lock);
            S.SDL_CloseGamepad(old);
            changed = 1;
        }
    }
    for (int i = 0; ids && i < n; i++) {
        const char *path = S.SDL_GetGamepadPathForID(ids[i]);
        static const int none[4] = {0, 0, 0, 0};
        int free_slot = -1, known = 0, label[4], type = S.SDL_GetRealGamepadTypeForID(ids[i]);
        SDL_Gamepad *pad;
        if (path && !strncmp(path, "XInput#", 7)) { /* XInput's: only what it really is (Steam says, for its own) */
            int slot = path[7] - '0';
            if (slot >= 0 && slot < 4)
                xlook[slot] = padmap_look_sdl(type, none);
            continue;
        }
        for (int k = 0; k < SDL_PADS; k++) {
            known |= g_sdl[k].source == PADSRC_SDL(ids[i]);
            if (!g_sdl[k].source && free_slot < 0)
                free_slot = k;
        }
        if (known || free_slot < 0)
            continue;
        pad = S.SDL_OpenGamepad(ids[i]);
        if (!pad) {
            static SDL_JoystickID said;
            if (said != ids[i])
                log_printf("pads: controller %u can't be opened: %s\n", ids[i], S.SDL_GetError());
            said = ids[i];
            continue;
        }
        for (int b = 0; b < 4; b++)
            label[b] = S.SDL_GetGamepadButtonLabel(pad, b);
        AcquireSRWLockExclusive(&g_lock);
        g_sdl[free_slot].pad = pad;
        g_sdl[free_slot].source = PADSRC_SDL(ids[i]);
        g_sdl[free_slot].look = padmap_look_sdl(type, label);
        ReleaseSRWLockExclusive(&g_lock);
        { /* its name and model only: no serial number or path */
            const char *name = S.SDL_GetGamepadName(pad);
            log_printf("pads: controller %u: %s (%04X:%04X), SDL type %d, buttons %s\n", ids[i], name ? name : "?",
                       S.SDL_GetGamepadVendor(pad), S.SDL_GetGamepadProduct(pad), type,
                       padmap_face_name(g_sdl[free_slot].look.face[0]));
        }
        changed = 1;
    }
    S.SDL_free(ids);
    AcquireSRWLockExclusive(&g_lock);
    changed |= memcmp(xlook, g_xinput_look, sizeof xlook) != 0;
    memcpy(g_xinput_look, xlook, sizeof xlook);
    if (changed)
        assign();
    ReleaseSRWLockExclusive(&g_lock);
}

static void sdl_read(SdlPad *p)
{
    static const WORD bit[] = {
        [SDL_GAMEPAD_BUTTON_SOUTH] = XINPUT_GAMEPAD_A, [SDL_GAMEPAD_BUTTON_EAST] = XINPUT_GAMEPAD_B,
        [SDL_GAMEPAD_BUTTON_WEST] = XINPUT_GAMEPAD_X, [SDL_GAMEPAD_BUTTON_NORTH] = XINPUT_GAMEPAD_Y,
        [SDL_GAMEPAD_BUTTON_BACK] = XINPUT_GAMEPAD_BACK, [SDL_GAMEPAD_BUTTON_START] = XINPUT_GAMEPAD_START,
        [SDL_GAMEPAD_BUTTON_LEFT_STICK] = XINPUT_GAMEPAD_LEFT_THUMB,
        [SDL_GAMEPAD_BUTTON_RIGHT_STICK] = XINPUT_GAMEPAD_RIGHT_THUMB,
        [SDL_GAMEPAD_BUTTON_LEFT_SHOULDER] = XINPUT_GAMEPAD_LEFT_SHOULDER,
        [SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER] = XINPUT_GAMEPAD_RIGHT_SHOULDER,
        [SDL_GAMEPAD_BUTTON_DPAD_UP] = XINPUT_GAMEPAD_DPAD_UP, [SDL_GAMEPAD_BUTTON_DPAD_DOWN] = XINPUT_GAMEPAD_DPAD_DOWN,
        [SDL_GAMEPAD_BUTTON_DPAD_LEFT] = XINPUT_GAMEPAD_DPAD_LEFT, [SDL_GAMEPAD_BUTTON_DPAD_RIGHT] = XINPUT_GAMEPAD_DPAD_RIGHT};
    XINPUT_GAMEPAD g;
    WORD extra = 0;
    DWORD want;
    ULONGLONG t = GetTickCount64();
    int16_t lt = S.SDL_GetGamepadAxis(p->pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER),
            rt = S.SDL_GetGamepadAxis(p->pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
    memset(&g, 0, sizeof g);
    for (int b = 0; b < (int)(sizeof bit / sizeof bit[0]); b++)
        if (bit[b] && S.SDL_GetGamepadButton(p->pad, b))
            g.wButtons |= bit[b];
    for (int b = SDL_GAMEPAD_BUTTON_MISC1; b <= SDL_GAMEPAD_BUTTON_TOUCHPAD; b++) /* in PadButton's order from PB_MISC */
        if (S.SDL_GetGamepadButton(p->pad, b))
            extra |= (WORD)(1u << (b - SDL_GAMEPAD_BUTTON_MISC1));
    g.bLeftTrigger = (BYTE)(lt > 0 ? lt >> 7 : 0);
    g.bRightTrigger = (BYTE)(rt > 0 ? rt >> 7 : 0);
    g.sThumbLX = S.SDL_GetGamepadAxis(p->pad, SDL_GAMEPAD_AXIS_LEFTX);
    g.sThumbLY = (SHORT)~S.SDL_GetGamepadAxis(p->pad, SDL_GAMEPAD_AXIS_LEFTY); /* up is positive in XInput */
    g.sThumbRX = S.SDL_GetGamepadAxis(p->pad, SDL_GAMEPAD_AXIS_RIGHTX);
    g.sThumbRY = (SHORT)~S.SDL_GetGamepadAxis(p->pad, SDL_GAMEPAD_AXIS_RIGHTY);
    AcquireSRWLockExclusive(&g_lock);
    p->now = g;
    p->extra = extra;
    want = (DWORD)p->want_l << 16 | p->want_r;
    if (in_use(&g) || extra) {
        g_used_by = p->source;
        g_used = p->look;
    }
    ReleaseSRWLockExclusive(&g_lock);
    if (want != p->sent || (want && t - p->sent_at > RUMBLE_AGAIN)) {
        S.SDL_RumbleGamepad(p->pad, (uint16_t)(want >> 16), (uint16_t)want, want ? RUMBLE_MS : 0);
        p->sent = want;
        p->sent_at = t;
    }
}

/* ------------------------------------------------------------------ a pretend controller, for tests */

/* REJET_VIRTUALPAD=ps4, ps5, switch or xbox: SDL's own pretend controller of that make, so the whole way through SDL
 * is tested without the real thing. It presses what REJET_PADINPUT says (REJET_INPUT's format; the first port only). */
static SDL_Joystick *g_virtual;
static InputPress g_press[256];
static int g_presses;
static ULONGLONG g_virtual_t0;

static bool SDLCALL virtual_rumble(void *user, uint16_t low, uint16_t high)
{
    (void)user;
    log_printf("pads: the virtual controller rumbles %u / %u\n", low, high);
    return true;
}

static void virtual_start(void)
{
    static const struct { const char *arg, *name; uint16_t vid, pid; } makes[] = {
        {"ps4", "Virtual DualShock 4", 0x054C, 0x09CC}, {"ps5", "Virtual DualSense", 0x054C, 0x0CE6},
        {"switch", "Virtual Switch Pro Controller", 0x057E, 0x2009}, {"xbox", "Virtual Xbox Controller", 0x045E, 0x0B12}};
    static char text[4096];
    char arg[16];
    SDL_VirtualJoystickDesc d;
    unsigned long ports;
    if (!env_get("REJET_VIRTUALPAD", arg, sizeof arg))
        return;
    memset(&d, 0, sizeof d);
    d.version = sizeof d;
    d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    d.naxes = SDL_GAMEPAD_AXIS_COUNT;
    d.nbuttons = SDL_GAMEPAD_BUTTON_TOUCHPAD + 1;
    d.button_mask = (1u << d.nbuttons) - 1;
    d.axis_mask = (1u << d.naxes) - 1;
    d.Rumble = virtual_rumble;
    for (int i = 0; i < (int)(sizeof makes / sizeof makes[0]); i++)
        if (!strcmp(arg, makes[i].arg)) {
            SDL_JoystickID id;
            d.name = makes[i].name, d.vendor_id = makes[i].vid, d.product_id = makes[i].pid;
            id = S.SDL_AttachVirtualJoystick(&d);
            g_virtual = id ? S.SDL_OpenJoystick(id) : NULL;
        }
    if (!g_virtual) {
        log_printf("pads: no virtual controller \"%s\": %s\n", arg, S.SDL_GetError());
        return;
    }
    S.SDL_SetJoystickVirtualAxis(g_virtual, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, -32768); /* a raw trigger rests there */
    S.SDL_SetJoystickVirtualAxis(g_virtual, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, -32768);
    if (env_get("REJET_PADINPUT", text, sizeof text))
        g_presses = inputscript_parse(text, g_press, 256, &ports);
    g_virtual_t0 = GetTickCount64();
}

static void virtual_play(void)
{
    static const char *const button[] = {"a", "b", "x", "y", "back", "", "start", "ls", "rs", "white", "black",
                                         "up", "down", "left", "right", "misc", "paddle1", "paddle2", "paddle3", "paddle4",
                                         "touchpad"}; /* in SDL's order; white and black: LB, RB */
    static const struct { const char *name; int axis; int16_t to; } stick[] = {
        {"ls_left", SDL_GAMEPAD_AXIS_LEFTX, -32768}, {"ls_right", SDL_GAMEPAD_AXIS_LEFTX, 32767},
        {"ls_up", SDL_GAMEPAD_AXIS_LEFTY, -32768}, {"ls_down", SDL_GAMEPAD_AXIS_LEFTY, 32767},
        {"rs_left", SDL_GAMEPAD_AXIS_RIGHTX, -32768}, {"rs_right", SDL_GAMEPAD_AXIS_RIGHTX, 32767},
        {"rs_up", SDL_GAMEPAD_AXIS_RIGHTY, -32768}, {"rs_down", SDL_GAMEPAD_AXIS_RIGHTY, 32767},
        {"lt", SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 32767}, {"rt", SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 32767}};
    ULONGLONG t = GetTickCount64() - g_virtual_t0;
    int16_t axis[SDL_GAMEPAD_AXIS_COUNT] = {0, 0, 0, 0, -32768, -32768};
    unsigned down = 0;
    for (int i = 0; i < g_presses; i++) {
        const InputPress *p = &g_press[i];
        if (p->port || t < p->at_ms || t >= p->at_ms + p->hold_ms)
            continue;
        for (int b = 0; b < (int)(sizeof button / sizeof button[0]); b++)
            if (!strcmp(p->button, button[b]))
                down |= 1u << b;
        for (int k = 0; k < (int)(sizeof stick / sizeof stick[0]); k++)
            if (!strcmp(p->button, stick[k].name))
                axis[stick[k].axis] = stick[k].to;
    }
    for (int b = 0; b < (int)(sizeof button / sizeof button[0]); b++)
        S.SDL_SetJoystickVirtualButton(g_virtual, b, down >> b & 1);
    for (int a = 0; a < SDL_GAMEPAD_AXIS_COUNT; a++)
        S.SDL_SetJoystickVirtualAxis(g_virtual, a, axis[a]);
}

/* ------------------------------------------------------------------ */

static DWORD WINAPI pads_thread(LPVOID arg)
{
    /* Not under Proton: Wine already presents every controller as XInput, so SDL would only find them twice. */
    int sdl = g_settings.other_pads && !platform_get()->wine[0] && sdl_load();
    ULONGLONG scanned = 0;
    (void)arg;
    if (sdl) {
        virtual_start();
        g_thread = GetCurrentThreadId();
    }
    for (;;) {
        if (sdl && g_stop) {
            for (int i = 0; i < SDL_PADS; i++)
                if (g_sdl[i].source) {
                    S.SDL_RumbleGamepad(g_sdl[i].pad, 0, 0, 0);
                    S.SDL_CloseGamepad(g_sdl[i].pad); /* waits until that has been sent */
                }
            InterlockedExchange(&g_stopped, 1);
            Sleep(INFINITE); /* the process is ending */
        }
        ULONGLONG t = GetTickCount64();
        int reading = 0;
        if (sdl) {
            if (g_virtual)
                virtual_play();
            S.SDL_UpdateGamepads();
        }
        if (t - scanned >= SCAN_MS) {
            scanned = t;
            scan_xinput();
            if (sdl)
                sdl_scan();
        }
        for (int i = 0; sdl && i < SDL_PADS; i++)
            if (g_sdl[i].source) {
                sdl_read(&g_sdl[i]);
                reading = 1;
            }
        Sleep(reading || g_virtual ? READ_MS : SCAN_MS / 5);
    }
}

static BOOL CALLBACK pads_start(PINIT_ONCE once, PVOID param, PVOID *context)
{
    HANDLE h;
    /* On a Steam Deck every controller comes as XInput with nothing to tell them apart: most likely it's the Deck's own. */
    PadKind usual = platform_get()->steam_deck ? PADKIND_DECK : PADKIND_XBOX;
    (void)once, (void)param, (void)context;
    for (int i = 0; i < 4; i++)
        g_xinput_look[i] = padmap_look(usual);
    g_used = padmap_look(usual);
    if (env_present("REJET_NOXINPUT")) /* ignore controllers: keyboard only */
        return TRUE;
    scan_xinput(); /* Xbox pads are there from the first read */
    h = CreateThread(NULL, 1 << 20, pads_thread, NULL, 0, NULL);
    if (h) {
        SetThreadPriority(h, THREAD_PRIORITY_ABOVE_NORMAL); /* it hardly runs, but on time */
        CloseHandle(h);
    }
    return TRUE;
}

static void start(void)
{
    static INIT_ONCE once = INIT_ONCE_STATIC_INIT;
    InitOnceExecuteOnce(&once, pads_start, NULL, NULL);
}

int pads_read(unsigned port, XINPUT_GAMEPAD *g)
{
    BindPad all;
    return pads_read_all(port, g, &all);
}

int pads_read_all(unsigned port, XINPUT_GAMEPAD *g, BindPad *all)
{
    unsigned source;
    int ok = 0;
    memset(g, 0, sizeof *g);
    memset(all, 0, sizeof *all);
    if (port >= PAD_PORTS)
        return 0;
    start();
    AcquireSRWLockExclusive(&g_lock);
    source = g_port[port];
    for (int i = 0; source && i < SDL_PADS; i++)
        if (g_sdl[i].source == source) {
            *g = g_sdl[i].now;
            all->extra = g_sdl[i].extra;
            ok = 1;
        }
    ReleaseSRWLockExclusive(&g_lock);
    if (PADSRC_IS_XINPUT(source)) { /* read now, as fresh as it gets */
        XINPUT_STATE s;
        ok = XInputGetState(source - 1, &s) == ERROR_SUCCESS;
        AcquireSRWLockExclusive(&g_lock);
        if (ok) {
            *g = s.Gamepad;
            if (in_use(g)) {
                g_used_by = source;
                g_used = look_of(source);
            }
        }
        else if (g_xinput[source - 1]) { /* unplugged: known at once, so nobody asks again until it's back */
            g_xinput[source - 1] = 0;
            assign();
        }
        ReleaseSRWLockExclusive(&g_lock);
    }
    all->buttons = g->wButtons;
    all->lt = g->bLeftTrigger;
    all->rt = g->bRightTrigger;
    return ok;
}

void pads_rumble(unsigned port, WORD low, WORD high)
{
    unsigned source;
    if (port >= PAD_PORTS)
        return;
    start();
    AcquireSRWLockExclusive(&g_lock);
    source = g_port[port];
    for (int i = 0; source && i < SDL_PADS; i++)
        if (g_sdl[i].source == source)
            g_sdl[i].want_l = low, g_sdl[i].want_r = high;
    ReleaseSRWLockExclusive(&g_lock);
    if (PADSRC_IS_XINPUT(source)) {
        XINPUT_VIBRATION v = {low, high};
        XInputSetState(source - 1, &v);
    }
}

void pads_stop(void)
{
    if (!g_thread || g_thread == GetCurrentThreadId())
        return;
    InterlockedExchange(&g_stop, 1);
    for (int i = 0; i < 30 && !g_stopped; i++) /* no locks: whoever crashed may hold them */
        Sleep(10);
}

PadLook pads_look(void)
{
    PadLook k;
    start();
    if (g_settings.pad_icons)
        return padmap_look((PadKind)(g_settings.pad_icons - 1));
    AcquireSRWLockExclusive(&g_lock);
    k = g_used;
    ReleaseSRWLockExclusive(&g_lock);
    return k;
}
