/* Which button and key does what (bindkit.h). */
#include "input/bindkit.h"

#include <string.h>

/* XInput's bits (repeated so this file needs nothing of Windows) */
enum { B_DPAD = 0x000F, B_START = 0x0010, B_BACK = 0x0020, B_LS = 0x0040, B_RS = 0x0080, B_LB = 0x0100, B_RB = 0x0200,
       B_A = 0x1000, B_B = 0x2000, B_X = 0x4000, B_Y = 0x8000 };
#define DOWN_AT 64 /* a trigger used as a button counts as down past here */

enum { K_BACK = 0x08, K_TAB = 0x09, K_RETURN = 0x0D, K_SHIFT = 0x10, K_CONTROL = 0x11, K_MENU = 0x12, K_CAPS = 0x14,
       K_ESCAPE = 0x1B, K_SPACE = 0x20, K_LEFT = 0x25, K_DOWN = 0x28, K_PRINT = 0x2C, K_LWIN = 0x5B, K_RWIN = 0x5C,
       K_NUMPAD0 = 0x60, K_F1 = 0x70, K_F8 = 0x77, K_F12 = 0x7B };

void bind_defaults(BindMap *m)
{
    static const BindMap d = {
        .pad = {PB_A, PB_B, PB_X, PB_Y, PB_RT, PB_LT, PB_LS, PB_START, PB_NONE, PB_NONE},
        .key = {K_SPACE, 'X', 'C', 'V', 'E', 'Q', K_SHIFT, K_RETURN, 0, 0, 'W', 'S', 'A', 'D', 'I', 'K', 'J', 'L'},
    };
    *m = d;
}

/* Can this key be this action's? Not the ones that never move, ReJet's F keys, or Windows' own. */
static int key_ok(int act, int vk)
{
    if (act < 0 || act >= ACT_COUNT || act == ACT_SCREENSHOT || act == ACT_PHOTO)
        return 0;
    if (vk == K_RETURN)
        return act == ACT_MAP; /* its own: Enter is Start whatever else is */
    return vk > K_BACK && vk < 0xFF && vk != K_MENU && vk != K_ESCAPE && !(vk >= K_LEFT && vk <= K_DOWN) && vk != K_PRINT &&
           vk != K_LWIN && vk != K_RWIN && vk != K_F1 && !(vk >= K_F8 && vk <= K_F12);
}

void bind_check(BindMap *m)
{
    BindMap d;
    int pads = 1, keys = 1;
    bind_defaults(&d);
    for (int i = 0; i < ACT_PAD_COUNT; i++) {
        if (m->pad[i] >= PB_COUNT)
            pads = 0;
        for (int k = 0; k < i; k++)
            if (m->pad[i] && m->pad[i] == m->pad[k])
                pads = 0;
    }
    for (int i = 0; i < ACT_COUNT; i++) {
        if (i == ACT_SCREENSHOT || i == ACT_PHOTO) {
            m->key[i] = 0;
            continue;
        }
        if (m->key[i] && !key_ok(i, m->key[i]))
            keys = 0;
        for (int k = 0; k < i; k++)
            if (m->key[i] && m->key[i] == m->key[k])
                keys = 0;
    }
    if (!pads)
        memcpy(m->pad, d.pad, sizeof m->pad);
    if (!keys)
        memcpy(m->key, d.key, sizeof m->key);
}

static int holder(const unsigned char *map, int n, int act, int value)
{
    for (int i = 0; i < n; i++)
        if (i != act && map[i] == value)
            return i;
    return -1;
}

int bind_set_pad(BindMap *m, int act, int button, int *other)
{
    *other = -1;
    if (act < 0 || act >= ACT_PAD_COUNT || button <= PB_NONE || button >= PB_COUNT)
        return 0;
    if (m->pad[act] == button) { /* the same again: ReJet's own let go of it */
        if (act >= ACT_GAME_COUNT)
            m->pad[act] = PB_NONE;
        return 1;
    }
    *other = holder(m->pad, ACT_PAD_COUNT, act, button);
    if (*other >= 0)
        m->pad[*other] = PB_NONE;
    m->pad[act] = (unsigned char)button;
    return 1;
}

int bind_set_key(BindMap *m, int act, int vk, int *other)
{
    *other = -1;
    if (!key_ok(act, vk))
        return 0;
    if (m->key[act] == vk)
        return 1;
    *other = holder(m->key, ACT_COUNT, act, vk);
    if (*other >= 0)
        m->key[*other] = 0;
    m->key[act] = (unsigned char)vk;
    return 1;
}

