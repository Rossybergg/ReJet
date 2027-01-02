/* Custom graffiti from a picture (docs/ENHANCEMENTS.md): pictures in ReJet's graffiti folder become new
 * graffiti designs; the player's designs are never changed, only deleted when asked. The game's files and
 * code are unchanged; each new design save is written as the game's editor starts one and signed as the
 * game signs it. */
#pragma once
#include <stddef.h>

#define GRAFF_MAX_DESIGNS 280 /* the game's slots, GRAFFITI001 to GRAFFITI280 */
#define GRAFF_MAX_PICTURES 64

typedef struct GraffDesign {
    wchar_t dir[260];   /* the save's folder */
    int number;         /* GRAFFITI00N's N; 0 if the save doesn't say */
    int size;           /* 0 SS .. 4 XL */
    char label[32];     /* "Design 1 (M)" */
} GraffDesign;

/* ReJet's graffiti folder, `graffiti` in its data folder (datadir.h; made if missing), and how the menu names it. */
const char *graffiti_folder_label(void);
const wchar_t *graffiti_folder(void);
/* The player's designs, by number. */
int graffiti_designs(GraffDesign *out, int max);
/* The pictures in the graffiti folder (PNG, JPEG, BMP), by name; names in UTF-8 for the menu. */
int graffiti_pictures(char (*names)[64], int max);
/* Picture `name` from the graffiti folder as R8G8B8A8 (free() it); NULL if it can't be read. */
unsigned char *graffiti_picture(const char *name, unsigned *w, unsigned *h);
/* The design as the editor shows it, B8G8R8A8 at its canvas size (free() it); NULL if unreadable. */
unsigned char *graffiti_design_picture(const GraffDesign *d, unsigned *w, unsigned *h);
/* What walls show of the player's design GRAFFITI`number` (DXT3, free() it); NULL if there's none of that size. */
unsigned char *graffiti_wall(int number, int size, size_t *len);
/* A whole file (free() it); NULL if it can't be read. */
unsigned char *graffiti_read_file(const wchar_t *path, size_t *len);
/* Open the graffiti folder on the desktop; 0 if it couldn't be. */
int graffiti_open_folder(void);
/* A new design of `size` (0 SS .. 4 XL) from picture `name`, in the first free slot. 1 on success, with
 * its number in *number; `msg` says what happened either way. */
int graffiti_create(int size, const char *name, int mode, int *number, char *msg, size_t n);
/* Delete design `d` from the game for good. */
int graffiti_delete(const GraffDesign *d, char *msg, size_t n);
