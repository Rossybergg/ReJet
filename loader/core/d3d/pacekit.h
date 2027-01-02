/* Which of Windows' readings of the display's refresh rate to pace frames by. With G-Sync or FreeSync the display follows
 * the game, and the readings wander (a 240 Hz display reads 180 to 230 at 60 fps): following them moved frames to the
 * wrong rhythm every half second. */
#ifndef REJET_PACEKIT_H
#define REJET_PACEKIT_H

typedef struct PaceReadings {
    double last; /* the reading before, Hz */
    int same;    /* readings in a row that agreed with the one before */
} PaceReadings;

/* Nonzero if the reading (Hz) is the display's own rate: its mode's (0 = not known), or one that has stayed put. */
int pace_reading(PaceReadings *p, double hz, double mode_hz);

/* Refreshes a frame is shown for at 60 fps, or 0 if the rate isn't a whole multiple of 60. */
int pace_refreshes(double hz);

/* 1 if the display can show two pictures a frame: 120 Hz (119, as some modes round 119.88 down) or more. */
int pace_doubles(double hz);

#endif
