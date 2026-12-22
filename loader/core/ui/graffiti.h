/* Custom graffiti from a picture (docs/ENHANCEMENTS.md): pictures in ReJet's graffiti folder replace
 * one of the player's own designs, saved in the game's graffiti editor. The game's files and code
 * are unchanged; the design save is rewritten as the editor would write it and signed again. */
#pragma once
#include <stddef.h>

#define GRAFF_MAX_DESIGNS 32
#define GRAFF_MAX_PICTURES 64

typedef struct GraffDesign {
    wchar_t dir[260];   /* the save's folder */
    int number;         /* GRAFFITI00N's N; 0 if the save doesn't say */
    int size;           /* 0 SS .. 4 XL */
    int has_original;   /* ReJet kept the design from before its first import */
    char label[32];     /* "Design 1 (M)" */
} GraffDesign;

/* ReJet's graffiti folder, %LOCALAPPDATA%\rejet\graffiti (made if missing). */
const wchar_t *graffiti_folder(void);
/* The player's designs, by number. */
int graffiti_designs(GraffDesign *out, int max);
/* The pictures in the graffiti folder (PNG, JPEG, BMP), by name; names in UTF-8 for the menu. */
int graffiti_pictures(char (*names)[64], int max);
/* Put picture `name` (from graffiti_pictures) on design `d`: GRAFF_FIT or GRAFF_FILL. 1 on success;
 * `msg` says what happened either way, in plain words. */
int graffiti_import(const GraffDesign *d, const char *name, int mode, char *msg, size_t n);
/* Picture `name` from the graffiti folder as R8G8B8A8 (free() it); NULL if it can't be read. */
unsigned char *graffiti_picture(const char *name, unsigned *w, unsigned *h);
/* The design as the editor shows it, B8G8R8A8 at its canvas size (free() it); NULL if unreadable. */
unsigned char *graffiti_design_picture(const GraffDesign *d, unsigned *w, unsigned *h);
/* Open the graffiti folder on the desktop; 0 if it couldn't be. */
int graffiti_open_folder(void);
/* Put back the design as it was before ReJet's first import into it. */
int graffiti_restore(const GraffDesign *d, char *msg, size_t n);
