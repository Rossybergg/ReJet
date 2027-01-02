/* Custom graffiti: design save layout, fitting, canvas, DXT3 (loader/core/ui/graffkit.c). */
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "d3d/texconv.h"
#include "test.h"
#include "ui/graffkit.h"
#include "xbox/xbox_d3d.h"

/* Each size's file length and where its parts are, from saves made in the game's editor. */
static void layouts(void)
{
    static const struct { int size; size_t total, picture, wall; unsigned w, h; } SIZES[] = {
        {0, 117628, 0x9C + 2048 + 32768, 0x9C + 2048 + 32768 + 65536, 128, 128},
        {1, 117628, 0x9C + 2048 + 32768, 0x9C + 2048 + 32768 + 65536, 128, 128},
        {2, 921468, 0x9C + 3072 + 262144, 0x9C + 3072 + 262144 + 524288, 512, 256},
        {3, 922492, 0x4109C, 0xC109C, 512, 256},
        {4, 1844092, 0x9C + 8192 + 524288, 0x9C + 8192 + 524288 + 1048576, 1024, 256},
    };
    unsigned char *f = (unsigned char *)calloc(1844092 + 1, 1);
    GraffLayout l;
    memcpy(f + 4, "JSRF", 4);
    for (size_t i = 0; i < sizeof SIZES / sizeof SIZES[0]; i++) {
        f[0] = (unsigned char)SIZES[i].size;
        CHECK(graffkit_layout(f, SIZES[i].total, &l));
        CHECK_EQ(l.size, SIZES[i].size);
        CHECK_EQ(l.w, SIZES[i].w);
        CHECK_EQ(l.h, SIZES[i].h);
        CHECK_EQ(l.off[GRAFF_THUMB], 0x9C);
        CHECK_EQ(l.off[GRAFF_PICTURE], SIZES[i].picture);
        CHECK_EQ(l.off[GRAFF_WALL], SIZES[i].wall);
        CHECK_EQ(l.off[GRAFF_END] + 16, SIZES[i].total);
        CHECK(!graffkit_layout(f, SIZES[i].total + 1, &l)); /* the length must agree */
    }
    f[0] = 5;
    CHECK(!graffkit_layout(f, 117628, &l)); /* no such size */
    f[0] = 0;
    f[4] = 'X';
    CHECK(!graffkit_layout(f, 117628, &l)); /* not a JSRF save */
    CHECK(!strcmp(graffkit_size_name(4), "XL") && !strcmp(graffkit_size_name(7), ""));
    free(f);
}

static const unsigned char *px(const unsigned char *bgra, unsigned w, unsigned x, unsigned y)
{
    return bgra + ((size_t)y * w + x) * 4;
}

/* A picture goes on whole (margins see-through) or fills the canvas, scaled smoothly. */
static void fitting(void)
{
    static const unsigned char RED_BLUE[8] = {255, 0, 0, 255, 0, 0, 255, 255}; /* R8G8B8A8, 2x1 */
    static const unsigned char WHITE_CLEAR[8] = {255, 255, 255, 255, 0, 0, 0, 0};
    unsigned char out[8 * 8 * 4];
    graffkit_fit(RED_BLUE, 2, 1, out, 8, 8, GRAFF_FIT); /* 8x4 in the middle */
    CHECK_EQ(px(out, 8, 0, 0)[3], 0);
    CHECK_EQ(px(out, 8, 0, 7)[3], 0);
    CHECK_EQ(px(out, 8, 1, 3)[3], 255);
    CHECK_EQ(px(out, 8, 1, 3)[2], 255); /* red, written B8G8R8A8 */
    CHECK_EQ(px(out, 8, 1, 3)[0], 0);
    CHECK_EQ(px(out, 8, 6, 4)[0], 255); /* blue */
    graffkit_fit(RED_BLUE, 2, 1, out, 8, 8, GRAFF_FILL); /* 16x8, the sides cut off */
    for (unsigned i = 0; i < 64; i++)
        CHECK_EQ(out[i * 4 + 3], 255);
    CHECK(px(out, 8, 0, 4)[2] > 200 && px(out, 8, 7, 4)[0] > 200);
    graffkit_fit(WHITE_CLEAR, 2, 1, out, 1, 1, GRAFF_FIT); /* shrunk: a quarter covered */
    CHECK_EQ(out[3], 64);
    CHECK_EQ(out[0], 255); /* the see-through black doesn't darken it */
    CHECK_EQ(out[2], 255);
}

