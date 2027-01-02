/* Xbox DirectSound (MCPX APU, XDK 4134) -> host: a software mixer played through XAudio2.
 *
 * Built from ReWhacked's mixer (XDK 4831). JSRF uses DirectSound buffers only (no streams or
 * file media objects): the engine's sound object (0x168F80..0x173xxx) plays its effects, and
 * CRI ADX (0x141E50) decodes music and voices itself into looping 16-bit PCM ring buffers that
 * it refills through Lock/Unlock while reading GetCurrentPosition. Every DSOUND function the
 * engine or ADX calls is patched (config/dsound_abi.csv gives each one's argument bytes).
 *
 * Every buffer is a voice of one mixer thread that renders 48 kHz stereo in 10 ms chunks into
 * a single XAudio2 voice; play cursors follow the mixer, so the game's view of time matches
 * what is heard. Formats: PCM (8/16-bit) and Xbox ADPCM (tag 0x69: IMA ADPCM, 36-byte blocks
 * per channel, 64 samples per block, matching vgmstream). Volume is in millibels less the
 * voice's headroom (default 6 dB).
 *
 * XDK 4134 differs from 4831 here: speaker routing is a mix-bin *mask* (DSBUFFERDESC field 4
 * and SetMixBins(DWORD)), not 4831's DSMIXBINS pointer, and buffers have SetLoopRegion. 3D
 * positioning is modelled as distance and a left/right pan (s3dkit.c; REJET_NO3D=1 turns it
 * off), and the echo of the place the player is in on those same sounds (reverbkit.c;
 * REJET_NOREVERB=1); cones, Doppler, the rest of the effects DSP, envelopes, filters and LFOs
 * are accepted and not modelled yet. Master volume and mute-in-background come from the settings;
 * REJET_VOLUME=<percent> overrides the volume, REJET_NOAUDIO=1 mixes without output,
 * REJET_AUDIODUMP=1 records the final mix to mix.wav. */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <intrin.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <xaudio2.h>

#include "env.h"
#include "hle.h"
#include "kernel.h"
#include "dsound.h"
#include "radio.h"
#include "songkit.h"
#include "photo.h"
#include "settings.h"
#include "audio/reverbkit.h"
#include "audio/s3dkit.h"
#include "ui/menu.h"
#include "xboxkrnl_impl.h"
#include "xdk_addrs.gen.h"

#include "disc.h"

#define DSBSTATUS_PLAYING 0x00000001
#define DSBSTATUS_LOOPING 0x00000004
#define DSBPLAY_LOOPING   0x00000001
#define DSBCAPS_CTRL3D    0x00000010 /* the game's 3D buffers are created with flags 00040110, others 00040000 */
#define WAVE_FORMAT_XBOX_ADPCM 0x0069

#define OUT_RATE 48000
#define CHUNK 480 /* frames per mix (10 ms) */
#define QUEUED 3  /* chunks queued in XAudio2 */

typedef struct XWAVEFORMATEX {
    WORD wFormatTag;
    WORD nChannels;
    DWORD nSamplesPerSec;
    DWORD nAvgBytesPerSec;
    WORD nBlockAlign;
    WORD wBitsPerSample;
    WORD cbSize;
} XWAVEFORMATEX;

/* XDK 4134 DSBUFFERDESC (dwSize 0x18; ADX fills it at 0x141E50). */
typedef struct XDSBUFFERDESC {
    DWORD dwSize;
    DWORD dwFlags;
    DWORD dwBufferBytes;
    XWAVEFORMATEX *lpwfxFormat;
    DWORD dwMixBinMask; /* 0 = default routing */
    DWORD dwInputMixBin;
} XDSBUFFERDESC;

/* Mix-bin mask bits (speaker bins; higher bits feed effects and are not modelled). */
#define MIXBIN_FRONT_LEFT  0x00000001
#define MIXBIN_FRONT_RIGHT 0x00000002
#define MIXBIN_CENTER      0x00000004
#define MIXBIN_LFE         0x00000008
#define MIXBIN_BACK_LEFT   0x00000010
#define MIXBIN_BACK_RIGHT  0x00000020

/* ------------------------------------------------------------------ sample formats */

typedef struct Format {
    WORD tag, channels, align, bits;
    DWORD rate;
} Format;

static void format_from(Format *f, const XWAVEFORMATEX *w)
{
    if (!w) { /* no format: 48 kHz stereo 16-bit */
        f->tag = 1;
        f->channels = 2;
        f->rate = OUT_RATE;
        f->bits = 16;
        f->align = 4;
        return;
    }
    f->tag = w->wFormatTag;
    f->channels = w->nChannels ? w->nChannels : 1;
    f->rate = w->nSamplesPerSec ? w->nSamplesPerSec : OUT_RATE;
    f->bits = w->wBitsPerSample ? w->wBitsPerSample : 16;
    f->align = w->nBlockAlign ? w->nBlockAlign
                              : (WORD)(f->tag == WAVE_FORMAT_XBOX_ADPCM ? 36 * f->channels
                                                                        : f->channels * f->bits / 8);
}

static int is_adpcm(const Format *f)
{
    return f->tag == WAVE_FORMAT_XBOX_ADPCM;
}

/* Whole frames in `bytes` of data. */
static DWORD frames_in(const Format *f, DWORD bytes)
{
    return is_adpcm(f) ? bytes / f->align * 64 : bytes / f->align;
}

static DWORD frames_to_bytes(const Format *f, DWORD frames)
{
    return is_adpcm(f) ? frames / 64 * f->align : frames * f->align;
}

static const int IMA_STEP[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
    107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
    876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871,
    5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623,
    27086, 29794, 32767};
static const int IMA_INDEX[16] = {-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8};

/* Decode one Xbox ADPCM block (all channels) into out[64 * channels], interleaved. */
static void adpcm_block(const BYTE *blk, unsigned channels, short *out)
{
    for (unsigned c = 0; c < channels; c++) {
        int pred = (short)(blk[c * 4] | (blk[c * 4 + 1] << 8));
        int index = blk[c * 4 + 2];
        if (index > 88)
            index = 88;
        /* As vgmstream decodes it: the header sample is output first, then the first 63 of
         * the block's 64 nibbles (the last nibble only feeds the next block's header). */
        out[c] = (short)pred;
        for (unsigned g = 0; g < 8; g++) {
            const BYTE *w = blk + 4 * channels + (g * channels + c) * 4;
            for (unsigned n = 0; n < 8 && g * 8 + n < 63; n++) {
                int nib = (w[n >> 1] >> ((n & 1) * 4)) & 15, step = IMA_STEP[index];
                int diff = step >> 3;
                if (nib & 4)
                    diff += step;
                if (nib & 2)
                    diff += step >> 1;
                if (nib & 1)
                    diff += step >> 2;
                pred += (nib & 8) ? -diff : diff;
                if (pred > 32767)
                    pred = 32767;
                if (pred < -32768)
                    pred = -32768;
                index += IMA_INDEX[nib];
                if (index < 0)
                    index = 0;
                if (index > 88)
                    index = 88;
                out[(g * 8 + n + 1) * channels + c] = (short)pred;
            }
        }
    }
}

/* ------------------------------------------------------------------ voices */

typedef struct Voice {
    Format fmt;
    DWORD frequency;  /* playback rate (SetFrequency) */
    LONG volume;      /* millibels */
    DWORD headroom;   /* millibels of attenuation (Xbox default 600 = -6 dB) */
    DWORD mask;       /* mix-bin mask */
    float gain[2][2]; /* [source channel][L, R] from the mix bins */
    int clip_logged;  /* diagnostics: logged once when this voice alone exceeds full scale */
    /* ADPCM decode cache */
    const BYTE *cache_src;
    short cache[64 * 8];
} Voice;

