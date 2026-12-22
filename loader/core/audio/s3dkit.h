/* 3D sound (dsound.c), kept free of the game so it can be tested: how loud a positioned sound is in each ear. The
 * Xbox's APU did this for the game; ReJet's mixer is stereo, so a source gets a distance gain and a left/right pan.
 * Coordinates are the game's, as it hands them to DirectSound (listener orientation from SetOrientation). */
#pragma once

#define S3D_MODE_NORMAL 0       /* the position is in the world */
#define S3D_MODE_HEADRELATIVE 1 /* the position is relative to the listener */
#define S3D_MODE_DISABLE 2      /* no 3D: played as it is */

#define S3D_PAN_WIDTH 0.75f /* how far to one side a sound fully to that side goes (1 = one ear only) */

typedef struct S3dListener {
    float pos[3];
    float front[3], top[3]; /* orientation; need not be unit length */
    float rolloff;          /* the listener's rolloff factor (1 = real world) */
} S3dListener;

typedef struct S3dSource {
    float pos[3];
    float min_dist, max_dist; /* full volume within min_dist; a fixed level from max_dist on */
    float rolloff;            /* the buffer's own rolloff factor (an Xbox addition), times the listener's */
    int mode;                 /* S3D_MODE_* */
} S3dSource;

void s3d_listener_default(S3dListener *l);
void s3d_source_default(S3dSource *s);

/* The distance gain alone, as the Xbox's DirectSound library works it out (0x1A1D4B, read 2026-12-16): full volume
 * within min_dist; past it the attenuation is -20 dB * log10(v), none while v < 1, with v = rolloff * d / min_dist
 * short of max_dist and v = 1 + rolloff * (max_dist / min_dist - 1) from it on. At rolloff 1 that is the usual
 * inverse-distance law (twice as far as min_dist is half as loud); the game's listener rolloff of 0.2 keeps a sound at
 * full volume out to five times its min_dist. */
float s3d_distance_gain(float dist, float min_dist, float max_dist, float rolloff);

/* The multipliers for the left and right outputs: the distance gain, spread by the pan with equal power (centre is
 * 1, 1, so a source in front sounds as it did before 3D sound). */
void s3d_gains(const S3dListener *l, const S3dSource *s, float out[2]);
