/* XPP (Xbox USB peripherals) -> the host's controllers (input/pads.h). Four gamepad ports; port 1 falls back to the
 * keyboard when no controller is connected there. Memory units and headsets report "none".
 *
 * Xbox layouts (XINPUT_STATE/GAMEPAD) differ from Windows XInput: digital buttons are only
 * the d-pad, Start, Back and stick clicks; A/B/X/Y/Black/White and both triggers are
 * pressure-sensitive bytes (bAnalogButtons).
 *
 * Copied from ReWhacked. JSRF's engine polls through its own DirectInput-style pad objects
 * (docs/SUBSYSTEMS.md, poll 0x167C50); the XDK 4134 XPP signatures match 4831's. Modern
 * controls (a camera hook in ReWhacked) are not ported yet. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "d3d/d3d.h"
#include "env.h"
#include "hle.h"
#include "input/inputscript.h"
#include "input/padkit.h"
#include "input/pads.h"
#include "input/xpp.h"
#include "kernel.h"
#include "settings.h"
#include "ui/menu.h"
#include "xboxkrnl_impl.h"
#include "xdk_addrs.gen.h"

#include "disc.h"

#define GAMEPAD_TYPE ((const void *)(UINT_PTR)GA(0x001BD320)) /* XDEVICE_TYPE_GAMEPAD (pushed by the engine, 0x1677BA) */
#define PORTS 4

/* Xbox structures (natural alignment gives the Xbox offsets). */
typedef struct XB_GAMEPAD {
    WORD wButtons;            /* 1 up, 2 down, 4 left, 8 right, 0x10 start, 0x20 back, 0x40 LS, 0x80 RS */
    BYTE bAnalogButtons[8];   /* A, B, X, Y, Black, White, left trigger, right trigger */
    SHORT sThumbLX, sThumbLY, sThumbRX, sThumbRY;
} XB_GAMEPAD;

typedef struct XB_INPUT_STATE {
    DWORD dwPacketNumber;
    XB_GAMEPAD Gamepad;
} XB_INPUT_STATE;

typedef struct XB_FEEDBACK {
    DWORD dwStatus;
    HANDLE hEvent;
    BYTE Reserved[58];
    WORD wLeftMotorSpeed;
    WORD wRightMotorSpeed;
} XB_FEEDBACK;

typedef struct Port {
    int open;
    DWORD packet;
    XB_GAMEPAD last;
    WORD want_l, want_r; /* the motor speeds the game last asked for */
    DWORD sent;          /* what the controller was last given (left << 16 | right) */
} Port;

static Port g_ports[PORTS];
static DWORD g_known_devices;

static int keyboard_active(void)
{
    HWND fg = GetForegroundWindow();
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    return pid == GetCurrentProcessId();
}

static int key(int vk)
{
    return (GetAsyncKeyState(vk) & 0x8000) != 0;
}

/* Is the player's key for this down? */
static int act_key(int act)
{
    return g_settings.binds.key[act] && key(g_settings.binds.key[act]);
}

static SHORT axis_keys(int plus, int minus)
{
    return (SHORT)((act_key(plus) ? 32767 : 0) - (act_key(minus) ? 32767 : 0));
}

/* The keyboard on port 1, as the player has it (bindkit.h). These never move: the arrows = d-pad, Enter = Start (as well
 * as the Map key), Esc = B, Backspace = Back. Z is a second Jump key while Jump's own is Space. */