static float mb_to_amp(LONG mb)
{
    if (mb <= -10000)
        return 0.0f;
    return (float)pow(10.0, (double)mb / 2000.0);
}

/* Master volume: REJET_VOLUME=<percent>, or the settings (default 100), read every time so the
 * ReJet menu changes it live; lowered while the menu is open. */
#define MENU_DIM 0.35f /* the game, while the ReJet menu is open */

static float master_volume(void)
{
    static float env_m = -2.0f;
    float m;
    if (env_m == -2.0f) {
        long percent = env_long("REJET_VOLUME", -1);
        env_m = percent >= 0 ? (float)percent / 100.0f : -1.0f;
    }
    m = env_m >= 0.0f ? env_m : (float)g_settings.volume / 100.0f;
    if (menu_is_open())
        m *= MENU_DIM;
    return m < 0.0f ? 0.0f : m;
}

static float voice_amp(const Voice *v)
{
    return mb_to_amp(v->volume - (LONG)v->headroom) * master_volume();
}

/* Speaker bins -> stereo. Mono: every bin in the mask carries the channel. Stereo: the mask's
 * speaker bits are taken in order, channel 0, 1, 0, 1, ... (verify against the game's masks; the
 * log lists each mask once). Folded with the loudest bin per side, not the sum (ReWhacked: the
 * sum of front, back and centre clipped); back and centre at -3 dB. */
static void voice_set_mixmask(Voice *v, DWORD mask)
{
    static const DWORD bins[6] = {MIXBIN_FRONT_LEFT, MIXBIN_FRONT_RIGHT, MIXBIN_CENTER, MIXBIN_LFE, MIXBIN_BACK_LEFT,
                                  MIXBIN_BACK_RIGHT};
    static const float to_l[6] = {1.0f, 0.0f, 0.7071f, 0.0f, 0.7071f, 0.0f};
    static const float to_r[6] = {0.0f, 1.0f, 0.7071f, 0.0f, 0.0f, 0.7071f};
    unsigned k = 0;
    v->mask = mask;
    memset(v->gain, 0, sizeof v->gain);
    if (!(mask & 0x3F)) { /* default routing */
        if (v->fmt.channels == 1) {
            v->gain[0][0] = v->gain[0][1] = 0.7071f;
        }
        else {
            v->gain[0][0] = 1.0f;
            v->gain[1][1] = 1.0f;
        }
        return;
    }
    for (unsigned i = 0; i < 6; i++) {
        unsigned ch;
        if (!(mask & bins[i]))
            continue;
        ch = v->fmt.channels == 1 ? 0 : k++ % 2;
        v->gain[ch][0] = max(v->gain[ch][0], to_l[i]);
        v->gain[ch][1] = max(v->gain[ch][1], to_r[i]);
    }
    {
        static DWORD seen[32];
        static unsigned nseen;
        unsigned i;
        for (i = 0; i < nseen && seen[i] != mask; i++)
            ;
        if (i == nseen && nseen < 32) {
            seen[nseen++] = mask;
            log_printf("dsound: mix-bin mask %08lX (%u ch) -> gains %.2f %.2f / %.2f %.2f\n", mask, v->fmt.channels,
                       v->gain[0][0], v->gain[0][1], v->gain[1][0], v->gain[1][1]);
        }
    }
}

static void voice_init(Voice *v, const XWAVEFORMATEX *w, DWORD mask)
{
    memset(v, 0, sizeof *v);
    format_from(&v->fmt, w);
    v->frequency = v->fmt.rate;
    {
        static DWORD seen[32];
        static unsigned nseen;
        DWORD key = (DWORD)v->fmt.tag << 24 ^ (DWORD)v->fmt.channels << 20 ^ v->fmt.rate ^ (DWORD)v->fmt.bits << 16 ^
                    (DWORD)v->fmt.align << 8;
        unsigned i;
        for (i = 0; i < nseen && seen[i] != key; i++)
            ;
        if (i == nseen && nseen < 32) {
            seen[nseen++] = key;
            log_printf("dsound: format tag %04X, %u ch, %lu Hz, %u bits, align %u\n", v->fmt.tag, v->fmt.channels,
                       v->fmt.rate, v->fmt.bits, v->fmt.align);
        }
    }
    v->headroom = 600;
    voice_set_mixmask(v, mask);
}

/* Frame `f` of `data` as floats in out[0..1] (mono duplicated). */
static void voice_frame(Voice *v, const BYTE *data, DWORD f, float out[2])
{
    unsigned ch = v->fmt.channels > 2 ? 2 : v->fmt.channels;
    short s[2] = {0, 0};
    if (is_adpcm(&v->fmt)) {
        const BYTE *blk = data + (f / 64) * v->fmt.align;
        if (v->cache_src != blk) {
            adpcm_block(blk, v->fmt.channels > 8 ? 8 : v->fmt.channels, v->cache);
            v->cache_src = blk;
        }
        for (unsigned c = 0; c < ch; c++)
            s[c] = v->cache[(f % 64) * v->fmt.channels + c];
    }
    else if (v->fmt.bits == 8) {
        for (unsigned c = 0; c < ch; c++)
            s[c] = (short)((data[f * v->fmt.align + c] - 128) << 8);
    }
    else {
        for (unsigned c = 0; c < ch; c++)
            s[c] = *(const short *)(data + f * v->fmt.align + c * 2);
    }
    out[0] = s[0] / 32768.0f;
    out[1] = (ch > 1 ? s[1] : s[0]) / 32768.0f;
}

/* ------------------------------------------------------------------ objects */

typedef struct DsObject { /* IDirectSound: the engine and ADX only use it through the C wrappers */
    void *vtable;
    LONG refs;
} DsObject;

typedef struct Buffer {
    void *vtable;
    LONG refs;
    Voice v;
    BYTE *data;
    DWORD bytes;
    int playing, looping;
    int effect;                    /* one of the engine's sounds, not CRI ADX's music and voices */
    DWORD loop_start, loop_frames; /* SetLoopRegion, in frames (0 frames = the whole buffer) */
    double pos;                    /* frames */
    LONGLONG fed;                  /* when (g_mixed) the game last locked it to write, or started it */
    int can3d;                     /* created with DSBCAPS_CTRL3D: the only buffers the Xbox positions */
    int is3d;                      /* a 3D buffer the game has positioned (any 3D call) */
    S3dSource src;                 /* its 3D settings as the game last set them */
    float g3d[2];                  /* the 3D gains for the left and right outputs (1, 1 when not 3D) */
    void *player;                  /* the CRI ADX player it belongs to (dsound_adx_end) */
    char file[64];                 /* what that player last started */
    int song;                      /* ... which is one of the songs ReJet Radio stands in for */
    SoundKind kind;                /* which volume in the menu it follows */
    LONGLONG heard;                /* how much of it has been mixed, in output frames */
    float level;                   /* music: how much of it the last chunk ended on (0 while the radio stands in) */
} Buffer;

static volatile LONGLONG g_mixed; /* output frames mixed so far (the mix clock) */

static double mix_seconds(void)
{
    return (double)g_mixed / OUT_RATE;
}

#define MAX_VOICES 1024
static DsObject g_ds = {NULL, 1};
static Buffer g_ui; /* ReJet's own sound (dsound_play_ui), outside the game's buffers */
static const char *s3d_describe(Buffer *b, char *text, size_t size);
static CRITICAL_SECTION g_lock;
static Buffer *g_buffers[MAX_VOICES];
static unsigned g_buffer_count;

