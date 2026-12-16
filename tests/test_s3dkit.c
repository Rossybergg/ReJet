/* 3D sound's maths (loader/core/audio/s3dkit.c). */
#include "test.h"
#include "audio/s3dkit.h"

void test_s3dkit(void)
{
    S3dListener l;
    S3dSource s;
    float g[2];

    /* Distance, as the Xbox's library: full volume within min, the inverse law past it, a fixed level past max */
    CHECK_NEAR(s3d_distance_gain(0.5f, 1.0f, 100.0f, 1.0f), 1.0f, 1e-6f);
    CHECK_NEAR(s3d_distance_gain(2.0f, 1.0f, 100.0f, 1.0f), 0.5f, 1e-6f);
    CHECK_NEAR(s3d_distance_gain(10.0f, 5.0f, 100.0f, 1.0f), 0.5f, 1e-6f);
    CHECK_NEAR(s3d_distance_gain(10.0f, 5.0f, 100.0f, 0.0f), 1.0f, 1e-6f); /* rolloff 0: no fall-off */
    CHECK_NEAR(s3d_distance_gain(1000.0f, 1.0f, 4.0f, 1.0f), 0.25f, 1e-6f);
    CHECK_NEAR(s3d_distance_gain(3.0f, 1.0f, 100.0f, 2.0f), 1.0f / 6.0f, 1e-6f);
    /* The game's rolloff 0.2: full volume out to five times min, then half as loud at ten times */
    CHECK_NEAR(s3d_distance_gain(90.0f, 20.0f, 500.0f, 0.2f), 1.0f, 1e-6f);
    CHECK_NEAR(s3d_distance_gain(200.0f, 20.0f, 500.0f, 0.2f), 0.5f, 1e-6f);
    CHECK_NEAR(s3d_distance_gain(5000.0f, 20.0f, 500.0f, 0.2f), 1.0f / 5.8f, 1e-5f); /* past max */
    CHECK_NEAR(s3d_distance_gain(2.0f, 0.0f, 100.0f, 1.0f), 0.5f, 1e-6f); /* a bad min is taken as 1 */

    /* In front, near: as before 3D sound */
    s3d_listener_default(&l);
    s3d_source_default(&s);
    s.pos[2] = 0.5f;
    s3d_gains(&l, &s, g);
    CHECK_NEAR(g[0], 1.0f, 1e-6f);
    CHECK_NEAR(g[1], 1.0f, 1e-6f);

    /* Far away (the Chuo Street hum heard from the whole area): quiet */
    s.pos[2] = 200.0f;
    s.min_dist = 2.0f;
    s3d_gains(&l, &s, g);
    CHECK(g[0] < 0.02f && g[1] < 0.02f);

    /* To the right (x, with y up and z ahead): louder on the right, same power as the centre */
    s3d_source_default(&s);
    s.pos[0] = 0.5f;
    s3d_gains(&l, &s, g);
    CHECK(g[1] > g[0]);
    CHECK_NEAR(g[0] * g[0] + g[1] * g[1], 2.0f, 1e-5f);

    /* The listener turned to face +x: a source at +x is ahead, one at -z is to its right */
    l.front[0] = 1.0f, l.front[2] = 0.0f;
    s.pos[0] = 0.5f;
    s3d_gains(&l, &s, g);
    CHECK_NEAR(g[0], g[1], 1e-6f);
    s.pos[0] = 0.0f, s.pos[2] = -0.5f;
    s3d_gains(&l, &s, g);
    CHECK(g[1] > g[0]);

    /* The listener moved: distance is from it */
    s3d_listener_default(&l);
    s3d_source_default(&s);
    l.pos[0] = 100.0f;
    s.pos[0] = 101.5f; /* 1.5 away, on its right */
    s3d_gains(&l, &s, g);
    CHECK(g[1] > g[0]);
    CHECK(g[0] * g[0] + g[1] * g[1] < 2.0f);

    /* Head relative: the position is from the listener, whatever its place */
    s.mode = S3D_MODE_HEADRELATIVE;
    s.pos[0] = 0.0f, s.pos[2] = 0.5f;
    s3d_gains(&l, &s, g);
    CHECK_NEAR(g[0], 1.0f, 1e-6f);
    CHECK_NEAR(g[1], 1.0f, 1e-6f);
    /* ...and its side is measured against the listener's orientation, as the Xbox's library does */
    l.front[0] = 1.0f, l.front[2] = 0.0f;
    s.pos[0] = 0.0f, s.pos[2] = -0.5f;
    s3d_gains(&l, &s, g);
    CHECK(g[1] > g[0]);
    l.front[0] = 0.0f, l.front[2] = 1.0f;

    /* Disabled: as it is, wherever it is */
    s.mode = S3D_MODE_DISABLE;
    s.pos[0] = 5000.0f;
    s3d_gains(&l, &s, g);
    CHECK_NEAR(g[0], 1.0f, 1e-6f);
    CHECK_NEAR(g[1], 1.0f, 1e-6f);

    /* Rolloff from the buffer and the listener multiply; a source at the listener is centred */
    s3d_listener_default(&l);
    s3d_source_default(&s);
    l.rolloff = 2.0f;
    s.rolloff = 0.5f;
    s.pos[2] = 2.0f;
    s3d_gains(&l, &s, g);
    CHECK_NEAR(g[0], 0.5f, 1e-6f);
    s.pos[2] = 0.0f;
    s3d_gains(&l, &s, g);
    CHECK_NEAR(g[0], 1.0f, 1e-6f);
    CHECK_NEAR(g[1], 1.0f, 1e-6f);
}
