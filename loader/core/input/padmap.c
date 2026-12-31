/* Controller kinds, button names and players (padmap.h). */
#include "input/padmap.h"

/* SDL_GamepadType and SDL_GamepadButtonLabel values (input/sdl3.h; repeated so this file needs nothing of SDL) */
enum { T_PS3 = 4, T_PS5 = 6, T_SWITCH_PRO = 7, T_GAMECUBE = 11, T_STEAM = 12 };
enum { L_A = 1, L_TRIANGLE = 8 };

PadLook padmap_look(PadKind kind)
{
    static const PadLook looks[PADKIND_COUNT] = {
        [PADKIND_XBOX] = {PADKIND_XBOX, {FACE_A, FACE_B, FACE_X, FACE_Y}},
        [PADKIND_PLAYSTATION] = {PADKIND_PLAYSTATION, {FACE_CROSS, FACE_CIRCLE, FACE_SQUARE, FACE_TRIANGLE}},
        [PADKIND_NINTENDO] = {PADKIND_NINTENDO, {FACE_B, FACE_A, FACE_Y, FACE_X}},
        [PADKIND_DECK] = {PADKIND_DECK, {FACE_A, FACE_B, FACE_X, FACE_Y}},
    };
    return looks[(unsigned)kind < PADKIND_COUNT ? kind : PADKIND_XBOX];
}

PadLook padmap_look_sdl(int sdl_type, const int label[4])
{
    PadLook k = padmap_look(sdl_type >= T_PS3 && sdl_type <= T_PS5                ? PADKIND_PLAYSTATION
                            : sdl_type >= T_SWITCH_PRO && sdl_type <= T_GAMECUBE ? PADKIND_NINTENDO
                            : sdl_type == T_STEAM                                ? PADKIND_DECK
                                                                                 : PADKIND_XBOX);
    for (int i = 0; i < 4; i++)
        if (label[i] < L_A || label[i] > L_TRIANGLE)
            return k;
    for (int i = 0; i < 4; i++)
        k.face[i] = (unsigned char)(label[i] - L_A); /* PadFace is in the labels' order */
    return k;
}

const char *padmap_shoulder(PadKind kind, int i)
{
    static const char *const names[PADKIND_COUNT][4] = {
        [PADKIND_XBOX] = {"LB", "RB", "LT", "RT"},
        [PADKIND_PLAYSTATION] = {"L1", "R1", "L2", "R2"},
        [PADKIND_NINTENDO] = {"L", "R", "ZL", "ZR"},
        [PADKIND_DECK] = {"L1", "R1", "L2", "R2"},
    };
    return names[(unsigned)kind < PADKIND_COUNT ? kind : PADKIND_XBOX][i & 3];
}

const char *padmap_face_name(int face)
{
    static const char *const names[] = {"A", "B", "X", "Y", "Cross", "Circle", "Square", "Triangle"};
    return names[face & 7];
}

static int has(const unsigned *list, int n, unsigned source)
{
    for (int i = 0; i < n; i++)
        if (list[i] == source)
            return 1;
    return 0;
}

void padmap_assign(unsigned port[PAD_PORTS], const unsigned *present, int n)
{
    for (int p = 0; p < PAD_PORTS; p++)
        if (port[p] && !has(present, n, port[p]))
            port[p] = 0;
    for (int i = 0; i < n; i++) {
        unsigned s = present[i];
        if (!s || has(port, PAD_PORTS, s))
            continue;
        if (PADSRC_IS_XINPUT(s) && !port[s - 1]) {
            port[s - 1] = s;
            continue;
        }
        for (int p = 0; p < PAD_PORTS; p++)
            if (!port[p]) {
                port[p] = s;
                break;
            }
    }
}