/* Log the first call of each accepted-but-not-modelled entry point. */
#define TODO_ONCE(name)                                                                        \
    do {                                                                                       \
        static LONG seen;                                                                      \
        if (!InterlockedExchange(&seen, 1))                                                    \
            log_printf("dsound: %s accepted, not modelled yet (first call from %08X)\n", name, \
                       (unsigned)(UINT_PTR)_ReturnAddress());                                  \
    } while (0)

/* ------------------------------------------------------------------ mixer */

/* Diagnostics: log a voice once if it alone exceeds full scale. */
static void check_clip(Voice *v, float l, float r)
{
    if (!v->clip_logged && (fabsf(l) > 1.0f || fabsf(r) > 1.0f)) {
        v->clip_logged = 1;
        log_printf("dsound: buffer clips (%.2f %.2f): tag %04X %u ch %lu Hz (plays at %lu) vol %ld headroom %lu "
                   "mask %08lX\n", l, r, v->fmt.tag, v->fmt.channels, v->fmt.rate, v->frequency, v->volume,
                   v->headroom, v->mask);
    }
}

/* `from` and `to` fade the buffer across these frames (1, 1: as it is). `echo` also gets a 3D buffer, in mono: the
 * Xbox's default outputs for those (0x1BA8A4) are 6 to 9 for the speakers and 10 for the echo, which hears it as loud as
 * its distance leaves it (0x1A372D) but from no side. */
/* How loud a buffer is: as the game set it, by the menu's volumes. */
static float buffer_amp(const Buffer *b)
{
    const int percent = b->kind == SOUND_MUSIC ? g_settings.music_volume
                      : b->kind == SOUND_EFFECT ? g_settings.effects_volume : 100;
    return voice_amp(&b->v) * (float)percent / 100.0f;
}

static void mix_buffer(Buffer *b, float *out, float *echo, unsigned frames, float from, float to)
{
    float send = echo && b->can3d ? sqrtf((b->g3d[0] * b->g3d[0] + b->g3d[1] * b->g3d[1]) / 2.0f) : 0.0f;
    DWORD total = b->data ? frames_in(&b->v.fmt, b->bytes) : 0;
    DWORD loop_start = 0, loop_end = total;
    double step = (double)b->v.frequency / OUT_RATE;
    float amp = buffer_amp(b);
    if (!total) {
        b->playing = 0;
        return;
    }
    if (b->looping && b->loop_frames && b->loop_start + b->loop_frames <= total) {
        loop_start = b->loop_start;
        loop_end = b->loop_start + b->loop_frames;
    }
    for (unsigned i = 0; i < frames; i++) {
        DWORD f0 = (DWORD)b->pos, f1 = f0 + 1;
        float a[2], c[2], t = (float)(b->pos - f0);
        if (f0 >= (b->looping ? loop_end : total)) {
            if (!b->looping) {
                b->playing = 0;
                b->pos = 0;
                return;
            }
            b->pos = loop_start + fmod(b->pos - loop_start, (double)(loop_end - loop_start));
            f0 = (DWORD)b->pos;
            f1 = f0 + 1;
        }
        if (f1 >= (b->looping ? loop_end : total))
            f1 = b->looping ? loop_start : f0;
        voice_frame(&b->v, b->data, f0, a);
        voice_frame(&b->v, b->data, f1, c);
        a[0] += (c[0] - a[0]) * t;
        a[1] += (c[1] - a[1]) * t;
        {
            float fade = from + (to - from) * (float)i / (float)frames;
            float l = amp * b->g3d[0] * (a[0] * b->v.gain[0][0] + a[1] * b->v.gain[1][0]);
            float r = amp * b->g3d[1] * (a[0] * b->v.gain[0][1] + a[1] * b->v.gain[1][1]);
            check_clip(&b->v, l, r);
            out[2 * i] += l * fade;
            out[2 * i + 1] += r * fade;
            if (send > 0.0f)
                echo[i] += amp * send * fade * 0.5f * (a[0] + a[1]);
        }
        b->pos += step;
    }
}

static Reverb g_reverb; /* under g_lock */

/* Render `frames` of output (48 kHz stereo 16-bit). */
static void mix_chunk(short *out, unsigned frames)
{
    static float acc[CHUNK * 2], echo[CHUNK];
    /* While the ReJet menu or photo mode holds the game still, nothing in it can stop a looping sound (a grind, a
     * spray can), so the effects wait where they are and carry on afterwards; the music plays on. One chunk's fade
     * each way, so there is no click. */
    static float effects = 1.0f;
    float effects_to = menu_is_open() || photo_active() ? 0.0f : 1.0f;
    static float radio = 0.0f; /* the player's own song: as loud as the game would have its own */
    float radio_to = 0.0f;
    int on_air = radio_on_air();
    memset(acc, 0, frames * 2 * sizeof acc[0]);
    memset(echo, 0, frames * sizeof echo[0]);
    EnterCriticalSection(&g_lock);
    for (unsigned i = 0; i < g_buffer_count; i++) {
        Buffer *b = g_buffers[i];
        if (!b->playing)
            continue;
        if (!b->effect) {
            /* A music buffer holds about 0.4 s: with nothing new in it for a second CRI ADX is stuck, and silence is
             * better than the same bit over and over. It still moves on, and is heard again once it's written to. */
            float heard = g_mixed - b->fed > OUT_RATE ? 0.0f : 1.0f;
            float to = on_air && b->song ? 0.0f : heard;
            if (on_air && b->song && heard * buffer_amp(b) > radio_to)
                radio_to = heard * buffer_amp(b);
            if (heard > 0.0f)
                b->heard += frames;
            mix_buffer(b, acc, NULL, frames, b->level, to);
            b->level = to;
        }
        else if (effects > 0.0f || effects_to > 0.0f)
            mix_buffer(b, acc, echo, frames, effects, effects_to);
    }
    reverb_mix(&g_reverb, echo, acc, frames);
    if (on_air && (radio > 0.0f || radio_to > 0.0f)) /* silent: it holds its place */
        radio_mix(acc, frames, radio, radio_to);
    radio = radio_to;
    if (g_ui.playing)
    { /* not dimmed with the game: the menu's own sounds are as loud as in the game's menus */
        float to = menu_is_open() ? 1.0f / MENU_DIM : 1.0f;
        mix_buffer(&g_ui, acc, NULL, frames, to, to);
    }
    effects = effects_to;
    LeaveCriticalSection(&g_lock);
    {
        /* Every 10 s: busiest moment's voice count and the peak level, for the log. */
        static unsigned chunks, most;
        static float peak;
        unsigned n = 0;
        EnterCriticalSection(&g_lock);
        for (unsigned i = 0; i < g_buffer_count; i++)
            n += g_buffers[i]->playing != 0;
        LeaveCriticalSection(&g_lock);
        if (n > most)
            most = n;
        for (unsigned i = 0; i < frames * 2; i++)
            if (fabsf(acc[i]) > peak)
                peak = fabsf(acc[i]);
        if (++chunks == 1000) {
            log_printf("dsound: last 10 s: up to %u buffers playing, peak %.2f\n", most, peak);
            chunks = most = 0;
            peak = 0;
        }
    }
    g_mixed += frames;
    if (g_settings.mute_in_background) { /* settings: silent while another program has the focus */
        DWORD pid = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &pid);
        if (pid != GetCurrentProcessId())
            memset(acc, 0, frames * 2 * sizeof acc[0]);
    }
    {
        /* Limiter (ReWhacked): when the mix would exceed the ceiling, turn the whole mix down at
         * once and recover over ~150 ms, instead of clipping. */
        static float gain = 1.0f;
        const float ceiling = 0.95f, release = 1.0f / (0.15f * OUT_RATE);
        for (unsigned i = 0; i < frames; i++) {
            float l = acc[2 * i], r = acc[2 * i + 1], m = max(fabsf(l), fabsf(r)), x;
            if (m * gain > ceiling)
                gain = ceiling / m;
            else if (gain < 1.0f)
                gain = min(1.0f, gain + release);
            x = l * gain * 32767.0f;
            out[2 * i] = (short)(x > 32767.0f ? 32767 : x < -32768.0f ? -32768 : (int)x);
            x = r * gain * 32767.0f;
            out[2 * i + 1] = (short)(x > 32767.0f ? 32767 : x < -32768.0f ? -32768 : (int)x);
        }
    }
    {
        /* REJET_AUDIODUMP=1: record the final mix to mix.wav (48 kHz stereo 16-bit; the header's
         * sizes are left at their maximum since the run may end abruptly). */
        static FILE *rec;
        static int checked;
        if (!checked) {
            checked = 1;
            if (env_flag("REJET_AUDIODUMP") &&
                (rec = fopen("mix.wav", "wb")) != NULL) {
                static const unsigned char hdr[44] = {'R', 'I', 'F', 'F', 0xFF, 0xFF, 0xFF, 0x7F, 'W', 'A', 'V', 'E',
                                                      'f', 'm', 't', ' ', 16, 0, 0, 0, 1, 0, 2, 0,
                                                      0x80, 0xBB, 0, 0, 0x00, 0xEE, 0x02, 0, 4, 0, 16, 0,
                                                      'd', 'a', 't', 'a', 0xDB, 0xFF, 0xFF, 0x7F};
                fwrite(hdr, 1, sizeof hdr, rec);
                log_printf("dsound: recording the mix to mix.wav\n");
            }
        }
        if (rec) {
            fwrite(out, 4, frames, rec);
            fflush(rec);
        }
    }
}

