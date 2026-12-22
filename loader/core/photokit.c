/* Photo mode's free camera (photokit.h). */
#include "photokit.h"

#include <math.h>

void photokit_begin(PhotoCam *c, const float eye[3], const float target[3])
{
    float dx = target[0] - eye[0], dy = target[1] - eye[1], dz = target[2] - eye[2];
    float flat = sqrtf(dx * dx + dz * dz);
    c->eye[0] = eye[0], c->eye[1] = eye[1], c->eye[2] = eye[2];
    c->heading = flat > 1e-4f ? atan2f(dx, dz) : 0.0f;
    c->pitch = atan2f(dy, flat > 1e-4f ? flat : 1e-4f);
    if (c->pitch > PHOTO_PITCH_MAX)
        c->pitch = PHOTO_PITCH_MAX;
    if (c->pitch < -PHOTO_PITCH_MAX)
        c->pitch = -PHOTO_PITCH_MAX;
}

void photokit_step(PhotoCam *c, const PhotoInput *in, const float centre[3])
{
    const float pi = 3.14159265f;
    float speed = PHOTO_SPEED * (in->fast ? PHOTO_FAST : 1.0f), s, k;
    float off[3], d;
    c->heading += in->look_x * PHOTO_TURN;
    if (c->heading > pi)
        c->heading -= 2 * pi;
    if (c->heading < -pi)
        c->heading += 2 * pi;
    c->pitch += in->look_y * PHOTO_TURN;
    if (c->pitch > PHOTO_PITCH_MAX)
        c->pitch = PHOTO_PITCH_MAX;
    if (c->pitch < -PHOTO_PITCH_MAX)
        c->pitch = -PHOTO_PITCH_MAX;
    s = sinf(c->heading), k = cosf(c->heading);
    /* forward (s, 0, k); right (k, 0, -s) */
    c->eye[0] += (s * in->move_y + k * in->move_x) * speed;
    c->eye[2] += (k * in->move_y - s * in->move_x) * speed;
    c->eye[1] += in->rise * speed;
    for (int i = 0; i < 3; i++)
        off[i] = c->eye[i] - centre[i];
    d = sqrtf(off[0] * off[0] + off[1] * off[1] + off[2] * off[2]);
    if (d > PHOTO_RANGE) /* back onto the edge of the range */
        for (int i = 0; i < 3; i++)
            c->eye[i] = centre[i] + off[i] * (PHOTO_RANGE / d);
}

void photokit_target(const PhotoCam *c, float out[3])
{
    float flat = cosf(c->pitch) * PHOTO_LOOK_AHEAD;
    out[0] = c->eye[0] + sinf(c->heading) * flat;
    out[1] = c->eye[1] + sinf(c->pitch) * PHOTO_LOOK_AHEAD;
    out[2] = c->eye[2] + cosf(c->heading) * flat;
}

float photokit_stick(short raw, short dead)
{
    float v = raw < 0 ? (float)raw / 32768.0f : (float)raw / 32767.0f, dz = (float)dead / 32767.0f;
    if (v > dz)
        return (v - dz) / (1.0f - dz);
    if (v < -dz)
        return (v + dz) / (1.0f - dz);
    return 0.0f;
}