/* The editor's canvas: paper where see-through, the picture over the paper elsewhere. */
static void canvas(void)
{
    static const unsigned char P[4 * 4] = {0, 0, 0, 0, 255, 255, 255, 255, 0, 0, 255, 255, 0, 0, 0, 128};
    uint16_t c[4];
    graffkit_canvas(P, 4, 1, c);
    CHECK_EQ(c[0], GRAFF_PAPER);
    CHECK_EQ(c[1], 0xFFFF);
    CHECK_EQ(c[2], 0xF800); /* red */
    CHECK_EQ(c[3], 0x630C); /* half-see-through black over the paper: 96, 96, 96 */
}

static double dxt3_error(const unsigned char *bgra, unsigned w, unsigned h, double *max)
{
    FormatInfo fi;
    unsigned char *enc = (unsigned char *)malloc((size_t)w * h);
    DWORD *dec = (DWORD *)malloc((size_t)w * h * 4);
    double sum = 0;
    *max = 0;
    format_info(XD3DFMT_DXT2, &fi);
    graffkit_dxt3(bgra, w, h, enc);
    dxt_decode(&fi, enc, w, h, dec);
    for (size_t i = 0; i < (size_t)w * h; i++)
        for (int k = 0; k < 4; k++) {
            double d = (double)((dec[i] >> (8 * k)) & 0xFF) - bgra[i * 4 + k];
            d = d < 0 ? -d : d;
            if (k == 3 || bgra[i * 4 + 3]) { /* a see-through pixel's colour doesn't show */
                sum += d;
                *max = d > *max ? d : *max;
            }
        }
    free(enc);
    free(dec);
    return sum / ((double)w * h * 4);
}

/* The wall copy: exact for flat 16-bit colours, close for gradients along a line, 4-bit alpha. */
static void wall_copy(void)
{
    unsigned char img[16 * 16 * 4], enc[16 * 16];
    double mean, max;
    for (int i = 0; i < 16 * 16; i++) /* flat red, opaque */
        img[i * 4] = 0, img[i * 4 + 1] = 0, img[i * 4 + 2] = 255, img[i * 4 + 3] = 255;
    mean = dxt3_error(img, 16, 16, &max);
    CHECK_EQ(max, 0);
    for (int i = 0; i < 16 * 16; i++)
        img[i * 4 + 3] = 128;
    graffkit_dxt3(img, 16, 16, enc);
    CHECK_EQ(enc[0], 0x88); /* 128 -> 8 of 15, both pixels */
    for (int y = 0; y < 16; y++) /* a two-way gradient: four shades on a line per block can't be exact */
        for (int x = 0; x < 16; x++) {
            unsigned char *p = img + (y * 16 + x) * 4;
            p[0] = (unsigned char)(x * 16), p[1] = (unsigned char)(y * 16), p[2] = (unsigned char)(255 - x * 8);
            p[3] = 255;
        }
    mean = dxt3_error(img, 16, 16, &max);
    CHECK(mean < 6.5); /* 6.2 and 28; the quick bounding-box encoder first tried by hand: 7.9 and 35 */
    CHECK(max < 30);
    for (int y = 0; y < 16; y++) /* one way */
        for (int x = 0; x < 16; x++) {
            unsigned char *p = img + (y * 16 + x) * 4;
            p[0] = (unsigned char)(x * 16), p[1] = (unsigned char)(x * 12), p[2] = (unsigned char)(255 - x * 8);
        }
    mean = dxt3_error(img, 16, 16, &max);
    CHECK(mean < 1.5); /* 1.1 and 4 */
    CHECK(max < 6);
}

/* The thumbnail: each size's part length, the paper where empty, averaged over the paper elsewhere; M's design
 * is the left 384 of its 512 x 256 canvas. */
static void thumbnail(void)
{
    static const unsigned EDITOR[5] = {2048, 2048, 3072, 4096, 8192};
    unsigned char canvas[8 * 4 * 4];
    unsigned char *m = (unsigned char *)malloc(512 * 256 * 4);
    static const unsigned char WHITE[4] = {255, 255, 255, 255};
    uint16_t t[4];
    unsigned w, h;
    for (int s = 0; s < 5; s++) {
        graffkit_thumb_size(s, &w, &h);
        CHECK_EQ(w * h * 2, EDITOR[s]);
    }
    graffkit_design_size(2, &w, &h);
    CHECK(w == 384 && h == 256);
    graffkit_design_size(3, &w, &h);
    CHECK(w == 512 && h == 256);
    memset(canvas, 0, sizeof canvas);
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++) /* the left half opaque white, the right see-through */
            canvas[(y * 8 + x) * 4 + 0] = canvas[(y * 8 + x) * 4 + 1] = canvas[(y * 8 + x) * 4 + 2] =
                canvas[(y * 8 + x) * 4 + 3] = 255;
    graffkit_thumbnail(canvas, 8, 8, 4, t, 4, 1);
    CHECK_EQ(t[0], 0xFFFF);
    CHECK_EQ(t[2], GRAFF_PAPER);
    graffkit_thumbnail(canvas, 8, 8, 4, t, 2, 1); /* two halves: white, and the paper */
    CHECK_EQ(t[0], 0xFFFF);
    CHECK_EQ(t[1], GRAFF_PAPER);
    graffkit_fit_design(WHITE, 1, 1, m, 2, GRAFF_FILL); /* M: filled to 384, nothing past it */
    CHECK_EQ(m[(100 * 512 + 383) * 4 + 3], 255);
    CHECK_EQ(m[(100 * 512 + 384) * 4 + 3], 0);
    CHECK_EQ(m[(255 * 512 + 511) * 4 + 3], 0);
    free(m);
}

