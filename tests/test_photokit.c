/* Photo mode's free camera (loader/core/photokit.c). */
#include <math.h>

#include "test.h"
#include "../loader/core/photokit.h"

static int near(float a, float b) { return fabsf(a - b) < 1e-3f; }

void test_photokit(void)
{
    PhotoCam c;
    PhotoInput none = {0}, in;
    float centre[3] = {0, 0, 0}, eye[3] = {0, 10, 0}, target[3] = {0, 10, 40}, t[3];

    /* starts looking the way the game's camera did */
    photokit_begin(&c, eye, target);
    CHECK(near(c.heading, 0) && near(c.pitch, 0));
    photokit_target(&c, t);
    CHECK(near(t[0], 0) && near(t[1], 10) && near(t[2], PHOTO_LOOK_AHEAD));

    /* still sticks: nothing moves */
    photokit_step(&c, &none, centre);
    CHECK(near(c.eye[0], 0) && near(c.eye[1], 10) && near(c.eye[2], 0));

    /* forward moves along the view, flat; right is +x when looking down +z with a bigger heading turning right */
    in = none, in.move_y = 1;
    photokit_step(&c, &in, centre);
    CHECK(near(c.eye[2], PHOTO_SPEED) && near(c.eye[1], 10));
    in = none, in.move_x = 1;
    photokit_step(&c, &in, centre);
    CHECK(near(c.eye[0], PHOTO_SPEED));
    in = none, in.rise = 1, in.fast = 1;
    photokit_step(&c, &in, centre);
    CHECK(near(c.eye[1], 10 + PHOTO_SPEED * PHOTO_FAST));

    /* looking up stops short of straight up */
    in = none, in.look_y = 1;
    for (int i = 0; i < 200; i++)
        photokit_step(&c, &in, centre);
    CHECK(near(c.pitch, PHOTO_PITCH_MAX));
    /* turning wraps */
    in = none, in.look_x = 1;
    for (int i = 0; i < 400; i++)
        photokit_step(&c, &in, centre);
    CHECK(c.heading <= 3.1416f && c.heading >= -3.1416f);

    /* kept within range of the skater */
    in = none, in.move_y = 1, in.fast = 1;
    for (int i = 0; i < 2000; i++)
        photokit_step(&c, &in, centre);
    {
        float d = sqrtf(c.eye[0] * c.eye[0] + c.eye[1] * c.eye[1] + c.eye[2] * c.eye[2]);
        CHECK(d <= PHOTO_RANGE + 1e-2f);
    }

    /* the stick dead zone */
    CHECK(photokit_stick(3000, 7849) == 0);
    CHECK(near(photokit_stick(32767, 7849), 1) && near(photokit_stick(-32768, 7849), -1));
    CHECK(photokit_stick(20000, 7849) > 0 && photokit_stick(20000, 7849) < 1);

    /* a camera looking straight down still gets a heading */
    {
        float e2[3] = {0, 50, 0}, t2[3] = {0, 0, 0};
        photokit_begin(&c, e2, t2);
        CHECK(near(c.pitch, -PHOTO_PITCH_MAX));
    }
}

void test_photokit_look(void)
{
    PhotoLook l = {0};
    char v[48];
    CHECK(!photokit_needs_pass(&l));
    for (int i = 0; i < 40; i++)
        photokit_change(&l, PHOTO_ROW_FOV, 1);
    CHECK(l.fov == PHOTO_FOV_MAX);
    CHECK(near(photokit_fov_scale(&l), 1.0f + PHOTO_FOV_MAX * PHOTO_FOV_STEP));
    CHECK(!photokit_needs_pass(&l)); /* the field of view is the game's own projection */
    photokit_row_value(&l, PHOTO_ROW_FOV, 90.0f, v, sizeof v);
    CHECK(v[0] == '1' && v[1] == '4' && v[2] == '4'); /* 90 x 1.6 */
    for (int i = 0; i < 40; i++)
        photokit_change(&l, PHOTO_ROW_ROLL, -1);
    CHECK(l.roll == -PHOTO_ROLL_MAX && photokit_needs_pass(&l));
    photokit_change(&l, PHOTO_ROW_LENS, -1);
    CHECK(l.lens == PHOTO_LENS_FISHEYE); /* lists go round */
    {
        PhotoLook w = {0};
        w.lens = PHOTO_LENS_WIDE;
        CHECK(photokit_fov_scale(&w) > 1.2f && !photokit_needs_pass(&w)); /* wide: more of the scene, not bent */
        w.lens = PHOTO_LENS_FISHEYE;
        CHECK(photokit_fov_scale(&w) > 1.5f && photokit_needs_pass(&w)); /* fisheye: more still, then bent */
    }
    photokit_change(&l, PHOTO_ROW_FILTER, -1);
    CHECK(l.filter == PHOTO_FILTERS - 1);
    photokit_change(&l, PHOTO_ROW_VIGNETTE, 1);
    photokit_change(&l, PHOTO_ROW_VIGNETTE, 1);
    CHECK(l.vignette == 0);
    /* turned pictures are enlarged just enough to keep their corners */
    CHECK(near(photokit_roll_zoom(0, 16.0f / 9), 1));
    {
        float a = 16.0f / 9, t = 0.5f, z = photokit_roll_zoom(t, a);
        /* every screen corner, turned and shrunk by z, lands inside the picture */
        for (int sx = -1; sx <= 1; sx += 2)
            for (int sy = -1; sy <= 1; sy += 2) {
                float x = sx * a, y = (float)sy;
                float rx = (x * cosf(t) - y * sinf(t)) / z, ry = (x * sinf(t) + y * cosf(t)) / z;
                CHECK(fabsf(rx) <= a + 1e-3f && fabsf(ry) <= 1 + 1e-3f);
            }
    }
    CHECK(photokit_lens_strength(PHOTO_LENS_NORMAL) == 0 && photokit_lens_strength(PHOTO_LENS_WIDE) == 0 &&
          photokit_lens_strength(PHOTO_LENS_FISHEYE) > 0);
}