static void read_keyboard(XB_GAMEPAD *g)
{
    const BindMap *m = &g_settings.binds;
    int z = m->key[ACT_JUMP] == VK_SPACE && !memchr(m->key, 'Z', sizeof m->key) && key('Z');
    memset(g, 0, sizeof *g);
    if (!keyboard_active())
        return;
    g->wButtons = (WORD)((key(VK_UP) ? 1 : 0) | (key(VK_DOWN) ? 2 : 0) | (key(VK_LEFT) ? 4 : 0) | (key(VK_RIGHT) ? 8 : 0) |
                         ((key(VK_RETURN) && !key(VK_MENU)) /* not Alt+Enter: full screen */ ||
                          (m->key[ACT_MAP] != VK_RETURN && act_key(ACT_MAP)) ? 0x10 : 0) |
                         (key(VK_BACK) ? 0x20 : 0) | (act_key(ACT_SHUFFLE) ? 0x40 : 0));
    g->bAnalogButtons[0] = act_key(ACT_JUMP) || z ? 255 : 0;
    g->bAnalogButtons[1] = act_key(ACT_BOOST) || key(VK_ESCAPE) ? 255 : 0;
    g->bAnalogButtons[2] = act_key(ACT_TRICK1) ? 255 : 0;
    g->bAnalogButtons[3] = act_key(ACT_TRICK2) ? 255 : 0;
    g->bAnalogButtons[6] = act_key(ACT_CAMERA) ? 255 : 0;
    g->bAnalogButtons[7] = act_key(ACT_SPRAY) ? 255 : 0;
    g->sThumbLX = axis_keys(ACT_RIGHT, ACT_LEFT);
    g->sThumbLY = axis_keys(ACT_FORWARD, ACT_BACKWARD);
    g->sThumbRX = axis_keys(ACT_LOOK_RIGHT, ACT_LOOK_LEFT);
    g->sThumbRY = axis_keys(ACT_LOOK_UP, ACT_LOOK_DOWN);
}

/* Test hook (REJET_AUTOPRESS=1): on port 1, tap Start then A for 0.2 s every 3 s, so
 * automated runs can get past the intro and through menus. */
static int autopress(XB_GAMEPAD *g)
{
    static int enabled = -1;
    ULONGLONG t;
    if (enabled < 0) { /* 1 = Start then A, 2 = A only */
        enabled = env_long("REJET_AUTOPRESS", 0);
    }
    if (enabled <= 0)
        return 0;
    { /* REJET_AUTOPRESS_UNTIL=<seconds>: stop pressing after that long */
        static ULONGLONG start, until = (ULONGLONG)-1;
        if (!start) {
            start = GetTickCount64();
            long seconds = env_long("REJET_AUTOPRESS_UNTIL", -1);
            if (seconds >= 0)
                until = (ULONGLONG)seconds * 1000;
        }
        if (GetTickCount64() - start > until)
            return 0;
    }
    t = GetTickCount64() % 3000;
    if (t < 200 && enabled == 1)
        g->wButtons |= 0x10;            /* Start */
    else if (t >= 1500 && t < 1700)
        g->bAnalogButtons[0] = 255;     /* A */
    return 1;
}

/* Test hook: REJET_INPUT="<seconds>[@<port 1-4>]:<button>,..." presses a button for 0.2 s at
 * that time (seconds from the first input poll), e.g. "3:start,5:down,6:a,9@2:start". Buttons:
 * a b x y black white start back up down left right lt rt, ls_up/ls_down/ls_left/ls_right and rs_up/rs_down/
 * rs_left/rs_right (a stick pushed fully). Ports named in the script count as connected controllers, so split
 * screen can be tested without real pads. "unplug" takes a port's controller away for as long as it's held ("9@2:unplug/5"). */
#define SCRIPT_MAX INPUTSCRIPT_MAX
typedef InputPress ScriptPress;
static ScriptPress g_script[SCRIPT_MAX];
static int g_script_n = -1;
static unsigned long g_script_ports; /* ports the script uses (virtual controllers) */
static ULONGLONG g_script_t0;

static void script_load(void)
{
    g_script_n = inputscript_from_env(g_script, SCRIPT_MAX, &g_script_ports);
    if (g_script_n < 0) {
        log_printf("input: REJET_INPUT is too long to read (over %d characters): no scripted presses\n",
                   INPUTSCRIPT_TEXT - 1);
        g_script_n = 0;
    }
    else if (g_script_n)
        log_printf("input: script with %d presses, virtual controllers mask %lX\n", g_script_n, g_script_ports);
}