/* Host thread: renders chunks and keeps XAudio2 fed (or, without output, keeps time). */
static DWORD WINAPI mixer_thread(void *unused)
{
    static short ring[QUEUED + 1][CHUNK * 2];
    IXAudio2 *xa = NULL;
    IXAudio2MasteringVoice *master = NULL;
    IXAudio2SourceVoice *voice = NULL;
    unsigned slot = 0;
    (void)unused;

    if (!env_flag("REJET_NOAUDIO")) {
        WAVEFORMATEX wf = {WAVE_FORMAT_PCM, 2, OUT_RATE, OUT_RATE * 4, 4, 16, 0};
        HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
        (void)hr;
        if (FAILED(hr = XAudio2Create(&xa, 0, XAUDIO2_DEFAULT_PROCESSOR)) ||
            FAILED(hr = IXAudio2_CreateMasteringVoice(xa, &master, 2, OUT_RATE, 0, NULL, NULL,
                                                      AudioCategory_GameEffects)) ||
            FAILED(hr = IXAudio2_CreateSourceVoice(xa, &voice, &wf, 0, 2.0f, NULL, NULL, NULL)) ||
            FAILED(hr = IXAudio2SourceVoice_Start(voice, 0, XAUDIO2_COMMIT_NOW))) {
            log_printf("dsound: XAudio2 output unavailable (%08lX); running silent\n", hr);
            voice = NULL;
        }
        else {
            log_printf("dsound: XAudio2 output, %u Hz stereo\n", OUT_RATE);
        }
    }
    else {
        log_printf("dsound: REJET_NOAUDIO=1, running silent\n");
    }

    if (voice) {
        unsigned submitted = 0;
        UINT32 glitches = 0;
        for (;;) {
            XAUDIO2_VOICE_STATE st;
            IXAudio2SourceVoice_GetState(voice, &st, XAUDIO2_VOICE_NOSAMPLESPLAYED);
            while (st.BuffersQueued < QUEUED) {
                XAUDIO2_BUFFER xb;
                memset(&xb, 0, sizeof xb);
                mix_chunk(ring[slot], CHUNK);
                xb.AudioBytes = CHUNK * 4;
                xb.pAudioData = (const BYTE *)ring[slot];
                IXAudio2SourceVoice_SubmitSourceBuffer(voice, &xb, NULL);
                slot = (slot + 1) % (QUEUED + 1);
                st.BuffersQueued++;
                if (++submitted % 1000 == 0) { /* every 10 s: output underruns (audible skips) */
                    XAUDIO2_PERFORMANCE_DATA perf;
                    IXAudio2_GetPerformanceData(xa, &perf);
                    if (perf.GlitchesSinceEngineStarted != glitches)
                        log_printf("dsound: XAudio2 ran dry %lu times in the last 10 s\n",
                                   perf.GlitchesSinceEngineStarted - glitches);
                    glitches = perf.GlitchesSinceEngineStarted;
                }
            }
            Sleep(2);
        }
    }
    else { /* no output device: mix on a 10 ms clock so game timing still works */
        LARGE_INTEGER f, start, now;
        ULONGLONG chunks = 0;
        QueryPerformanceFrequency(&f);
        QueryPerformanceCounter(&start);
        for (;;) {
            QueryPerformanceCounter(&now);
            while ((ULONGLONG)((now.QuadPart - start.QuadPart) * 100 / f.QuadPart) >= chunks) {
                mix_chunk(ring[0], CHUNK);
                chunks++;
            }
            Sleep(2);
        }
    }
}

static INIT_ONCE g_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK start_once(PINIT_ONCE o, PVOID p, PVOID *c)
{
    (void)o;
    (void)p;
    (void)c;
    InitializeCriticalSection(&g_lock);
    CloseHandle(CreateThread(NULL, 1 << 20, mixer_thread, NULL, 0, NULL));
    return TRUE;
}

static void ensure_started(void)
{
    InitOnceExecuteOnce(&g_once, start_once, NULL, NULL);
}

/* ------------------------------------------------------------------ DirectSound */

static HRESULT XBAPI hle_DirectSoundCreate(void *pGuid, DsObject **ppDS, void *pUnkOuter)
{
    (void)pGuid;
    (void)pUnkOuter;
    ensure_started();
    InterlockedIncrement(&g_ds.refs);
    *ppDS = &g_ds;
    return S_OK;
}

static ULONG XBAPI hle_IDirectSound_AddRef(DsObject *ds)
{
    return (ULONG)InterlockedIncrement(&ds->refs);
}

/* One shared object that is never destroyed; the engine releases a second one it creates only
 * to download the effects image (0x168C10). */
static ULONG XBAPI hle_IDirectSound_Release(DsObject *ds)
{
    LONG left = InterlockedDecrement(&ds->refs);
    if (left < 1)
        InterlockedExchange(&ds->refs, left = 1);
    return (ULONG)left;
}

/* Xbox DSCAPS: free 2D voices, free 3D voices, free buffer SGEs, memory allocated. */
static HRESULT XBAPI hle_IDirectSound_GetCaps(DsObject *ds, DWORD *pCaps)
{
    (void)ds;
    pCaps[0] = 256;
    pCaps[1] = 64;
    pCaps[2] = 2047;
    pCaps[3] = 0;
    return S_OK;
}

static HRESULT XBAPI hle_IDirectSound_GetSpeakerConfig(DsObject *ds, DWORD *pConfig)
{
    (void)ds;
    *pConfig = 0x00000002; /* DSSPEAKER_STEREO */
    return S_OK;
}

static HRESULT XBAPI hle_IDirectSound_DownloadEffectsImage(DsObject *ds, const void *pvImage, DWORD dwSize,
                                                           const void *pLoc, void **ppDesc)
{
    static DWORD empty_desc[4]; /* no effects (the engine does not read it) */
    (void)ds;
    (void)pvImage;
    (void)pLoc;
    log_printf("dsound: DownloadEffectsImage (%lu bytes) skipped (no DSP yet)\n", dwSize);
    if (ppDesc)
        *ppDesc = empty_desc;
    return S_OK;
}