/* M's parts as the game writes them: the canvas readback and the wall copy packed 384 wide, then zeros; the
 * editor's picture 512 wide (checked against a design the game's editor saved). */
static void m_packing(void)
{
    GraffLayout l;
    unsigned char *file = (unsigned char *)calloc(921468, 1), *bgra = (unsigned char *)calloc(512 * 256, 4);
    memcpy(file + 4, "JSRF", 4);
    file[0] = 2;
    CHECK(graffkit_layout(file, 921468, &l));
    for (unsigned y = 0; y < 256; y++) /* opaque white where the design is */
        memset(bgra + (size_t)y * 512 * 4, 255, 384 * 4);
    graffkit_write_design(bgra, &l, file);
    CHECK_EQ(file[l.off[GRAFF_PICTURE] + (1 * 512 + 383) * 4 + 3], 255); /* picture: row 1 at 512 */
    CHECK_EQ(file[l.off[GRAFF_PICTURE] + (1 * 512 + 384) * 4 + 3], 0);
    CHECK_EQ(((uint16_t *)(file + l.off[GRAFF_CANVAS]))[255 * 384 + 383], 0xFFFF); /* canvas: 384 x 256 */
    CHECK_EQ(((uint16_t *)(file + l.off[GRAFF_CANVAS]))[256 * 384], 0);
    CHECK_EQ(file[l.off[GRAFF_WALL] + 6143 * 16], 0xFF); /* wall: 96 x 64 blocks, alpha 15 */
    CHECK_EQ(file[l.off[GRAFF_WALL] + 6144 * 16], 0);
    CHECK_EQ(((uint16_t *)(file + l.off[GRAFF_THUMB]))[0], 0xFFFF);
    free(file);
    free(bgra);
}

/* The menu's preview: each size's canvas, and a picture over a checked grey wall. */
static void preview(void)
{
    static const unsigned char P[4 * 4] = {0, 0, 255, 255, 0, 0, 0, 0, 255, 255, 255, 128, 0, 0, 0, 0};
    unsigned char out[4 * 4], wall[4 * 4];
    unsigned w, h;
    graffkit_canvas_size(4, &w, &h);
    CHECK(w == 1024 && h == 256);
    graffkit_canvas_size(0, &w, &h);
    CHECK(w == 128 && h == 128);
    graffkit_canvas_size(5, &w, &h);
    CHECK(w == 0 && h == 0);
    graffkit_preview(P, 4, 1, out);
    CHECK(out[0] == 0 && out[1] == 0 && out[2] == 255 && out[3] == 255); /* opaque red as it is */
    CHECK_EQ(out[4], 128);                                               /* see-through: the wall */
    CHECK_EQ(out[8], 191);                                               /* half white over 128 */
    graffkit_preview(NULL, 4, 1, wall);                                  /* no picture: the wall alone */
    CHECK(wall[0] == 128 && wall[3] == 255);
}

/* New designs: the save names and folders XCreateSaveGame gives them, and an empty design as the editor
 * starts one (its reset at 0x122D80, from the tables at 0x22C650 and 0x22C8A8). */
/* A design goes in its own place on the sheet and nowhere else. */
static void wall_sheet(void)
{
    enum { SHEET = 1024 * 1024 };
    unsigned char *sheet = (unsigned char *)malloc(SHEET), *wall = (unsigned char *)malloc(1024 * 256);
    CHECK(sheet && wall);
    for (int size = 0; sheet && wall && size < GRAFF_SIZES; size++) {
        unsigned w, h;
        size_t changed = 0;
        graffkit_design_size(size, &w, &h);
        memset(sheet, 0, SHEET);
        for (unsigned i = 0; i < w * h; i++)
            wall[i] = (unsigned char)(1 + i % 251);
        CHECK(!graffkit_sheet_put(sheet, size, wall, w * h - 16)); /* not one of this size */
        CHECK(graffkit_sheet_put(sheet, size, wall, w * h));
        CHECK(graffkit_sheet_is(sheet, size, wall, w * h));
        for (size_t i = 0; i < SHEET; i++)
            changed += sheet[i] != 0;
        CHECK_EQ(changed, w * h);
        for (size_t i = 256 * 1024; i < SHEET; i++) /* the other players' strips */
            changed += sheet[i] != 0;
        CHECK_EQ(changed, w * h);
    }
    if (sheet && wall) { /* SS to L share a sheet without touching */
        static const unsigned char FILL[4] = {1, 2, 3, 4};
        unsigned w, h;
        memset(sheet, 0, SHEET);
        for (int size = 0; size < 4; size++) {
            graffkit_design_size(size, &w, &h);
            memset(wall, FILL[size], w * h);
            graffkit_sheet_put(sheet, size, wall, w * h);
        }
        for (int size = 0; size < 4; size++) {
            graffkit_design_size(size, &w, &h);
            memset(wall, FILL[size], w * h);
            CHECK(graffkit_sheet_is(sheet, size, wall, w * h));
        }
    }
    free(sheet);
    free(wall);
}

