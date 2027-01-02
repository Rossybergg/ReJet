/* The echo of an area (reverbkit.h). */
#include <math.h>
#include <string.h>

#include "reverbkit.h"

#define FADE (1.0f / (0.03f * REVERB_RATE)) /* out of one place's echo and into the next one's */

static const unsigned LINE_LEN[REVERB_LINES] = {1433, 1601, 1867, 2053, 2251, 2399, 2617, 2797};
static const unsigned ALLPASS_LEN[REVERB_ALLPASS] = {113, 241, 337, 521};
/* Where the first reflections fall between the first one and the start of the later echo, and how loud each is. */
static const float TAP_AT[2][REVERB_TAPS] = {{0.0f, 0.19f, 0.37f, 0.52f, 0.74f, 0.93f},
                                             {0.07f, 0.23f, 0.31f, 0.59f, 0.68f, 1.0f}};
static const float TAP_GAIN[REVERB_TAPS] = {1.0f, -0.83f, 0.71f, 0.62f, -0.54f, 0.47f};

static float clampf(float v, float lo, float hi)
{
    return v >= lo ? (v <= hi ? v : hi) : lo; /* NaN: lo */
}

static float gain_of(int mb)
{
    return mb <= REVERB_OFF ? 0.0f : powf(10.0f, (float)mb / 2000.0f);
}

/* The one-pole low-pass y = x + a (y - x) whose gain at `hz` is `g` (1 at 0 Hz). */
static float lowpass(float g, float hz)
{
    float c = cosf(6.2831853f * hz / REVERB_RATE), g2;
    if (g >= 0.999f)
        return 0.0f;
    g = g < 0.01f ? 0.01f : g;
    g2 = g * g;
    /* (1 - a)^2 = g^2 (1 - 2 a c + a^2); past what one pole can do, as dull as it goes */
    {
        float b = 1.0f - g2 * c, d = b * b - (1.0f - g2) * (1.0f - g2);
        return clampf((b - sqrtf(d > 0.0f ? d : 0.0f)) / (1.0f - g2), 0.0f, 0.98f);
    }
}

int reverb_audible(const ReverbEnv *env)
{
    return env->room > REVERB_OFF && (env->reflections > REVERB_OFF || env->reverb > REVERB_OFF);
}

static void start(Reverb *r, const ReverbEnv *env)
{
    float decay = clampf(env->decay, 0.1f, 20.0f), hf = clampf(env->decay_hf_ratio, 0.1f, 2.0f);
    float hz = clampf(env->hf_ref, 20.0f, 20000.0f), first = clampf(env->reflections_delay, 0.0f, 0.3f);
    float later = clampf(env->reverb_delay, 0.0f, 0.1f), spread = later > 0.005f ? later : 0.005f;
    float room = gain_of(env->room > 0 ? 0 : env->room), scale = 0.5f + clampf(env->density, 0.0f, 100.0f) / 200.0f;
    float energy = 0.0f, kept = 0.0f;
    memset(r, 0, sizeof *r);
    r->env = *env;
    if (!reverb_audible(env))
        return;
    r->on = 1;
    r->level = 1.0f;
    r->pre_a = lowpass(gain_of(env->room_hf), hz);
    r->diffuse = 0.7f * clampf(env->diffusion, 0.0f, 100.0f) / 100.0f;
    for (unsigned k = 0; k < REVERB_TAPS; k++) {
        energy += TAP_GAIN[k] * TAP_GAIN[k];
        for (unsigned side = 0; side < 2; side++)
            r->tap[side][k] = (unsigned)((first + spread * TAP_AT[side][k]) * REVERB_RATE);
    }
    for (unsigned i = 0; i < REVERB_LINES; i++) {
        float g, t;
        r->len[i] = (unsigned)((float)LINE_LEN[i] * scale);
        t = (float)r->len[i] / REVERB_RATE;
        g = powf(10.0f, -3.0f * t / decay);
        r->line_gain[i] = g;
        r->line_a[i] = lowpass(powf(10.0f, -3.0f * t / (decay * hf)) / g, hz);
        kept += g * g / REVERB_LINES;
    }
    /* A sound is first heard from the lines once it has been through one, so that much less delay before them. */
    r->late_delay = (unsigned)((first + later) * REVERB_RATE);
    r->late_delay = r->late_delay > r->len[0] ? r->late_delay - r->len[0] : 0;
    /* Each level is the whole power of its part of the echo, shared by the two sides. Out of the lines comes
     * kept / (1 - kept) of the power that goes in. */
    r->early_gain = room * gain_of(env->reflections) / sqrtf(2.0f * energy);
    r->late_gain = room * gain_of(env->reverb) * sqrtf((1.0f - kept) / (2.0f * kept));
    r->tail = (unsigned)((first + later + 0.2f + 1.5f * decay) * REVERB_RATE);
    r->quiet = r->tail;
}

