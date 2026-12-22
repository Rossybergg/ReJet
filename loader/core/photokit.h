/* Photo mode's free camera (photo.c), kept free of the game so it can be tested. Positions are the game's (y up);
 * the heading is atan2(x, z) of the way the view looks, so a bigger heading turns the view right (as camkit.h). */
#pragma once

typedef struct PhotoCam {
    float eye[3];
    float heading; /* radians: the view looks along (sin, 0, cos) */
    float pitch;   /* radians: + looks up */
} PhotoCam;

/* What moves it this frame: sticks -1..1 (right and up positive), rise -1..1 (up positive), fast 0 or 1. */
typedef struct PhotoInput {
    float move_x, move_y; /* along the ground: right, forward */
    float look_x, look_y; /* turn right, look up */
    float rise;
    int fast;
} PhotoInput;

#define PHOTO_SPEED 0.8f        /* units a frame at full push (about 4 m/s; the game's camera trails at 33-38) */
#define PHOTO_FAST 3.0f         /* times faster while fast is held */
#define PHOTO_TURN 0.035f       /* radians a frame at full push (2 a second) */
#define PHOTO_PITCH_MAX 1.45f   /* nearly straight up or down */
#define PHOTO_RANGE 250.0f      /* how far from the skater it may go (about 20 m) */
#define PHOTO_LOOK_AHEAD 40.0f  /* where the game is told the camera looks: this far ahead of the eye */

/* Starts where the game's camera is: at `eye`, looking at `target`. */
void photokit_begin(PhotoCam *c, const float eye[3], const float target[3]);
/* One frame: turns, then moves along the view's heading (flat) and up, kept within PHOTO_RANGE of `centre`. */
void photokit_step(PhotoCam *c, const PhotoInput *in, const float centre[3]);
/* The point the camera looks at, PHOTO_LOOK_AHEAD ahead of the eye. */
void photokit_target(const PhotoCam *c, float out[3]);
/* A stick value with its dead zone taken off and rescaled, so a resting stick doesn't drift: -1..1. */
float photokit_stick(short raw, short dead);