static void new_designs(void)
{
    /* folders from real saves: GRAFFITI001 to 005, and the main save */
    static const struct { int slot; const char *dir; } FOLDERS[] = {
        {1, "85BE4CFBC301"}, {2, "85BE4CFBC302"}, {5, "85BE4CFBC305"}, {10, "85BE4CFCC300"}, {280, ""}};
    wchar_t name[12];
    char dir[13];
    for (size_t i = 0; i < sizeof FOLDERS / sizeof FOLDERS[0]; i++) {
        graffkit_save_name(FOLDERS[i].slot, name);
        graffkit_folder_name(name, dir);
        if (FOLDERS[i].dir[0])
            CHECK(!strcmp(dir, FOLDERS[i].dir));
        CHECK_EQ(strlen(dir), 12);
    }
    graffkit_save_name(280, name);
    CHECK(!wcscmp(name, L"GRAFFITI280"));
    graffkit_folder_name(L"JSRF Game Save Data", dir);
    CHECK(!strcmp(dir, "99271B32E8BB"));
    CHECK_EQ(graffkit_file_size(0), 117628);
    CHECK_EQ(graffkit_file_size(2), 921468);
    CHECK_EQ(graffkit_file_size(4), 1844092);
    CHECK_EQ(graffkit_file_size(3), 922492); /* the sizes of real saves */
    CHECK_EQ(graffkit_file_size(5), 0);
    {
        /* the stamp grid as the game's tables have it: SS's first slot, M's middle one, L's and XL's last */
        static const struct { int size, slot; float x, y, scale; } STAMPS[] = {
            {0, 0, -2.2f, 1.6f, 0.7f}, {1, 4, 2.2f, 1.6f, 0.7f}, {2, 7, 0.0f, 0.0f, 0.6f},
            {3, 14, 2.0f, -1.0f, 0.5f}, {4, 14, 1.4f, -0.5f, 0.3f}, {4, 5, -1.4f, 0.0f, 0.3f}};
        for (size_t i = 0; i < sizeof STAMPS / sizeof STAMPS[0]; i++) {
            int size = STAMPS[i].size;
            size_t len = graffkit_file_size(size);
            unsigned char *f = (unsigned char *)malloc(len);
            GraffLayout l;
            float rec[12];
            unsigned none, w, h;
            graffkit_new_design(size, f);
            CHECK(graffkit_layout(f, len, &l));
            CHECK_EQ(l.size, size);
            memcpy(rec, f + l.off[GRAFF_SETTINGS] + STAMPS[i].slot * 48, 48);
            memcpy(&none, rec, 4);
            CHECK_EQ(none, 0xFFFFFFFFu); /* no stamp in it */
            CHECK(rec[3] == STAMPS[i].x && rec[4] == STAMPS[i].y);
            CHECK(rec[5] == 10.0f && rec[6] == 0 && rec[7] == 0 && rec[8] == 0);
            CHECK(rec[9] == STAMPS[i].scale && rec[10] == STAMPS[i].scale && rec[11] == STAMPS[i].scale);
            CHECK_EQ(f[l.off[GRAFF_END] + 12], 3); /* the editor's own last value */
            CHECK_EQ(l.len[GRAFF_SETTINGS], 720);
            graffkit_design_size(size, &w, &h);
            CHECK_EQ(((unsigned short *)(f + l.off[GRAFF_CANVAS]))[0], GRAFF_PAPER); /* empty paper */
            CHECK_EQ(((unsigned short *)(f + l.off[GRAFF_THUMB]))[l.len[GRAFF_THUMB] / 2 - 1], GRAFF_PAPER);
            CHECK_EQ(f[l.off[GRAFF_PICTURE] + 3], 0); /* nothing drawn */
            free(f);
        }
    }
}

void test_graffkit(void)
{
    layouts();
    thumbnail();
    m_packing();
    preview();
    fitting();
    canvas();
    wall_copy();
    new_designs();
    wall_sheet();
}