int bind_missing(const BindMap *m, int keys)
{
    for (int i = 0; i < (keys ? ACT_COUNT : ACT_GAME_COUNT); i++)
        if (keys ? !m->key[i] && i != ACT_MAP && i != ACT_SCREENSHOT && i != ACT_PHOTO : !m->pad[i])
            return i;
    return -1;
}

int bind_level(const BindPad *p, int button)
{
    static const unsigned short bit[PB_MISC] = {0, B_A, B_B, B_X, B_Y, B_LB, B_RB, 0, 0, B_START, B_LS, B_RS};
    if (button == PB_LT)
        return p->lt;
    if (button == PB_RT)
        return p->rt;
    if (button <= PB_NONE || button >= PB_COUNT)
        return 0;
    if (button >= PB_MISC)
        return p->extra >> (button - PB_MISC) & 1 ? 255 : 0;
    return p->buttons & bit[button] ? 255 : 0;
}

int bind_down(const BindPad *p, int button)
{
    return bind_level(p, button) > DOWN_AT;
}

int bind_pressed(const BindPad *before, const BindPad *now)
{
    for (int b = PB_A; b < PB_COUNT; b++)
        if (bind_down(now, b) && !bind_down(before, b))
            return b;
    return PB_NONE;
}

/* Does nothing here have this button? */
static int unused(const BindMap *m, int button)
{
    return holder(m->pad, ACT_PAD_COUNT, -1, button) < 0;
}

void bind_apply(const BindMap *m, const BindPad *p, BindOut *out)
{
    memset(out, 0, sizeof *out);
    out->buttons = p->buttons & (B_DPAD | B_BACK);
    if (bind_down(p, m->pad[ACT_MAP]))
        out->buttons |= B_START;
    if (bind_down(p, m->pad[ACT_SHUFFLE]))
        out->buttons |= B_LS;
    if (unused(m, PB_RS) && bind_down(p, PB_RS))
        out->buttons |= B_RS;
    for (int i = 0; i < 4; i++) /* A, B, X, Y: all or nothing, from a trigger too */
        out->analog[i] = bind_down(p, m->pad[ACT_JUMP + i]) ? 255 : 0;
    out->analog[4] = (unsigned char)(unused(m, PB_RB) ? bind_level(p, PB_RB) : 0); /* Black */
    out->analog[5] = (unsigned char)(unused(m, PB_LB) ? bind_level(p, PB_LB) : 0); /* White */
    out->analog[6] = (unsigned char)bind_level(p, m->pad[ACT_CAMERA]);
    out->analog[7] = (unsigned char)bind_level(p, m->pad[ACT_SPRAY]);
}

const char *bind_key_name(int vk)
{
    static char letter[36][2]; /* "0" to "9", "A" to "Z" */
    static const char *const pad[] = {"Num 0", "Num 1", "Num 2", "Num 3", "Num 4", "Num 5", "Num 6", "Num 7",
                                      "Num 8", "Num 9", "Num *", "Num +", "Num ,", "Num -", "Num .", "Num /"};
    static const char *const f[] = {"F1", "F2", "F3", "F4", "F5", "F6", "F7"};
    static const struct { unsigned char vk; const char *name; } named[] = {
        {K_TAB, "Tab"}, {K_RETURN, "Enter"}, {K_SHIFT, "Shift"}, {K_CONTROL, "Ctrl"}, {K_CAPS, "Caps Lock"},
        {K_SPACE, "Space"}, {0x21, "Page Up"}, {0x22, "Page Down"}, {0x23, "End"}, {0x24, "Home"}, {0x2D, "Insert"},
        {0x2E, "Delete"}};
    if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z')) {
        char *s = letter[vk <= '9' ? vk - '0' : vk - 'A' + 10];
        s[0] = (char)vk;
        return s;
    }
    if (vk >= K_NUMPAD0 && vk < K_NUMPAD0 + 16)
        return pad[vk - K_NUMPAD0];
    if (vk >= K_F1 && vk < K_F8)
        return f[vk - K_F1];
    for (int i = 0; i < (int)(sizeof named / sizeof named[0]); i++)
        if (named[i].vk == vk)
            return named[i].name;
    return 0;
}

const char *bind_extra_name(int button)
{
    static const char *const names[] = {"Extra button", "Paddle 1", "Paddle 2", "Paddle 3", "Paddle 4", "Touchpad"};
    return button >= PB_MISC && button < PB_COUNT ? names[button - PB_MISC] : "Not set";
}