static HRESULT XBAPI hle_IDirectSound_GetEffectData(DsObject *ds, DWORD dwEffectIndex, DWORD dwOffset, void *pvData,
                                                    DWORD dwDataSize)
{
    (void)ds;
    (void)dwEffectIndex;
    (void)dwOffset;
    TODO_ONCE("IDirectSound_GetEffectData (returns zeros)");
    if (pvData)
        memset(pvData, 0, dwDataSize);
    return S_OK;
}

static void XBAPI hle_DirectSoundDoWork(void)
{
}

/* ------------------------------------------------------------------ buffers */

/* A CRI ADX player's buffers: the ones made while it was. */
#define ADX_BUFFERS 4
static __declspec(thread) int t_adx_making, t_adx_n;
static __declspec(thread) Buffer *t_adx_made[ADX_BUFFERS];

void dsound_adx_begin(void)
{
    t_adx_making = 1;
    t_adx_n = 0;
}

void dsound_adx_end(void *player)
{
    t_adx_making = 0;
    if (!t_adx_n)
        return;
    EnterCriticalSection(&g_lock);
    for (int i = 0; i < t_adx_n; i++)
        t_adx_made[i]->player = player;
    LeaveCriticalSection(&g_lock);
}

void dsound_adx_start(void *player, const char *path)
{
    if (!g_buffer_count || !path)
        return;
    EnterCriticalSection(&g_lock);
    for (unsigned i = 0; i < g_buffer_count; i++) {
        Buffer *b = g_buffers[i];
        if (b->effect || b->player != player)
            continue;
        strncpy_s(b->file, sizeof b->file, path, _TRUNCATE);
        b->song = songkit_replaced(path);
        b->kind = songkit_kind(path);
        b->heard = 0;
    }
    LeaveCriticalSection(&g_lock);
}

int dsound_song_now(char *path, unsigned cap, double *seconds, int *replaced)
{
    float most = 0.05f; /* below that it's fading in or out: not the one being heard */
    int found = 0;
    if (!g_buffer_count)
        return 0;
    EnterCriticalSection(&g_lock);
    for (unsigned i = 0; i < g_buffer_count; i++) {
        const Buffer *b = g_buffers[i];
        float amp = mb_to_amp(b->v.volume);
        if (b->effect || !b->playing || !b->song || b->heard < OUT_RATE / 2 || g_mixed - b->fed > OUT_RATE || amp <= most)
            continue;
        most = amp;
        strncpy_s(path, cap, b->file, _TRUNCATE);
        *seconds = (double)b->heard / OUT_RATE;
        found = 1;
    }
    *replaced = radio_on_air();
    LeaveCriticalSection(&g_lock);
    return found;
}

static HRESULT XBAPI hle_IDirectSound_CreateSoundBuffer(DsObject *ds, const XDSBUFFERDESC *desc, Buffer **ppBuffer,
                                                        void *pUnkOuter)
{
    Buffer *b = (Buffer *)calloc(1, sizeof *b);
    (void)ds;
    (void)pUnkOuter;
    ensure_started();
    b->refs = 1;
    b->can3d = (desc->dwFlags & DSBCAPS_CTRL3D) != 0;
    s3d_source_default(&b->src);
    b->g3d[0] = b->g3d[1] = 1.0f;
    voice_init(&b->v, desc->lpwfxFormat, desc->dwMixBinMask);
    b->bytes = desc->dwBufferBytes;
    b->level = 1.0f;
    if (t_adx_making && t_adx_n < ADX_BUFFERS)
        t_adx_made[t_adx_n++] = b;
    b->effect = !b->bytes; /* the engine makes its buffers empty and calls SetBufferData; ADX asks for its rings */
    b->kind = b->effect ? SOUND_EFFECT : SOUND_SPEECH; /* a recording's is known once it starts (dsound_adx_start) */
    if (b->bytes)
        b->data = (BYTE *)calloc(1, b->bytes);
    {
        static LONG n;
        if (InterlockedIncrement(&n) <= 40)
            log_printf("dsound: CreateSoundBuffer flags %08lX, %lu bytes, mask %08lX (from %08X)\n", desc->dwFlags,
                       desc->dwBufferBytes, desc->dwMixBinMask, (unsigned)(UINT_PTR)_ReturnAddress());
    }
    EnterCriticalSection(&g_lock);
    if (g_buffer_count < MAX_VOICES)
        g_buffers[g_buffer_count++] = b;
    else
        log_printf("dsound: more than %u buffers; extra ones are silent\n", MAX_VOICES);
    LeaveCriticalSection(&g_lock);
    *ppBuffer = b;
    return S_OK;
}

static ULONG XBAPI hle_IDirectSoundBuffer_AddRef(Buffer *b)
{
    return (ULONG)InterlockedIncrement(&b->refs);
}

static ULONG XBAPI hle_IDirectSoundBuffer_Release(Buffer *b)
{
    ULONG left;
    if (!b || !b->refs)
        return 0;
    EnterCriticalSection(&g_lock);
    left = (ULONG)--b->refs;
    if (!left) {
        for (unsigned i = 0; i < g_buffer_count; i++) {
            if (g_buffers[i] == b) {
                g_buffers[i] = g_buffers[--g_buffer_count];
                break;
            }
        }
    }
    LeaveCriticalSection(&g_lock);
    if (!left)
        free(b); /* data belongs to the game after SetBufferData; our own allocation is leaked */
    return left;
}

static HRESULT XBAPI hle_IDirectSoundBuffer_SetBufferData(Buffer *b, void *pData, DWORD bytes)
{
    EnterCriticalSection(&g_lock);
    b->data = (BYTE *)pData;
    b->bytes = bytes;
    b->playing = 0;
    b->pos = 0;
    b->v.cache_src = NULL;
    LeaveCriticalSection(&g_lock);
    return S_OK;
}

/* Lock(offset, bytes, ...) with bytes 0: ADX locks the whole buffer that way (0x142xxx). */
static HRESULT XBAPI hle_IDirectSoundBuffer_Lock(Buffer *b, DWORD offset, DWORD bytes, void **p1, DWORD *n1,
                                                 void **p2, DWORD *n2, DWORD flags)
{
    (void)flags;
    b->fed = g_mixed;
    if (!b->data || !b->bytes)
        return E_FAIL;
    offset %= b->bytes;
    if (!bytes || bytes > b->bytes)
        bytes = b->bytes;
    *p1 = b->data + offset;
    *n1 = offset + bytes <= b->bytes ? bytes : b->bytes - offset;
    if (p2)
        *p2 = *n1 < bytes ? b->data : NULL;
    if (n2)
        *n2 = bytes - *n1;
    return S_OK;
}

static HRESULT XBAPI hle_IDirectSoundBuffer_Unlock(Buffer *b, void *p1, DWORD n1, void *p2, DWORD n2)
{
    (void)p1;
    (void)n1;
    (void)p2;
    (void)n2;
    b->v.cache_src = NULL; /* the game may have rewritten ADPCM blocks */
    return S_OK;
}

static HRESULT XBAPI hle_IDirectSoundBuffer_Play(Buffer *b, DWORD r1, DWORD r2, DWORD flags)
{
    (void)r1;
    (void)r2;
    {
        static LONG plays;
        char where[96];
        if (InterlockedIncrement(&plays) <= 300)
            log_printf("dsound: %8.2f s play %p (%lu frames, %u ch %lu Hz, vol %ld%s)%s\n", mix_seconds(), (void *)b,
                       b->data ? frames_in(&b->v.fmt, b->bytes) : 0, b->v.fmt.channels, b->v.frequency, b->v.volume,
                       (flags & DSBPLAY_LOOPING) ? ", looping" : "", s3d_describe(b, where, sizeof where));
    }
    EnterCriticalSection(&g_lock);
    b->playing = 1;
    b->fed = g_mixed;
    b->looping = (flags & DSBPLAY_LOOPING) != 0;
    LeaveCriticalSection(&g_lock);
    return S_OK;
}

