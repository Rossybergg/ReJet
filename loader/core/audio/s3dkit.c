/* 3D sound's maths (s3dkit.h). */
#include <math.h>
#include <string.h>

#include "s3dkit.h"

void s3d_listener_default(S3dListener *l)
{
    memset(l, 0, sizeof *l);
    l->front[2] = 1.0f;
    l->top[1] = 1.0f;
    l->rolloff = 1.0f;
}

void s3d_source_default(S3dSource *s)
{
    memset(s, 0, sizeof *s);
    s->min_dist = 1.0f;
    s->max_dist = 1e9f;
    s->rolloff = 1.0f;
    s->mode = S3D_MODE_NORMAL;
}

float s3d_distance_gain(float dist, float min_dist, float max_dist, float rolloff)
{
    float v;
    if (!(min_dist > 0.0f)) /* also catches NaN */
        min_dist = 1.0f;
    if (!(dist > min_dist) || !(rolloff > 0.0f))
        return 1.0f;
    v = dist < max_dist ? rolloff * dist / min_dist : 1.0f + rolloff * (max_dist / min_dist - 1.0f);
    return v > 1.0f ? 1.0f / v : 1.0f; /* -2000 mB * log10(v) as a gain */
}

static float dot(const float a[3], const float b[3])
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

void s3d_gains(const S3dListener *l, const S3dSource *s, float out[2])
{
    float rel[3], right[3], dist, pan = 0.0f, gain;
    out[0] = out[1] = 1.0f;
    if (s->mode == S3D_MODE_DISABLE)
        return;
    /* Head relative: the position is already an offset from the listener. The Xbox's library (0x1A1BAF) still
     * measures its side against the listener's orientation (0x1A1C00), so both modes share what follows. */
    for (int i = 0; i < 3; i++)
        rel[i] = s->mode == S3D_MODE_HEADRELATIVE ? s->pos[i] : s->pos[i] - l->pos[i];
    /* DirectSound's left-handed frame: right = top x front (x right for y up, z ahead; 0x1A1ADF) */
    right[0] = l->top[1] * l->front[2] - l->top[2] * l->front[1];
    right[1] = l->top[2] * l->front[0] - l->top[0] * l->front[2];
    right[2] = l->top[0] * l->front[1] - l->top[1] * l->front[0];
    dist = sqrtf(dot(rel, rel));
    if (!(dist < 1e30f)) /* infinite or NaN: nothing sensible to play */
        return;
    gain = s3d_distance_gain(dist, s->min_dist, s->max_dist, s->rolloff * l->rolloff);
    {
        float rl = sqrtf(dot(right, right));
        if (dist > 1e-6f && rl > 1e-6f)
            pan = dot(rel, right) / (dist * rl);
    }
    pan *= S3D_PAN_WIDTH;
    out[0] = gain * sqrtf(1.0f - pan);
    out[1] = gain * sqrtf(1.0f + pan);
}
