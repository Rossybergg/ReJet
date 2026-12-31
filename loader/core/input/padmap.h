/* What kind of controller each one is, what its buttons are called, and which player it is (pure, so it is tested).
 * ReJet's buttons are named after the Xbox's, by position: PAD_A is the bottom face button on every controller. */
#pragma once

#define PAD_PORTS 4

typedef enum PadKind { PADKIND_XBOX, PADKIND_PLAYSTATION, PADKIND_NINTENDO, PADKIND_DECK, PADKIND_COUNT } PadKind;

/* What is printed on a face button. The first four are the letters, the last four PlayStation's symbols. */
typedef enum PadFace { FACE_A, FACE_B, FACE_X, FACE_Y, FACE_CROSS, FACE_CIRCLE, FACE_SQUARE, FACE_TRIANGLE } PadFace;

/* A controller's look: its kind, and its face buttons in the order bottom, right, left, top (the Xbox's A, B, X, Y).
 * Kept apart from the kind because pads differ: an 8BitDo's letters can be laid out either way. */
typedef struct PadLook {
    PadKind kind;
    unsigned char face[4];
} PadLook;

/* The usual look of a kind. */
PadLook padmap_look(PadKind kind);

/* A look from what SDL says: its SDL_GamepadType, and its SDL_GamepadButtonLabel for the bottom, right, left and top
 * buttons (0 = it doesn't know: the kind's usual one). */
PadLook padmap_look_sdl(int sdl_type, const int label[4]);

/* The names on the shoulder buttons and triggers: left, right shoulder, left, right trigger. */
const char *padmap_shoulder(PadKind kind, int i);

/* The bottom face button's name, for sentences ("A", "Cross", "B"). */
const char *padmap_face_name(int face);

/* Which controller plays as which player. A source is any non-zero number that names one controller: 1 to 4 are
 * XInput's own slots, others are SDL's. A controller keeps its player until it is unplugged; a new XInput one takes the
 * player XInput gives it if that is free, anything else the first free one. */
#define PADSRC_XINPUT(i) ((unsigned)(i) + 1u)
#define PADSRC_IS_XINPUT(s) ((s) >= 1u && (s) <= 4u)
#define PADSRC_SDL(id) ((unsigned)(id) + 16u)
#define PADSRC_SDL_ID(s) ((s) - 16u)
void padmap_assign(unsigned port[PAD_PORTS], const unsigned *present, int n);
