/* The echo of an area (dsound.c), kept free of the game so it can be tested. On the Xbox the game hands DirectSound the
 * I3DL2 settings of the place the player is in (SetI3DL2Listener) and the sound chip adds the echo to every 3D sound;
 * ReJet does the same in its mixer. How strong, how long and how dull the echo is follow the game's numbers. The
 * echo's own pattern is ReJet's: first reflections from a few taps, then a network of eight delay lines. */
#pragma once

#define REVERB_RATE 48000
#define REVERB_OFF (-10000) /* millibels: silent */

/* The Xbox's DSI3DL2LISTENER, in its order. Levels in millibels, times in seconds. */
typedef struct ReverbEnv {
    int room, room_hf; /* the whole echo's level, and its extra cut at hf_ref */
    float room_rolloff;
    float decay, decay_hf_ratio; /* time to fall 60 dB, and how much of that the high notes get */
    int reflections;
    float reflections_delay;
    int reverb;
    float reverb_delay;       /* after the first reflections */
    float diffusion, density; /* percent */
    float hf_ref;             /* Hz */
} ReverbEnv;

#define REVERB_LINES 8
#define REVERB_TAPS 6
#define REVERB_ALLPASS 4
#define REVERB_LINE_MAX 4096    /* samples; a power of two, like the next two */
#define REVERB_ALLPASS_MAX 1024
#define REVERB_PRE_MAX 32768

typedef struct Reverb {
    ReverbEnv env, next; /* what is heard, and what it changes to once it has faded out */
    int on, changing;
    float level; /* the fade between two places, 0 to 1 */
    unsigned pos, quiet, tail; /* `quiet`: samples since a sound came in; the echo is over at `tail` */
    float pre_a, pre_y; /* the cut of room_hf */
    float early_gain, late_gain, diffuse;
    unsigned tap[2][REVERB_TAPS], late_delay;
    unsigned len[REVERB_LINES];
    float line_gain[REVERB_LINES], line_a[REVERB_LINES], line_y[REVERB_LINES];
    float pre[REVERB_PRE_MAX];
    float allpass[REVERB_ALLPASS][REVERB_ALLPASS_MAX];
    float line[REVERB_LINES][REVERB_LINE_MAX];
} Reverb;

/* Whether these settings make any sound. */
int reverb_audible(const ReverbEnv *env);
/* The place has changed (the same settings again do nothing). */
void reverb_set(Reverb *r, const ReverbEnv *env);
/* Adds the echo of `in` (mono) to `out` (stereo). */
void reverb_mix(Reverb *r, const float *in, float *out, unsigned frames);
