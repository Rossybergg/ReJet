/* Custom graffiti (docs/SUBSYSTEMS.md, "Custom graffiti"): a design save's layout, and turning a
 * picture into a design: fitted to the canvas, the editor's canvas, and the DXT3 wall copy stages
 * use. Pure functions on memory, so tests/ can check them; graffiti.c reads and writes the files. */
#pragma once
#include <stddef.h>
#include <stdint.h>

/* A design save's parts, in file order; each has its signature after the header. */
enum {
    GRAFF_HEADER,   /* size code, counter, "JSRF" */
    GRAFF_THUMB,    /* the thumbnail the game's menus show: R5G6B5, the paper where empty */
    GRAFF_CANVAS,   /* the canvas read back from its render target: R5G6B5 */
    GRAFF_PICTURE,  /* what the editor shows: B8G8R8A8, straight alpha */
    GRAFF_WALL,     /* what stages show: DXT3 */
    GRAFF_SETTINGS,
    GRAFF_END,
    GRAFF_PARTS
};
#define GRAFF_SIG_OFFSET 0x10u /* the parts' signatures, 20 bytes each, in part order */
#define GRAFF_SIG_BYTES 20u
#define GRAFF_PAPER 0xC618u    /* the editor's paper grey: its save makes these canvas pixels see-through */

typedef struct GraffLayout {
    int size;        /* 0 SS, 1 S, 2 M, 3 L, 4 XL */
    unsigned w, h;   /* the canvas */
    size_t off[GRAFF_PARTS], len[GRAFF_PARTS];
    size_t total;    /* the file's length */
} GraffLayout;

/* The layout of a design save of `len` bytes; 1 if it is one (header, size and length agree). */
int graffkit_layout(const unsigned char *file, size_t len, GraffLayout *out);
/* The game keeps designs in slots GRAFFITI001 to GRAFFITI280 (it looks at every one). */
#define GRAFF_MAX_SLOTS 280
/* Slot n's save name, L"GRAFFITI" and n as three digits (1 to 280). */
void graffkit_save_name(int slot, wchar_t name[12]);
/* The save folder XCreateSaveGame makes for a save name: each UTF-16 character folded into
 * h = (h * 0x10000 + c) mod 0xFFFFFFFFFFC5, as 12 hex digits (0x1476FC). */
void graffkit_folder_name(const wchar_t *save_name, char out[13]);
/* The length of a size's design save, 0 for no such size. */
size_t graffkit_file_size(int size);
/* A new, empty design save of `size` as the editor starts one: the header, no stamps in its 15 stamp
 * slots (each placed on the size's grid), the rest zero. `file` holds graffkit_file_size(size). Not signed. */
void graffkit_new_design(int size, unsigned char *file);
/* "SS", "S", "M", "L", "XL"; "" for anything else. */
const char *graffkit_size_name(int size);
#define GRAFF_SIZES 5
/* A size's canvas (128 x 128 to 1024 x 256); 0 x 0 for anything else. */
void graffkit_canvas_size(int size, unsigned *w, unsigned *h);
/* The part of the canvas a design uses, from its top left: all of it, except M's 384 x 256 of 512 x 256. */
void graffkit_design_size(int size, unsigned *w, unsigned *h);
/* The thumbnail's size: 32 x 32, 32 x 32, 48 x 32, 64 x 32, 128 x 32. */
void graffkit_thumb_size(int size, unsigned *w, unsigned *h);
/* The thumbnail of a canvas's used part (dw x dh of a canvas `w` wide): averaged, over the paper. */
void graffkit_thumbnail(const unsigned char *bgra, unsigned w, unsigned dw, unsigned dh, uint16_t *thumb,
                        unsigned tw, unsigned th);
/* Write a design's pictures into its save (`file`, laid out by `l`) from its canvas (bgra, l->w x l->h): the
 * editor's picture on the whole canvas, and the thumbnail, the canvas readback and the wall copy packed to the
 * part the design uses (M: 384 wide, the rest of those parts zero, as the game writes them). Not signed. */
void graffkit_write_design(const unsigned char *bgra, const GraffLayout *l, unsigned char *file);
/* graffkit_fit into the used part of a size's canvas, the rest see-through: bgra is the whole canvas. */
void graffkit_fit_design(const unsigned char *rgba, unsigned sw, unsigned sh, unsigned char *bgra, int size, int mode);
/* The sheet walls are drawn from: 1024 x 1024 DXT3, a 256-high strip for each player with a place for each size (XL
 * has a sheet of its own). Puts a design's wall copy in the first player's strip; 0 if it isn't one of that size. */
int graffkit_sheet_put(unsigned char *sheet, int size, const unsigned char *wall, size_t len);
/* Whether the design there is this one. */
int graffkit_sheet_is(const unsigned char *sheet, int size, const unsigned char *wall, size_t len);
/* A picture over a checked grey wall, as B8G8R8A8 opaque: how the menu shows a design. */
void graffkit_preview(const unsigned char *bgra, unsigned w, unsigned h, unsigned char *out);

/* How a picture goes on the canvas: all of it, centred with see-through margins, or filling
 * the canvas with the overflow cut off evenly. */
enum { GRAFF_FIT, GRAFF_FILL };
/* Scale an R8G8B8A8 picture (straight alpha) onto a w x h B8G8R8A8 canvas: averaged when shrunk,
 * smooth when enlarged, colour weighted by alpha so see-through pixels don't darken edges. */
void graffkit_fit(const unsigned char *rgba, unsigned sw, unsigned sh, unsigned char *bgra, unsigned w,
                  unsigned h, int mode);
/* The editor's canvas for a picture: the picture over the paper, in R5G6B5 as the Xbox stores it. */
void graffkit_canvas(const unsigned char *bgra, unsigned w, unsigned h, uint16_t *canvas);
/* The wall copy: DXT3 (4-bit alpha, colour from the best pair found for each 4x4 block). w and h
 * are multiples of 4; out holds w * h bytes. */
void graffkit_dxt3(const unsigned char *bgra, unsigned w, unsigned h, unsigned char *out);
