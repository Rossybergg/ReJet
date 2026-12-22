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

/* The look of the picture: rows of the photo mode panel, each a step through its values. */
enum { PHOTO_ROW_FOV, PHOTO_ROW_ROLL, PHOTO_ROW_LENS, PHOTO_ROW_FILTER, PHOTO_ROW_VIGNETTE, PHOTO_ROWS };
enum { PHOTO_LENS_NORMAL, PHOTO_LENS_WIDE, PHOTO_LENS_FISHEYE, PHOTO_LENSES };
enum { PHOTO_FILTER_NONE, PHOTO_FILTER_VIVID, PHOTO_FILTER_BW, PHOTO_FILTER_NOIR, PHOTO_FILTER_SEPIA,
       PHOTO_FILTER_CYAN, PHOTO_FILTER_FADED, PHOTO_FILTERS };

typedef struct PhotoLook {
    int fov;      /* steps of PHOTO_FOV_STEP from the game's own (0) */
    int roll;     /* steps of PHOTO_ROLL_STEP degrees, + turns the picture clockwise */
    int lens;     /* PHOTO_LENS_* */
    int filter;   /* PHOTO_FILTER_* */
    int vignette; /* 0 or 1 */
} PhotoLook;

#define PHOTO_FOV_STEP 0.05f /* the game's field of view times 1 + fov * this */
#define PHOTO_FOV_MIN -10    /* half */
#define PHOTO_FOV_MAX 12     /* 1.6 times */
#define PHOTO_ROLL_STEP 5
#define PHOTO_ROLL_MAX 9     /* 45 degrees either way */
#define PHOTO_FOV_LIMIT 0x7800 /* the widest view asked of the game (binary angle, 169 degrees) */

/* One step of `row` (dir -1 or +1): numbers stop at their ends, lists and switches go round. */
void photokit_change(PhotoLook *l, int row, int dir);
/* The row's name and its value as shown ("Field of view", "70°"); game_fov_deg is the game's own, 0 if unknown. */
const char *photokit_row_name(int row);
void photokit_row_value(const PhotoLook *l, int row, float game_fov_deg, char *out, unsigned n);
/* What the game's field of view is multiplied by (the lens's widening included). */
float photokit_fov_scale(const PhotoLook *l);
/* 1 when the picture needs ReJet's pass (roll, the fisheye, a filter or the vignette). */
int photokit_needs_pass(const PhotoLook *l);
/* How much a picture turned by `radians` must be enlarged so its corners stay filled, on a screen `aspect` wide. */
float photokit_roll_zoom(float radians, float aspect);
/* The lens's barrel strength (0 for normal). */
float photokit_lens_strength(int lens);
