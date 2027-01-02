/* The echo of an area (loader/core/audio/reverbkit.c). */
#include <math.h>
#include <string.h>

#include "audio/reverbkit.h"
#include "test.h"

/* What the game sets at the bottom of the sewers, and in 99th Street (none), as recorded on 2027-01-02. */
static const ReverbEnv SEWER = {-1000, -1000, 0.0f, 2.81f, 0.14f, 429, 0.014f, 648, 0.021f, 80.0f, 60.0f, 5000.0f};
static const ReverbEnv NONE = {-10000, -10000, 0.0f, 1.0f, 1.0f, -10000, 0.0f, -10000, 0.0f, 0.0f, 0.0f, 5000.0f};

#define SECONDS 6
static Reverb r;
static float in[REVERB_RATE * SECONDS], out[REVERB_RATE * SECONDS * 2];

static void click(const ReverbEnv *env)
{
    memset(&r, 0, sizeof r);
    memset(in, 0, sizeof in);
    memset(out, 0, sizeof out);
    in[0] = 1.0f;
    reverb_set(&r, env);
    reverb_mix(&r, in, out, REVERB_RATE * SECONDS);
}

/* The power of both sides from `from` to `to` seconds. */
static double power(double from, double to)
{
    double sum = 0;
    for (unsigned i = (unsigned)(from * REVERB_RATE) * 2; i < (unsigned)(to * REVERB_RATE) * 2; i++)
        sum += (double)out[i] * out[i];
    return sum;
}

void test_reverbkit(void)
{
    ReverbEnv e = SEWER;
    double a;
    CHECK(sizeof(ReverbEnv) == 48); /* the Xbox's structure, read as it is */
    CHECK(reverb_audible(&SEWER));
    CHECK(!reverb_audible(&NONE));

    click(&NONE);
    CHECK(power(0, SECONDS) == 0.0);

    /* Nothing before the first reflection; then it dies away and stops */
    click(&SEWER);
    CHECK(power(0, 0.0139) == 0.0);
    CHECK(power(0.014, 0.1) > 0.0);
    CHECK(power(0.5, 1.0) > power(1.0, 1.5));
    CHECK(power(5.5, 6.0) == 0.0);

    /* Without the cuts to the high notes the levels are the game's: each part's power is its gain squared */
    e.room_hf = 0;
    e.decay_hf_ratio = 1.0f;
    e.reverb = REVERB_OFF;
    click(&e);
    CHECK_NEAR(10 * log10(power(0, SECONDS)), (-1000 + 429) / 100.0, 0.5);
    e.reverb = 648;
    e.reflections = REVERB_OFF;
    click(&e);
    CHECK_NEAR(10 * log10(power(0, SECONDS)), (-1000 + 648) / 100.0, 1.0);
    /* ... and it falls 60 dB in the time the game asks for */
    a = 10 * log10(power(0.3, 0.5) / power(1.3, 1.5));
    CHECK_NEAR(a, 60.0 / 2.81, 1.5);
    CHECK_NEAR(10 * log10(power(0, SECONDS) / 2), 10 * log10(power(0, SECONDS)) - 3.0, 0.1);

    /* Leaving: the echo fades out quickly, without a jump, and stays out */
    memset(&r, 0, sizeof r);
    memset(out, 0, sizeof out);
    for (unsigned i = 0; i < REVERB_RATE; i++)
        in[i] = sinf((float)i * 0.03f);
    reverb_set(&r, &SEWER);
    reverb_mix(&r, in, out, REVERB_RATE);
    CHECK(power(0.5, 1.0) > 0.0);
    reverb_set(&r, &NONE);
    memset(out, 0, sizeof out);
    reverb_mix(&r, in, out, REVERB_RATE);
    CHECK(power(0, 0.02) > 0.0);
    CHECK(power(0.04, 1.0) == 0.0);

    /* Nonsense from outside neither runs off nor blows up */
    e = SEWER;
    e.decay = e.hf_ref = e.reverb_delay = e.density = e.diffusion = NAN;
    e.reflections_delay = 1e30f;
    e.room = 30000;
    click(&e);
    CHECK(power(0, SECONDS) < 100.0);
}