static void script_apply(DWORD port, XB_GAMEPAD *g)
{
    ULONGLONG t;
    if (g_script_n < 0)
        script_load();
    if (!g_script_t0)
        g_script_t0 = GetTickCount64();
    if (!g_script_n)
        return;
    t = GetTickCount64() - g_script_t0;
    for (int i = 0; i < g_script_n; i++) {
        const ScriptPress *p = &g_script[i];
        const char *b = p->button;
        if (p->port != port || t < p->at_ms || t >= p->at_ms + p->hold_ms)
            continue;
        { /* log each press once, when the game first sees it */
            static unsigned char logged[SCRIPT_MAX];
            if (!logged[i]) {
                logged[i] = 1;
                log_printf("input: script %.1f s port %lu %s (seen at %.2f s)\n", p->at_ms / 1000.0, p->port + 1,
                           b, t / 1000.0);
            }
        }
        if (!strcmp(b, "up")) g->wButtons |= 1;
        else if (!strcmp(b, "down")) g->wButtons |= 2;
        else if (!strcmp(b, "left")) g->wButtons |= 4;
        else if (!strcmp(b, "right")) g->wButtons |= 8;
        else if (!strcmp(b, "start")) g->wButtons |= 0x10;
        else if (!strcmp(b, "back")) g->wButtons |= 0x20;
        else if (!strcmp(b, "a")) g->bAnalogButtons[0] = 255;
        else if (!strcmp(b, "b")) g->bAnalogButtons[1] = 255;
        else if (!strcmp(b, "x")) g->bAnalogButtons[2] = 255;
        else if (!strcmp(b, "y")) g->bAnalogButtons[3] = 255;
        else if (!strcmp(b, "black")) g->bAnalogButtons[4] = 255;
        else if (!strcmp(b, "white")) g->bAnalogButtons[5] = 255;
        else if (!strcmp(b, "lt")) g->bAnalogButtons[6] = 255;
        else if (!strcmp(b, "rt")) g->bAnalogButtons[7] = 255;
        else if (!strcmp(b, "ls_up")) g->sThumbLY = 32767;
        else if (!strcmp(b, "ls_down")) g->sThumbLY = -32767;
        else if (!strcmp(b, "ls_left")) g->sThumbLX = -32767;
        else if (!strcmp(b, "ls_right")) g->sThumbLX = 32767;
        else if (!strcmp(b, "rs_up")) g->sThumbRY = 32767;
        else if (!strcmp(b, "rs_down")) g->sThumbRY = -32767;
        else if (!strcmp(b, "rs_left")) g->sThumbRX = -32767;
        else if (!strcmp(b, "rs_right")) g->sThumbRX = 32767;
    }
}

/* Test hook (REJET_INPUTLOG=1): logs what is pressed on port 1 as "input: pressed <seconds>:<button> held <s>", in
 * REJET_INPUT's names and its clock (seconds from the first poll), so a route played by hand can be scripted. */
static void record_input(const XB_GAMEPAD *g)
{
    static const char *const names[] = {"up", "down", "left", "right", "start", "back", "a", "b", "x", "y", "black",
                                        "white", "lt", "rt", "ls_up", "ls_down", "ls_left", "ls_right"};
    static int enabled = -1;
    static ULONGLONG t0, since[sizeof names / sizeof names[0]]; /* 0: up */
    ULONGLONG now = GetTickCount64();
    if (enabled < 0) {
        enabled = env_long("REJET_INPUTLOG", 0) != 0;
        t0 = g_script_t0;
    }
    if (!enabled)
        return;
    for (int i = 0; i < (int)(sizeof names / sizeof names[0]); i++) {
        int down = i < 6    ? g->wButtons >> i & 1
                   : i < 14 ? g->bAnalogButtons[i - 6] > 64
                   : i == 14 ? g->sThumbLY > 16000
                   : i == 15 ? g->sThumbLY < -16000
                   : i == 16 ? g->sThumbLX < -16000
                             : g->sThumbLX > 16000;
        if (down && !since[i]) {
            since[i] = now;
        } else if (!down && since[i]) {
            log_printf("input: pressed %.2f:%s held %.2f, frame %lu\n", (since[i] - t0) / 1000.0, names[i],
                       (now - since[i]) / 1000.0, d3d_frame());
            since[i] = 0;
        }
    }
}