void reverb_set(Reverb *r, const ReverbEnv *env)
{
    if (!memcmp(r->changing ? &r->next : &r->env, env, sizeof *env))
        return;
    if (!r->on || r->quiet >= r->tail) { /* nothing ringing */
        start(r, env);
        return;
    }
    r->next = *env;
    r->changing = 1;
}

/* Not heard, and slow to work with once it gets too small. */
static float settle(float v)
{
    return fabsf(v) < 1e-12f ? 0.0f : v;
}

void reverb_mix(Reverb *r, const float *in, float *out, unsigned frames)
{
    for (unsigned n = 0; n < frames; n++) {
        float x = in[n], left = 0.0f, right = 0.0f, late = 0.0f, sum = 0.0f, s[REVERB_LINES];
        unsigned p;
        if (r->changing) {
            r->level -= FADE;
            if (r->level <= 0.0f || !r->on) {
                ReverbEnv env = r->next;
                start(r, &env);
                r->level = 0.0f;
            }
        }
        else if (r->level < 1.0f)
            r->level = r->level + FADE < 1.0f ? r->level + FADE : 1.0f;
        if (!r->on)
            continue;
        if (x != 0.0f)
            r->quiet = 0;
        else if (r->quiet >= r->tail)
            continue;
        else
            r->quiet++;
        p = r->pos++;
        r->pre_y = settle(x + r->pre_a * (r->pre_y - x));
        r->pre[p % REVERB_PRE_MAX] = r->pre_y;
        for (unsigned k = 0; k < REVERB_TAPS; k++) {
            left += TAP_GAIN[k] * r->pre[(p - r->tap[0][k]) % REVERB_PRE_MAX];
            right += TAP_GAIN[k] * r->pre[(p - r->tap[1][k]) % REVERB_PRE_MAX];
        }
        late = r->pre[(p - r->late_delay) % REVERB_PRE_MAX];
        for (unsigned k = 0; k < REVERB_ALLPASS; k++) { /* smears it, by the diffusion asked for */
            float *a = r->allpass[k], d = a[(p - ALLPASS_LEN[k]) % REVERB_ALLPASS_MAX];
            float v = settle(late + r->diffuse * d);
            a[p % REVERB_ALLPASS_MAX] = v;
            late = d - r->diffuse * v;
        }
        for (unsigned i = 0; i < REVERB_LINES; i++) {
            float d = r->line[i][(p - r->len[i]) % REVERB_LINE_MAX];
            r->line_y[i] = settle(d + r->line_a[i] * (r->line_y[i] - d));
            s[i] = r->line_gain[i] * r->line_y[i];
            sum += s[i];
        }
        sum *= 2.0f / REVERB_LINES;
        late *= 0.35355339f; /* 1 / sqrt(REVERB_LINES) */
        left *= r->early_gain;
        right *= r->early_gain;
        for (unsigned i = 0; i < REVERB_LINES; i++) {
            r->line[i][p % REVERB_LINE_MAX] = (i & 4 ? -late : late) + s[i] - sum;
            left += r->late_gain * (i & 1 ? -s[i] : s[i]);
            right += r->late_gain * (i & 2 ? -s[i] : s[i]);
        }
        out[2 * n] += r->level * left;
        out[2 * n + 1] += r->level * right;
    }
}
