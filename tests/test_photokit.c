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