static int script_unplugged(DWORD port)
{
    const ULONGLONG t = g_script_t0 ? GetTickCount64() - g_script_t0 : 0;
    for (int i = 0; i < g_script_n; i++)
        if (g_script[i].port == port && t >= g_script[i].at_ms && t < g_script[i].at_ms + g_script[i].hold_ms && !strcmp(g_script[i].button, "unplug"))
            return 1;
    return 0;
}

/* Host controller -> Xbox gamepad. Returns 0 if nothing is connected on that port. */
static int read_port(DWORD port, XB_GAMEPAD *g)
{
    XINPUT_GAMEPAD s;
    BindPad pad;
    BindOut out;
    if (g_script_n < 0)
        script_load();
    if (script_unplugged(port))
        return 0;
    if (!pads_read_all(port, &s, &pad)) {
        if (port == 0) {
            read_keyboard(g);
            autopress(g);
            script_apply(port, g);
            return 1;
        }
        if (g_script_ports & (1u << port)) { /* virtual controller from REJET_INPUT */
            memset(g, 0, sizeof *g);
            script_apply(port, g);
            return 1;
        }
        return 0;
    }
    memset(g, 0, sizeof *g);
    bind_apply(&g_settings.binds, &pad, &out); /* as the player has them */
    g->wButtons = out.buttons;
    memcpy(g->bAnalogButtons, out.analog, sizeof g->bAnalogButtons);
    g->sThumbLX = s.sThumbLX;
    g->sThumbLY = s.sThumbLY;
    g->sThumbRX = s.sThumbRX;
    g->sThumbRY = s.sThumbRY;
    if (port == 0)
        autopress(g); /* test hook also works with a controller connected */
    script_apply(port, g);
    return 1;
}

static DWORD connected_mask(void)
{
    DWORD mask = 0;
    XB_GAMEPAD g;
    for (DWORD p = 0; p < PORTS; p++)
        if (read_port(p, &g))
            mask |= 1u << p;
    return mask;
}

static void XBAPI hle_XInitDevices(DWORD PreallocTypeCount, const void *PreallocTypes)
{
    (void)PreallocTypeCount;
    (void)PreallocTypes;
    g_known_devices = connected_mask();
    log_printf("input: XInitDevices, gamepads on ports mask %lX (port 1 falls back to keyboard)\n",
               g_known_devices);
}

static DWORD XBAPI hle_XGetDevices(const void *DeviceType)
{
    if (DeviceType != GAMEPAD_TYPE)
        return 0; /* no memory units or headsets */
    return g_known_devices = connected_mask();
}

static BOOL XBAPI hle_XGetDeviceChanges(const void *DeviceType, DWORD *pInsertions, DWORD *pRemovals)
{
    DWORD now, before = g_known_devices;
    *pInsertions = *pRemovals = 0;
    if (DeviceType != GAMEPAD_TYPE)
        return FALSE;
    now = connected_mask();
    g_known_devices = now;
    *pInsertions = now & ~before;
    *pRemovals = before & ~now;
    if (*pInsertions || *pRemovals)
        log_printf("input: ports inserted %lX removed %lX\n", *pInsertions, *pRemovals);
    return *pInsertions || *pRemovals;
}

static HANDLE XBAPI hle_XInputOpen(const void *DeviceType, DWORD dwPort, DWORD dwSlot, const void *pPolling)
{
    (void)dwSlot;
    (void)pPolling;
    if (DeviceType != GAMEPAD_TYPE || dwPort >= PORTS)
        return NULL;
    g_ports[dwPort].open = 1;
    return (HANDLE)&g_ports[dwPort];
}

static void rumble_update(Port *p);

static void XBAPI hle_XInputClose(HANDLE h)
{
    Port *p = (Port *)h;
    if (p) { /* the motors stop with the handle */
        p->open = 0;
        p->want_l = p->want_r = 0;
        rumble_update(p);
    }
}

static DWORD XBAPI hle_XInputPoll(HANDLE h)
{
    (void)h;
    return ERROR_SUCCESS;
}

/* The motors at the Rumble setting, and still while the ReJet menu is open (the game is paused, and may have left them
 * running); sent only when they change, so the menu closing or the setting changing takes effect on the next poll. */