static HRESULT XBAPI hle_IDirectSoundBuffer_Stop(Buffer *b)
{
    EnterCriticalSection(&g_lock);
    b->playing = 0;
    LeaveCriticalSection(&g_lock);
    return S_OK;
}

unsigned dsound_music_unfed_ms(void)
{
    LONGLONG most = 0;
    if (!g_buffer_count) /* perhaps not started: no lock yet */
        return 0;
    EnterCriticalSection(&g_lock);
    for (unsigned i = 0; i < g_buffer_count; i++) {
        const Buffer *b = g_buffers[i];
        if (!b->effect && b->playing && g_mixed - b->fed > most)
            most = g_mixed - b->fed;
    }
    LeaveCriticalSection(&g_lock);
    return (unsigned)(most * 1000 / OUT_RATE);
}

static HRESULT XBAPI hle_IDirectSoundBuffer_GetStatus(Buffer *b, DWORD *pStatus)
{
    EnterCriticalSection(&g_lock);
    *pStatus = b->playing ? (DSBSTATUS_PLAYING | (b->looping ? DSBSTATUS_LOOPING : 0)) : 0;
    LeaveCriticalSection(&g_lock);
    return S_OK;
}

static HRESULT XBAPI hle_IDirectSoundBuffer_GetCurrentPosition(Buffer *b, DWORD *pPlay, DWORD *pWrite)
{
    DWORD c;
    EnterCriticalSection(&g_lock);
    c = frames_to_bytes(&b->v.fmt, (DWORD)b->pos);
    if (b->bytes)
        c %= b->bytes;
    if (pPlay)
        *pPlay = c;
    if (pWrite) /* the write cursor leads by about one mix chunk */
        *pWrite = b->bytes ? (c + frames_to_bytes(&b->v.fmt, CHUNK * b->v.frequency / OUT_RATE + 64)) % b->bytes
                           : 0;
    LeaveCriticalSection(&g_lock);
    return S_OK;
}

static HRESULT XBAPI hle_IDirectSoundBuffer_SetCurrentPosition(Buffer *b, DWORD pos)
{
    EnterCriticalSection(&g_lock);
    b->pos = frames_in(&b->v.fmt, pos);
    LeaveCriticalSection(&g_lock);
    return S_OK;
}

static HRESULT XBAPI hle_IDirectSoundBuffer_SetLoopRegion(Buffer *b, DWORD dwLoopStart, DWORD dwLoopLength)
{
    EnterCriticalSection(&g_lock);
    b->loop_start = frames_in(&b->v.fmt, dwLoopStart);
    b->loop_frames = frames_in(&b->v.fmt, dwLoopLength);
    LeaveCriticalSection(&g_lock);
    return S_OK;
}

static HRESULT XBAPI hle_IDirectSoundBuffer_SetFrequency(Buffer *b, DWORD freq)
{
    EnterCriticalSection(&g_lock);
    b->v.frequency = freq ? freq : b->v.fmt.rate; /* 0 = the format's own rate */
    LeaveCriticalSection(&g_lock);
    return S_OK;
}

static HRESULT XBAPI hle_IDirectSoundBuffer_SetVolume(Buffer *b, LONG volume)
{
    b->v.volume = volume;
    return S_OK;
}

static HRESULT XBAPI hle_IDirectSoundBuffer_SetHeadroom(Buffer *b, DWORD headroom)
{
    b->v.headroom = headroom;
    return S_OK;
}

static HRESULT XBAPI hle_IDirectSoundBuffer_SetMixBins(Buffer *b, DWORD dwMixBinMask)
{
    EnterCriticalSection(&g_lock);
    voice_set_mixmask(&b->v, dwMixBinMask);
    LeaveCriticalSection(&g_lock);
    return S_OK;
}

/* ------------------------------------------------------------------ 3D sound */

/* The game (the engine's wrapper, 0x16E000..0x16E4A0) sets every 3D value deferred (apply 1) and then commits
 * (0x169091), so gains are worked out at the commit, or at once for apply 0. Its structures, from that wrapper: the
 * listener's is 0x40 bytes (position +4, velocity +0x10, front +0x1C, top +0x28, distance factor +0x34, rolloff +0x38,
 * Doppler +0x3C), a buffer's 0x4C (position +4, velocity +0x10, cone angles +0x1C, cone orientation +0x24, cone
 * outside volume +0x30, min distance +0x34, max +0x38, mode +0x3C, distance factor +0x40, rolloff +0x44, Doppler
 * +0x48). */
static S3dListener g_listener;
static int g_listener_ready;

static int s3d_off(void)
{
    static int off = -1;
    if (off < 0)
        off = env_present("REJET_NO3D");
    return off;
}

static S3dListener *listener(void)
{
    if (!g_listener_ready) {
        s3d_listener_default(&g_listener);
        g_listener_ready = 1;
    }
    return &g_listener;
}

/* Under g_lock. */
static void s3d_update(Buffer *b)
{
    if (!b->is3d || s3d_off())
        b->g3d[0] = b->g3d[1] = 1.0f;
    else
        s3d_gains(listener(), &b->src, b->g3d);
}

static void s3d_update_all(void)
{
    EnterCriticalSection(&g_lock);
    for (unsigned i = 0; i < g_buffer_count; i++)
        s3d_update(g_buffers[i]);
    LeaveCriticalSection(&g_lock);
}

/* For the play log: where a 3D sound is, and how loud. */
static const char *s3d_describe(Buffer *b, char *text, size_t size)
{
    if (!b->is3d)
        return "";
    EnterCriticalSection(&g_lock);
    {
        const S3dListener *l = listener();
        float d[3] = {b->src.pos[0] - l->pos[0], b->src.pos[1] - l->pos[1], b->src.pos[2] - l->pos[2]};
        float dist = b->src.mode == S3D_MODE_HEADRELATIVE ? sqrtf(b->src.pos[0] * b->src.pos[0] +
                                                                  b->src.pos[1] * b->src.pos[1] +
                                                                  b->src.pos[2] * b->src.pos[2])
                                                           : sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        snprintf(text, size, " 3D mode %d, %.1f away (min %.1f max %.1f), gains %.2f %.2f", b->src.mode, dist,
                 b->src.min_dist, b->src.max_dist, b->g3d[0], b->g3d[1]);
    }
    LeaveCriticalSection(&g_lock);
    return text;
}

/* Logs each new combination of a buffer's distances, mode and rolloff once (to see what the game uses). */
static void s3d_note(const Buffer *b)
{
    static float seen[24][4];
    static unsigned nseen;
    float k[4] = {b->src.min_dist, b->src.max_dist, (float)b->src.mode, b->src.rolloff};
    unsigned i;
    for (i = 0; i < nseen && memcmp(seen[i], k, sizeof k); i++)
        ;
    if (i == nseen && nseen < 24) {
        memcpy(seen[nseen++], k, sizeof k);
        log_printf("dsound: 3D buffer settings: min %.2f max %.2f mode %d rolloff %.2f\n", k[0], k[1], (int)k[2], k[3]);
    }
}

