#include <math.h>

#include "camkit.h"

#define PI_F 3.14159265f

static float wrap(float a)
{
    while (a > PI_F)
        a -= 2 * PI_F;
    while (a < -PI_F)
        a += 2 * PI_F;
    return a;
}

float camkit_step(CamOrbit *o, float stick_x, float stick_y, float rate)
{
    if (stick_x == 0 && stick_y == 0) {
        if (o->idle < CAMKIT_RECENTRE_FRAMES)
            o->idle++;
        return 0;
    }
    o->idle = 0;
    o->swinging = 0; /* the player moved it: the next recentre is a new swing */
    o->pitch += stick_y * rate;
    return stick_x * rate;
}

int camkit_recentre_lock(CamOrbit *o, float off)
{
    float a = off < 0 ? -off : off;
    if (a < CAMKIT_SWING_DONE) {
        o->swinging = 0;
        return 0;
    }
    if (o->swinging || a < CAMKIT_SWING_START)
        return 0;
    o->swinging = 1;
    return 1;
}

float camkit_angle(const float eye[3], const float centre[3])
{
    return atan2f(eye[0] - centre[0], eye[2] - centre[2]);
}

static void place(float eye[3], const float centre[3], float angle)
{
    float dx = eye[0] - centre[0], dz = eye[2] - centre[2], h = sqrtf(dx * dx + dz * dz);
    eye[0] = centre[0] + sinf(angle) * h;
    eye[2] = centre[2] + cosf(angle) * h;
}

void camkit_turn(float eye[3], const float centre[3], float angle)
{
    /* the view looks from the eye toward the centre: turning it right moves the eye round to the left */
    place(eye, centre, camkit_angle(eye, centre) + angle);
}

void camkit_toward(float eye[3], const float centre[3], float want, float share)
{
    float have = camkit_angle(eye, centre);
    place(eye, centre, have + wrap(want - have) * share);
}

void camkit_tilt(CamOrbit *o, const float eye[3], const float target[3], float out[3])
{
    float dx = eye[0] - target[0], dy = eye[1] - target[1], dz = eye[2] - target[2];
    float r = sqrtf(dx * dx + dy * dy + dz * dz), h = sqrtf(dx * dx + dz * dz), base, elev;
    if (r < 1e-4f || h < 1e-4f) { /* nothing to tilt round */
        out[0] = eye[0], out[1] = eye[1], out[2] = eye[2];
        return;
    }
    base = atan2f(dy, h);
    if (base + o->pitch > CAMKIT_PITCH_MAX)
        o->pitch = CAMKIT_PITCH_MAX - base;
    if (base + o->pitch < CAMKIT_PITCH_MIN)
        o->pitch = CAMKIT_PITCH_MIN - base;
    elev = base + o->pitch;
    out[0] = target[0] + dx / h * r * cosf(elev);
    out[1] = target[1] + r * sinf(elev);
    out[2] = target[2] + dz / h * r * cosf(elev);
}