static void rumble_update(Port *p)
{
    int on = !menu_is_open();
    WORD l = on ? padkit_rumble(p->want_l, g_settings.rumble) : 0, r = on ? padkit_rumble(p->want_r, g_settings.rumble) : 0;
    DWORD now = (DWORD)l << 16 | r;
    if (now != p->sent) {
        pads_rumble((unsigned)(p - g_ports), l, r);
        p->sent = now;
    }
}

void xpp_rumble_refresh(void)
{
    for (int i = 0; i < PORTS; i++)
        if (g_ports[i].open || g_ports[i].sent)
            rumble_update(&g_ports[i]);
}

static DWORD XBAPI hle_XInputGetState(HANDLE h, XB_INPUT_STATE *pState)
{
    Port *p = (Port *)h;
    XB_GAMEPAD g;
    if (!p || !read_port((DWORD)(p - g_ports), &g))
        return ERROR_DEVICE_NOT_CONNECTED;
    if (p == g_ports)
        record_input(&g);
    rumble_update(p);
    if (menu_filter_pad((unsigned)(p - g_ports), &g.wButtons)) /* ReJet menu open, or just closed */
        memset(&g, 0, sizeof g);
    if (memcmp(&g, &p->last, sizeof g)) {
        p->packet++;
        p->last = g;
    }
    pState->dwPacketNumber = p->packet;
    pState->Gamepad = g;
    return ERROR_SUCCESS;
}

static DWORD XBAPI hle_XInputSetState(HANDLE h, XB_FEEDBACK *pFeedback)
{
    Port *p = (Port *)h;
    if (p) {
        static int logged;
        if (!logged && (pFeedback->wLeftMotorSpeed || pFeedback->wRightMotorSpeed)) {
            logged = 1;
            log_printf("input: the game asks for rumble (port %d, %u / %u); Rumble %d%%\n", (int)(p - g_ports) + 1,
                       pFeedback->wLeftMotorSpeed, pFeedback->wRightMotorSpeed, g_settings.rumble);
        }
        p->want_l = pFeedback->wLeftMotorSpeed;
        p->want_r = pFeedback->wRightMotorSpeed;
        rumble_update(p);
    }
    pFeedback->dwStatus = ERROR_SUCCESS; /* completes immediately */
    if (pFeedback->hEvent)
        SetEvent(pFeedback->hEvent);
    return ERROR_IO_PENDING;
}

static DWORD XBAPI hle_XInputGetCapabilities(HANDLE h, BYTE *pCapabilities)
{
    if (!h)
        return ERROR_DEVICE_NOT_CONNECTED;
    memset(pCapabilities, 0xFF, 26); /* every input and both motors supported */
    pCapabilities[0] = 1;            /* XINPUT_DEVSUBTYPE_GC_GAMEPAD */
    pCapabilities[1] = pCapabilities[2] = pCapabilities[3] = 0;
    return ERROR_SUCCESS;
}

/* XInitDevices has two entries named by XbSymbolDatabase; the engine calls the jmp stub at
 * 0x1BE0BA (to 0x1BD68C), which is patched. */
const HlePatch g_input_patches[] = {
    {PA(0x001BE0BAu), (void *)hle_XInitDevices, "XInitDevices"},
    {XDK_XAPILIB_XGetDevices, (void *)hle_XGetDevices, "XGetDevices"},
    {XDK_XAPILIB_XGetDeviceChanges, (void *)hle_XGetDeviceChanges, "XGetDeviceChanges"},
    {XDK_XAPILIB_XInputOpen, (void *)hle_XInputOpen, "XInputOpen"},
    {XDK_XAPILIB_XInputClose, (void *)hle_XInputClose, "XInputClose"},
    {XDK_XAPILIB_XInputPoll, (void *)hle_XInputPoll, "XInputPoll"},
    {XDK_XAPILIB_XInputGetState, (void *)hle_XInputGetState, "XInputGetState"},
    {XDK_XAPILIB_XInputSetState, (void *)hle_XInputSetState, "XInputSetState"},
    {XDK_XAPILIB_XInputGetCapabilities, (void *)hle_XInputGetCapabilities, "XInputGetCapabilities"},
};
const unsigned g_input_patch_count = sizeof g_input_patches / sizeof g_input_patches[0];
