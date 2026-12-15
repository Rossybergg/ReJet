/* The right-stick camera's maths (camera.c), kept free of the game so it can be tested. Angles round the skater are
 * atan2(x, z) of the eye's offset from them, radians; positions are the game's (y up). */
#pragma once

typedef struct CamOrbit {
    float pitch;  /* the tilt ReJet adds to the game's camera, radians: + looks down from higher up */
    int idle;     /* frames since the right stick was last pushed */
} CamOrbit;

#define CAMKIT_PITCH_MIN -0.35f      /* the camera's elevation above the skater, radians: a little below ... */
#define CAMKIT_PITCH_MAX 1.2f        /* ... to nearly overhead */
#define CAMKIT_RECENTRE_FRAMES 180   /* auto recentre: after 3 s without the right stick ... */
#define CAMKIT_RECENTRE_SHARE 0.15f  /* ... the camera swings behind, this share of the way each frame */

/* One frame of the right stick (-1..1, right and down positive) at `rate` radians a frame when pushed fully: returns
 * how far to turn the camera round the skater (+ turns the view right) and adds the tilt to o->pitch. */
float camkit_step(CamOrbit *o, float stick_x, float stick_y, float rate);

/* Turns `eye` round `centre` about the vertical by `angle` (+ turns the view right); height and distance stay. */
void camkit_turn(float eye[3], const float centre[3], float angle);

/* The angle round `centre` that `eye` is at. */
float camkit_angle(const float eye[3], const float centre[3]);

/* Turns `eye` round `centre` toward the angle `want`, by `share` of the way (the short way round). */
void camkit_toward(float eye[3], const float centre[3], float want, float share);

/* The eye tilted by o->pitch round the target, its elevation kept between CAMKIT_PITCH_MIN and CAMKIT_PITCH_MAX (the
 * distance stays). Also clamps o->pitch to what can show, so pushing back answers at once. */
void camkit_tilt(CamOrbit *o, const float eye[3], const float target[3], float out[3]);
