/* Decals on walls (loader/core/d3d/decalkit.c): which passes lie on another, and which one to pull forward. */
#include "test.h"

#include "d3d/decalkit.h"

/* One model's vertex buffer, as JSRF's buildings: a wall, then windows on it in their own passes. Vertices are 4
 * floats (x y z u) so the stride isn't 12. Quads are triangle lists of 6 indices. Walls here are planes of constant
 * x, seen from the camera at x = 0 (in front of them). */
static float g_vb[64][4];
static unsigned short g_ib[128];
static const float CAMERA[3] = {0.0f, 100.0f, 100.0f};

static void quad(int at, float x, float y0, float y1, float z0, float z1, int flip)
{
    float c[4][3] = {{x, y0, z0}, {x, y1, z0}, {x, y1, z1}, {x, y0, z1}};
    for (int i = 0; i < 4; i++) {
        int j = flip ? 3 - i : i; /* wound the other way */
        g_vb[at + i][0] = c[j][0], g_vb[at + i][1] = c[j][1], g_vb[at + i][2] = c[j][2], g_vb[at + i][3] = 0.0f;
    }
}

static void quad_idx(int at, int v)
{
    static const int o[6] = {0, 1, 2, 0, 2, 3};
    for (int i = 0; i < 6; i++)
        g_ib[at + i] = (unsigned short)(v + o[i]);
}

/* Each draw first lets the kit learn what is waiting (the game's draws do it once a frame, a little at a time). */
static int layer(DecalKit *k, unsigned frame, int at)
{
    decal_learn(k, 1u << 30);
    return decal_layer(k, frame, NULL, CAMERA, (const unsigned char *)g_vb, sizeof g_vb[0], &g_ib[at], 6, 5);
}

void test_decalkit(void)
{
    DecalKit *k = decal_new();
    CHECK(k != NULL);
    if (!k)
        return;
    /* The wall: x = 3092.04443 (as in Chuo Street's capture) */
    quad(0, 3092.04443f, 0, 200, 0, 200, 0);
    /* A window exactly on it, wound the other way (as the capture's) */
    quad(4, 3092.04443f, 110, 180, 65, 145, 1);
    /* A sign 0.2 in front of it, towards the camera (as the captures' panels at 3412.04 on a wall at 3412.24) */
    quad(8, 3091.84443f, 20, 60, 20, 60, 0);
    /* A panel beside the wall on the same plane, not overlapping it */
    quad(12, 3092.04443f, 0, 200, 210, 300, 0);
    /* A panel 3 units in front: a separate surface */
    quad(16, 3089.0f, 20, 60, 100, 140, 0);
    /* A floor crossing the wall */
    g_vb[20][0] = 3000, g_vb[20][1] = 50, g_vb[20][2] = 0;
    g_vb[21][0] = 3200, g_vb[21][1] = 50, g_vb[21][2] = 0;
    g_vb[22][0] = 3200, g_vb[22][1] = 50, g_vb[22][2] = 200;
    g_vb[23][0] = 3000, g_vb[23][1] = 50, g_vb[23][2] = 200;
    for (int q = 0; q < 6; q++)
        quad_idx(q * 6, q * 4);

    /* Frames 1 and 2: everything seen once, then learned from its second frame on (one-off draws never are) */
    for (int at = 0; at <= 30; at += 6)
        CHECK(layer(k, 1, at) == 0);
    for (int at = 0; at <= 30; at += 6)
        CHECK(layer(k, 2, at) == 0); /* each is learned before the next draw, so the window's partner isn't yet */
    /* Frame 3, the game's order: the wall, then what lies on it */
    CHECK(layer(k, 3, 0) == 0);
    CHECK(layer(k, 3, 6) == 1);  /* the window on the plane, drawn later */
    CHECK(layer(k, 3, 12) == 1); /* the sign 0.2 in front */
    CHECK(layer(k, 3, 18) == 0); /* beside the wall */
    CHECK(layer(k, 3, 24) == 0); /* 3 units in front */
    CHECK(layer(k, 3, 30) == 0); /* the floor */

    /* Frame 4, the window and the sign before the wall. The window lies on the plane, so the later wall wins the tie
     * (as the original's depth test); the sign is in front, so it is still the one pulled, never the wall. */
    CHECK(layer(k, 4, 12) == 1);
    CHECK(layer(k, 4, 6) == 0);
    CHECK(layer(k, 4, 0) == 1);

    /* Seen from behind the wall, the sign is the farther one: not pulled (the wall hides it, as it should) */
    {
        static const float behind[3] = {5000.0f, 100.0f, 100.0f};
        CHECK(decal_layer(k, 6, NULL, behind, (const unsigned char *)g_vb, sizeof g_vb[0], &g_ib[12], 6, 5) == 0);
    }

    /* A detail that is a model of its own, at the same place: compared in the world, so found too */
    {
        static float other[4][4];
        static const unsigned short ix[6] = {0, 1, 2, 0, 2, 3};
        for (int i = 0; i < 4; i++)
            for (int j = 0; j < 4; j++)
                other[i][j] = g_vb[4 + i][j];
        for (unsigned f = 6; f <= 7; f++) { /* seen, then learned */
            CHECK(layer(k, f, 0) == 0);
            CHECK(decal_layer(k, f, NULL, CAMERA, (const unsigned char *)other, sizeof other[0], ix, 6, 5) == 0);
        }
        CHECK(layer(k, 8, 0) == 0);
        CHECK(decal_layer(k, 8, NULL, CAMERA, (const unsigned char *)other, sizeof other[0], ix, 6, 5) == 1);
    }

    /* A window on the window: two layers */
    quad(24, 3092.04443f, 120, 170, 70, 140, 0);
    quad_idx(36, 24);
    CHECK(layer(k, 9, 36) == 0);  /* first sight */
    CHECK(layer(k, 10, 36) == 0); /* learned from here */
    CHECK(layer(k, 11, 0) == 0);
    CHECK(layer(k, 11, 6) == 1);
    CHECK(layer(k, 11, 36) == 2);

    /* A moving object (its world matrix changes) is never pulled, even on a wall */
    {
        float world[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        static float car[4][4];
        static const unsigned short ix[6] = {0, 1, 2, 0, 2, 3};
        for (int i = 0; i < 4; i++)
            for (int j = 0; j < 4; j++)
                car[i][j] = g_vb[4 + i][j];
        for (unsigned f = 20; f < 24; f++) {
            world[13] = (float)(f - 20) * 0.001f; /* creeping up the wall */
            CHECK(layer(k, f, 0) == 0);
            CHECK(decal_layer(k, f, world, CAMERA, (const unsigned char *)car, sizeof car[0], ix, 6, 5) == 0);
        }
    }

    /* Prims without triangles, and nonsense, are left alone */
    CHECK(decal_layer(k, 30, NULL, CAMERA, (const unsigned char *)g_vb, sizeof g_vb[0], g_ib, 6, 2) == 0);
    CHECK(decal_layer(k, 30, NULL, CAMERA, NULL, 16, g_ib, 6, 5) == 0);
    CHECK(decal_layer(NULL, 20, NULL, CAMERA, (const unsigned char *)g_vb, 16, g_ib, 6, 5) == 0);
    decal_free(k);
}
