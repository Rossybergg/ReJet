/* The right-stick camera's maths (loader/core/camkit.c). */
#include <math.h>

#include "test.h"
#include "camkit.h"

#define PI_F 3.14159265f

static float dist(const float a[3], const float b[3])
{
    float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return sqrtf(x * x + y * y + z * z);
}

void test_camkit(void)
{
    /* the game's skating camera: 38 behind and 4 above, looking along +z */
    const float target[3] = {100, 50, 200}, eye[3] = {100, 54, 162};
    float e[3], out[3];
    CamOrbit o = {0};

    /* turning the view right a quarter turn puts the eye on the left, the same distance away and height */
    e[0] = eye[0], e[1] = eye[1], e[2] = eye[2];
    camkit_turn(e, target, PI_F / 2);
    CHECK_NEAR(e[0], 62, 0.01);
    CHECK_NEAR(e[1], 54, 1e-6);
    CHECK_NEAR(e[2], 200, 0.01);
    /* half a turn: in front, looking back */
    camkit_turn(e, target, PI_F / 2);
    CHECK_NEAR(e[0], 100, 0.01);
    CHECK_NEAR(e[2], 238, 0.01);
    CHECK_NEAR(camkit_angle(e, target), 0, 1e-4);
    CHECK_NEAR(camkit_angle(eye, target), PI_F, 1e-4);

    /* toward: a share of the way, the short way round, keeping the distance */
    e[0] = eye[0], e[1] = eye[1], e[2] = eye[2]; /* at pi */
    camkit_toward(e, target, -PI_F / 2 - PI_F / 4 + 2 * PI_F, 0.5f); /* -135 deg: 45 deg away across the wrap */
    CHECK_NEAR(fabsf(camkit_angle(e, target)), PI_F - PI_F / 8, 1e-3);
    CHECK_NEAR(dist(e, target), dist(eye, target), 0.01);
    for (int i = 0; i < 200; i++)
        camkit_toward(e, target, PI_F / 2, CAMKIT_RECENTRE_SHARE);
    CHECK_NEAR(camkit_angle(e, target), PI_F / 2, 1e-3);

    /* tilt: none leaves the eye; up raises it, keeping the distance, and never past nearly overhead */
    camkit_tilt(&o, eye, target, out);
    CHECK_NEAR(out[0], eye[0], 1e-3);
    CHECK_NEAR(out[1], eye[1], 1e-3);
    CHECK_NEAR(out[2], eye[2], 1e-3);
    o.pitch = 0.5f;
    camkit_tilt(&o, eye, target, out);
    CHECK(out[1] > eye[1] + 10);
    CHECK_NEAR(dist(out, target), dist(eye, target), 0.01);
    o.pitch = 10;
    camkit_tilt(&o, eye, target, out);
    CHECK_NEAR(atan2f(out[1] - target[1], 200 - out[2]), CAMKIT_PITCH_MAX, 1e-3);
    /* and the tilt held is clamped too, so pushing back answers at once */
    CHECK_NEAR(o.pitch + atan2f(4, 38), CAMKIT_PITCH_MAX, 1e-3);
    o.pitch = -10;
    camkit_tilt(&o, eye, target, out);
    CHECK_NEAR(atan2f(out[1] - target[1], 200 - out[2]), CAMKIT_PITCH_MIN, 1e-3);
    o.pitch = 1;
    camkit_tilt(&o, target, target, out); /* an eye on the target is left alone */
    CHECK_NEAR(out[0], target[0], 1e-6);

    /* the stick: turns while pushed, tilt adds up and stays; let go and nothing moves */
    o.pitch = 0, o.idle = 50;
    CHECK_NEAR(camkit_step(&o, 1, 0, 0.05f), 0.05, 1e-6);
    CHECK_EQ(o.idle, 0);
    CHECK_NEAR(camkit_step(&o, 0, -1, 0.05f), 0, 1e-6);
    CHECK_NEAR(o.pitch, -0.05, 1e-6);
    for (int i = 0; i < 1000; i++)
        CHECK_NEAR(camkit_step(&o, 0, 0, 0.05f), 0, 1e-6);
    CHECK_NEAR(o.pitch, -0.05, 1e-6); /* the tilt stays where it was put */
    CHECK_EQ(o.idle, CAMKIT_RECENTRE_FRAMES); /* counted up to the recentre, then held there */

    /* auto recentre sets the steering lock once a swing, not every frame of it (the review, 2026-12-15) */
    o.swinging = 0;
    CHECK_EQ(camkit_recentre_lock(&o, 0.3f), 0); /* a small catch-up on a curve: no lock */
    CHECK_EQ(camkit_recentre_lock(&o, -2.0f), 1); /* a real swing: once */
    for (int i = 0; i < 60; i++)
        CHECK_EQ(camkit_recentre_lock(&o, 1.5f - i * 0.02f), 0);
    CHECK_EQ(camkit_recentre_lock(&o, 0.01f), 0); /* behind again */
    CHECK_EQ(camkit_recentre_lock(&o, 1.0f), 1);  /* the next swing locks again */
}