/* A buffer's 3D value changed: now (apply 0) or at the commit. */
static void s3d_changed(Buffer *b, DWORD apply)
{
    if (!b->can3d) { /* the engine sets 3D values on its plain buffers too; the Xbox ignores them there */
        static LONG logged;
        if (!InterlockedExchange(&logged, 1))
            log_printf("dsound: 3D values on a buffer made without 3D (from %08X): ignored, as on the Xbox\n",
                       (unsigned)(UINT_PTR)_ReturnAddress());
        return;
    }
    b->is3d = 1;
    s3d_note(b);
    if (!apply) {
        EnterCriticalSection(&g_lock);
        s3d_update(b);
        LeaveCriticalSection(&g_lock);
    }
}

/* About every 10 s of commits, the 3D sounds playing: where they are and how loud (the first 60 reports). */
static void s3d_report(void)
{
    static unsigned commits, reports;
    if (++commits % 600 || reports >= 60)
        return;
    reports++;
    EnterCriticalSection(&g_lock); /* buffers can be released by other threads meanwhile */
    {
        const S3dListener *l = listener();
        log_printf("dsound: 3D at commit %u: listener %.0f %.0f %.0f, front %.2f %.2f %.2f\n", commits, l->pos[0],
                   l->pos[1], l->pos[2], l->front[0], l->front[1], l->front[2]);
    }
    for (unsigned i = 0, n = 0; i < g_buffer_count && n < 8; i++) {
        Buffer *b = g_buffers[i];
        if (b->is3d && b->playing) {
            char where[96];
            log_printf("dsound:   %p%s\n", (void *)b, s3d_describe(b, where, sizeof where));
            n++;
        }
    }
    LeaveCriticalSection(&g_lock);
}

static HRESULT XBAPI hle_IDirectSound_CommitDeferredSettings(DsObject *ds)
{
    (void)ds;
    s3d_update_all();
    s3d_report();
    return S_OK;
}

static HRESULT XBAPI hle_IDirectSound_SetPosition(DsObject *ds, float x, float y, float z, DWORD apply)
{
    S3dListener *l = listener();
    (void)ds;
    EnterCriticalSection(&g_lock);
    l->pos[0] = x, l->pos[1] = y, l->pos[2] = z;
    LeaveCriticalSection(&g_lock);
    if (!apply)
        s3d_update_all();
    return S_OK;
}

static HRESULT XBAPI hle_IDirectSound_SetOrientation(DsObject *ds, float xf, float yf, float zf, float xt, float yt,
                                                     float zt, DWORD apply)
{
    S3dListener *l = listener();
    (void)ds;
    EnterCriticalSection(&g_lock);
    l->front[0] = xf, l->front[1] = yf, l->front[2] = zf;
    l->top[0] = xt, l->top[1] = yt, l->top[2] = zt;
    LeaveCriticalSection(&g_lock);
    if (!apply)
        s3d_update_all();
    return S_OK;
}

static HRESULT XBAPI hle_IDirectSound_SetRolloffFactor(DsObject *ds, float rolloff, DWORD apply)
{
    (void)ds;
    if (listener()->rolloff != rolloff)
        log_printf("dsound: listener rolloff %.2f\n", rolloff);
    EnterCriticalSection(&g_lock);
    listener()->rolloff = rolloff;
    LeaveCriticalSection(&g_lock);
    if (!apply)
        s3d_update_all();
    return S_OK;
}

static HRESULT XBAPI hle_IDirectSound_SetAllParameters(DsObject *ds, const BYTE *p, DWORD apply)
{
    S3dListener *l = listener();
    (void)ds;
    EnterCriticalSection(&g_lock);
    if (p) {
        memcpy(l->pos, p + 0x04, sizeof l->pos);
        memcpy(l->front, p + 0x1C, sizeof l->front);
        memcpy(l->top, p + 0x28, sizeof l->top);
        memcpy(&l->rolloff, p + 0x38, sizeof l->rolloff);
    }
    LeaveCriticalSection(&g_lock);
    if (!apply)
        s3d_update_all();
    return S_OK;
}

static HRESULT XBAPI hle_IDirectSoundBuffer_SetPosition(Buffer *b, float x, float y, float z, DWORD apply)
{
    EnterCriticalSection(&g_lock); /* commits on other threads read these under it */
    b->src.pos[0] = x, b->src.pos[1] = y, b->src.pos[2] = z;
    LeaveCriticalSection(&g_lock);
    s3d_changed(b, apply);
    return S_OK;
}

static HRESULT XBAPI hle_IDirectSoundBuffer_SetMinDistance(Buffer *b, float d, DWORD apply)
{
    EnterCriticalSection(&g_lock);
    b->src.min_dist = d;
    LeaveCriticalSection(&g_lock);
    s3d_changed(b, apply);
    return S_OK;
}

static HRESULT XBAPI hle_IDirectSoundBuffer_SetMaxDistance(Buffer *b, float d, DWORD apply)
{
    EnterCriticalSection(&g_lock);
    b->src.max_dist = d;
    LeaveCriticalSection(&g_lock);
    s3d_changed(b, apply);
    return S_OK;
}

static HRESULT XBAPI hle_IDirectSoundBuffer_SetMode(Buffer *b, DWORD mode, DWORD apply)
{
    EnterCriticalSection(&g_lock);
    b->src.mode = (int)mode;
    LeaveCriticalSection(&g_lock);
    s3d_changed(b, apply);
    return S_OK;
}

static HRESULT XBAPI hle_IDirectSoundBuffer_SetRolloffFactor(Buffer *b, float rolloff, DWORD apply)
{
    EnterCriticalSection(&g_lock);
    b->src.rolloff = rolloff;
    LeaveCriticalSection(&g_lock);
    s3d_changed(b, apply);
    return S_OK;
}

static HRESULT XBAPI hle_IDirectSoundBuffer_SetAllParameters(Buffer *b, const BYTE *p, DWORD apply)
{
    EnterCriticalSection(&g_lock);
    if (p) {
        DWORD mode;
        memcpy(b->src.pos, p + 0x04, sizeof b->src.pos);
        memcpy(&b->src.min_dist, p + 0x34, sizeof b->src.min_dist);
        memcpy(&b->src.max_dist, p + 0x38, sizeof b->src.max_dist);
        memcpy(&mode, p + 0x3C, sizeof mode);
        memcpy(&b->src.rolloff, p + 0x44, sizeof b->src.rolloff);
        b->src.mode = (int)mode;
    }
    LeaveCriticalSection(&g_lock);
    s3d_changed(b, apply);
    return S_OK;
}

/* ------------------------------------------------------------------ accepted, not modelled */

/* Typed no-ops for 3D positioning, listener and effects calls: each pops exactly the original's
 * argument bytes (config/dsound_abi.csv) and logs its first call. */
#pragma warning(push)
#pragma warning(disable : 4100) /* unreferenced parameters */
#define NOOP(name, ...)                         \
    static HRESULT XBAPI noop_##name(__VA_ARGS__) \
    {                                           \
        TODO_ONCE(#name);                       \
        return S_OK;                            \
    }
#define D DWORD
NOOP(SetEffectData, D a, D b, D c, D d, D e, D f)
NOOP(Listener_3args, D a, D b, D c)                    /* SetAllParameters, distance/doppler/rolloff */
NOOP(Listener_5args, D a, D b, D c, D d, D e)          /* SetPosition, SetVelocity */
NOOP(Buffer_2args, D a, D b)                           /* SetLFO, SetEG, SetFilter */
NOOP(Buffer_3args, D a, D b, D c)                      /* SetAllParameters, cone volume, distances, mode, I3DL2 */
NOOP(Buffer_4args, D a, D b, D c, D d)                 /* SetConeAngles */
NOOP(Buffer_5args, D a, D b, D c, D d, D e)            /* SetConeOrientation, SetPosition, SetVelocity */
#undef D
#undef NOOP

/* The echo of the place the player is in: the game sets it as an area starts (0x16E705). */
static HRESULT XBAPI hle_IDirectSound_SetI3DL2Listener(DsObject *ds, const ReverbEnv *env, DWORD apply)
{
    static ReverbEnv last;
    (void)ds;
    (void)apply; /* the commit follows within the frame */
    if (!env || env_flag("REJET_NOREVERB"))
        return S_OK;
    if (memcmp(&last, env, sizeof last)) {
        last = *env;
        if (reverb_audible(env))
            log_printf("dsound: echo on: room %d/%d, decay %.2f s x%.2f, reflections %d at %.3f s, reverb %d at +%.3f s, "
                       "diffusion %.0f density %.0f\n", env->room, env->room_hf, env->decay, env->decay_hf_ratio,
                       env->reflections, env->reflections_delay, env->reverb, env->reverb_delay, env->diffusion,
                       env->density);
        else
            log_printf("dsound: echo off\n");
    }
    EnterCriticalSection(&g_lock);
    reverb_set(&g_reverb, env);
    LeaveCriticalSection(&g_lock);
    return S_OK;
}

/* 0x19EFE3 (unnamed; called once after DirectSoundCreate, 0x168F9F): takes DirectSound's
 * internal lock and configures the APU. */
static void XBAPI noop_19EFE3(void)
{
    TODO_ONCE("DSOUND 0x19EFE3");
}
#pragma warning(pop)

/* ------------------------------------------------------------------ patch table */

#define P(name, impl) {XDK_DSOUND_##name, (void *)(impl), #name}
const HlePatch g_audio_patches[] = {
    P(DirectSoundCreate, hle_DirectSoundCreate),
    P(DirectSoundDoWork, hle_DirectSoundDoWork),
    {PA(0x0019EFE3u), (void *)noop_19EFE3, "DSOUND 0x19EFE3"},
    /* (0x19EF7C and 0x19EF81 only return 0 and keep running as original code) */
    P(IDirectSound_AddRef, hle_IDirectSound_AddRef),
    P(IDirectSound_Release, hle_IDirectSound_Release),
    P(IDirectSound_GetCaps, hle_IDirectSound_GetCaps),
    P(IDirectSound_GetSpeakerConfig, hle_IDirectSound_GetSpeakerConfig),
    P(IDirectSound_DownloadEffectsImage, hle_IDirectSound_DownloadEffectsImage),
    P(IDirectSound_GetEffectData, hle_IDirectSound_GetEffectData),
    P(IDirectSound_SetEffectData, noop_SetEffectData),
    P(IDirectSound_CommitDeferredSettings, hle_IDirectSound_CommitDeferredSettings),
    P(IDirectSound_CreateSoundBuffer, hle_IDirectSound_CreateSoundBuffer),
    P(IDirectSound_SetAllParameters, hle_IDirectSound_SetAllParameters),
    P(IDirectSound_SetDistanceFactor, noop_Listener_3args),
    P(IDirectSound_SetDopplerFactor, noop_Listener_3args),
    P(IDirectSound_SetRolloffFactor, hle_IDirectSound_SetRolloffFactor),
    P(IDirectSound_SetI3DL2Listener, hle_IDirectSound_SetI3DL2Listener),
    P(IDirectSound_SetPosition, hle_IDirectSound_SetPosition),
    P(IDirectSound_SetVelocity, noop_Listener_5args),
    P(IDirectSound_SetOrientation, hle_IDirectSound_SetOrientation),
    P(IDirectSoundBuffer_AddRef, hle_IDirectSoundBuffer_AddRef),
    P(IDirectSoundBuffer_Release, hle_IDirectSoundBuffer_Release),
    P(IDirectSoundBuffer_SetBufferData, hle_IDirectSoundBuffer_SetBufferData),
    P(IDirectSoundBuffer_Lock, hle_IDirectSoundBuffer_Lock),
    P(IDirectSoundBuffer_Unlock, hle_IDirectSoundBuffer_Unlock),
    P(IDirectSoundBuffer_Play, hle_IDirectSoundBuffer_Play),
    P(IDirectSoundBuffer_Stop, hle_IDirectSoundBuffer_Stop),
    P(IDirectSoundBuffer_GetStatus, hle_IDirectSoundBuffer_GetStatus),
    P(IDirectSoundBuffer_GetCurrentPosition, hle_IDirectSoundBuffer_GetCurrentPosition),
    P(IDirectSoundBuffer_SetCurrentPosition, hle_IDirectSoundBuffer_SetCurrentPosition),
    P(IDirectSoundBuffer_SetLoopRegion, hle_IDirectSoundBuffer_SetLoopRegion),
    P(IDirectSoundBuffer_SetFrequency, hle_IDirectSoundBuffer_SetFrequency),
    P(IDirectSoundBuffer_SetVolume, hle_IDirectSoundBuffer_SetVolume),
    P(IDirectSoundBuffer_SetHeadroom, hle_IDirectSoundBuffer_SetHeadroom),
    P(IDirectSoundBuffer_SetMixBins, hle_IDirectSoundBuffer_SetMixBins),
    P(IDirectSoundBuffer_SetLFO, noop_Buffer_2args),
    P(IDirectSoundBuffer_SetEG, noop_Buffer_2args),
    P(IDirectSoundBuffer_SetFilter, noop_Buffer_2args),
    P(IDirectSoundBuffer_SetAllParameters, hle_IDirectSoundBuffer_SetAllParameters),
    P(IDirectSoundBuffer_SetConeOutsideVolume, noop_Buffer_3args),
    P(IDirectSoundBuffer_SetMaxDistance, hle_IDirectSoundBuffer_SetMaxDistance),
    P(IDirectSoundBuffer_SetMinDistance, hle_IDirectSoundBuffer_SetMinDistance),
    P(IDirectSoundBuffer_SetMode, hle_IDirectSoundBuffer_SetMode),
    P(IDirectSoundBuffer_SetDistanceFactor, noop_Buffer_3args),
    P(IDirectSoundBuffer_SetDopplerFactor, noop_Buffer_3args),
    P(IDirectSoundBuffer_SetRolloffFactor, hle_IDirectSoundBuffer_SetRolloffFactor),
    P(IDirectSoundBuffer_SetI3DL2Source, noop_Buffer_3args),
    P(IDirectSoundBuffer_SetConeAngles, noop_Buffer_4args),
    P(IDirectSoundBuffer_SetConeOrientation, noop_Buffer_5args),
    P(IDirectSoundBuffer_SetPosition, hle_IDirectSoundBuffer_SetPosition),
    P(IDirectSoundBuffer_SetVelocity, noop_Buffer_5args),
};
#undef P
const unsigned g_audio_patch_count = sizeof g_audio_patches / sizeof g_audio_patches[0];

void dsound_play_ui(const SfxWave *w)
{
    XWAVEFORMATEX f;
    if (!w || !w->data || !w->bytes)
        return;
    memset(&f, 0, sizeof f);
    f.wFormatTag = w->tag;
    f.nChannels = w->channels;
    f.nSamplesPerSec = w->rate;
    f.nBlockAlign = w->align;
    f.wBitsPerSample = w->bits;
    ensure_started();
    EnterCriticalSection(&g_lock);
    voice_init(&g_ui.v, &f, 0);
    g_ui.data = (BYTE *)w->data;
    g_ui.bytes = w->bytes;
    g_ui.looping = 0;
    g_ui.kind = SOUND_EFFECT;
    g_ui.g3d[0] = g_ui.g3d[1] = 1.0f;
    g_ui.pos = 0;
    g_ui.playing = 1;
    LeaveCriticalSection(&g_lock);
}
