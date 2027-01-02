/* ReJet Radio's pure parts (loader/core/audio/songkit.c). Invented songs and files; only the game's file names are its own. */
#include "test.h"
#include "../loader/core/audio/songkit.h"
#include <math.h>
#include <string.h>

#define BGM "D:\\Media\\Z_ADX\\BGM\\"

static size_t le(unsigned char *p, unsigned v, int n)
{
    for (int i = 0; i < n; i++)
        p[i] = (unsigned char)(v >> 8 * i);
    return (size_t)n;
}

static size_t str(unsigned char *p, const char *s)
{
    memcpy(p, s, strlen(s));
    return strlen(s);
}

static size_t wav_head(unsigned char *p, unsigned tag, unsigned ch, unsigned rate, unsigned bits, unsigned bytes)
{
    size_t o = str(p, "RIFF");
    o += le(p + o, 36 + bytes, 4);
    o += str(p + o, "WAVEfmt ");
    o += le(p + o, 16, 4);
    o += le(p + o, tag, 2);
    o += le(p + o, ch, 2);
    o += le(p + o, rate, 4);
    o += le(p + o, rate * ch * bits / 8, 4);
    o += le(p + o, ch * bits / 8, 2);
    o += le(p + o, bits, 2);
    o += str(p + o, "data");
    return o + le(p + o, bytes, 4);
}

static void names(void)
{
    static const struct {
        const wchar_t *file;
        const char *artist, *title;
    } t[] = {
        {L"C:\\music\\ROSSYBERGG - Dead Air.wav", "ROSSYBERGG", "Dead Air"},
        {L"Wet Paint!.mp3", "", "Wet Paint!"},
        {L"03 - Somebody - A Song.flac", "Somebody", "A Song"},
        {L"03. A Song.flac", "", "A Song"},
        {L"03 A Song.flac", "", "A Song"},
        {L"99 Problems.mp3", "", "99 Problems"},
        {L"7 Days.mp3", "", "7 Days"},
        {L"1999.mp3", "", "1999"},
        {L"Re-Jet.mp3", "", "Re-Jet"},
        {L"A - B - C.mp3", "A", "B - C"},
        {L"Caf\u00e9 \u2013 \u2018x\u2019 \u65e5.mp3", "", "Caf\xe9 - 'x' ?"},
        {L"No ending", "", "No ending"},
    };
    SongName n;
    for (int i = 0; i < (int)(sizeof t / sizeof t[0]); i++) {
        songkit_name_from_file(t[i].file, &n);
        CHECK(!strcmp(n.title, t[i].title));
        CHECK(!strcmp(n.artist, t[i].artist));
    }
    {
        wchar_t big[300];
        for (int i = 0; i < 299; i++)
            big[i] = L'a';
        big[299] = 0;
        songkit_name_from_file(big, &n);
        CHECK(strlen(n.title) == SONG_TEXT - 1);
    }
    CHECK(songkit_is_audio(L"a.WAV") && songkit_is_audio(L"a.b.mp3") && songkit_is_audio(L"x.flac"));
    CHECK(!songkit_is_audio(L"a.mp") && !songkit_is_audio(L"a.mp3x") && !songkit_is_audio(L"mp3") && !songkit_is_audio(L"cover.jpg"));
    CHECK(!songkit_is_audio(L"._a.mp3") && !songkit_is_audio(L".mp3") && !songkit_is_audio(L""));
}

static void tags(void)
{
    unsigned char b[512];
    SongName n = {"file", "from"};
    size_t o, at;
    /* ID3v2.3: Latin-1 and UTF-16 */
    memset(b, 0, sizeof b);
    o = str(b, "ID3");
    b[o] = 3, o = 10;
    o += str(b + o, "TIT2"), b[o + 3] = 5, o += 6;
    b[o++] = 0, o += str(b + o, "Song");
    o += str(b + o, "TPE1"), b[o + 3] = 9, o += 6;
    memcpy(b + o, "\1\xff\xfeM\0e\0\0\0", 9), o += 9;
    b[9] = (unsigned char)(o - 10);
    CHECK(songkit_name_from_tags(b, o, &n) == 1);
    CHECK(!strcmp(n.title, "Song") && !strcmp(n.artist, "Me"));
    for (size_t cut = 0; cut < o; cut++) { /* cut short anywhere: no reading past the end */
        SongName m = {"keep", "keep"};
        int got = songkit_name_from_tags(b, cut, &m);
        CHECK(got || !strcmp(m.title, "keep"));
    }
    /* FLAC: a block to step over, then the comments */
    memset(b, 0, sizeof b);
    o = str(b, "fLaC");
    b[o + 3] = 2, o += 6;
    b[o] = 0x84, at = o, o += 4;
    o += le(b + o, 3, 4), o += str(b + o, "abc"), o += le(b + o, 2, 4);
    o += le(b + o, 11, 4), o += str(b + o, "Title=Caf\xc3\xa9");
    o += le(b + o, 9, 4), o += str(b + o, "ARTIST=Us");
    b[at + 3] = (unsigned char)(o - at - 4);
    CHECK(songkit_name_from_tags(b, o, &n) == 1);
    CHECK(!strcmp(n.title, "Caf\xe9") && !strcmp(n.artist, "Us"));
    b[at + 4] = 0xFF, b[at + 7] = 0xFF; /* a length that can't be */
    CHECK(songkit_name_from_tags(b, o, &n) == 0 && !strcmp(n.artist, "Us"));
    /* a WAV's INFO: an artist alone leaves the file's name be */
    o = str(b, "RIFF\0\0\0\0"), o = 8, o += str(b + o, "WAVELIST");
    o += le(b + o, 4 + 8 + 4, 4), o += str(b + o, "INFOIART"), o += le(b + o, 3, 4), o += str(b + o, "Abc"), b[o++] = 0;
    CHECK(songkit_name_from_tags(b, o, &n) == 0);
    memcpy(b + 24, "INAM", 4);
    CHECK(songkit_name_from_tags(b, o, &n) == 1 && !strcmp(n.title, "Abc") && !n.artist[0]);
    {
        char s[64];
        songkit_game_text("GRACE & GLORY $n(B.B.Rights Mix)", s, sizeof s);
        CHECK(!strcmp(s, "GRACE & GLORY (B.B.Rights Mix)"));
        songkit_game_text("X $nremixed by $nY", s, sizeof s);
        CHECK(!strcmp(s, "X remixed by Y"));
        songkit_game_text("LONG WORDS", s, 5);
        CHECK(!strcmp(s, "LONG"));
    }
}

static void game_songs(void)
{
    double at;
    CHECK(songkit_replaced(BGM "s_set_01a.adx") && songkit_replaced(BGM "grace.adx") && songkit_replaced(BGM "g_park.adx"));
    CHECK(!songkit_replaced(BGM "title.adx") && !songkit_replaced(BGM "ending_l.adx") && !songkit_replaced(BGM "g_over.adx"));
    CHECK_EQ(songkit_kind(BGM "s_set_01a.adx"), SOUND_MUSIC);
    CHECK_EQ(songkit_kind("d:\\media\\z_adx\\bgm\\TITLE.ADX"), SOUND_MUSIC);
    CHECK_EQ(songkit_kind("D:\\Media\\Z_ADX\\Env\\effect_005.adx"), SOUND_EFFECT);
    CHECK_EQ(songkit_kind("D:\\Media\\Z_ADX\\DJ\\djse001.adx"), SOUND_SPEECH);
    CHECK_EQ(songkit_kind("D:\\Media\\Z_ADX\\MUSEN\\ev001.adx"), SOUND_SPEECH);
    CHECK_EQ(songkit_kind("D:\\XBGM\\a.adx"), SOUND_SPEECH); /* the whole folder name */
    CHECK_EQ(songkit_kind("bgm\\a.adx"), SOUND_SPEECH);
    CHECK_EQ(songkit_kind("a.adx"), SOUND_SPEECH);
    CHECK_EQ(songkit_kind(NULL), SOUND_SPEECH);
    CHECK(!songkit_replaced("D:\\Media\\Z_ADX\\DJ\\grace.adx") && !songkit_replaced("grace.adx") && !songkit_replaced(NULL));
    CHECK(songkit_playing(BGM "g_park.adx", 0, &at) == 0);
    CHECK(songkit_playing(BGM "GRACE.ADX", 500, &at) == 29 && at == 0);
    CHECK(songkit_playing(BGM "s_set_01a.adx", 0, &at) == 9 && at == 0);
    CHECK(songkit_playing(BGM "s_set_01a.adx", 201.9, &at) == 9);
    CHECK(songkit_playing(BGM "s_set_01a.adx", 202.1, &at) == 15 && at == 202);
    CHECK(songkit_playing(BGM "s_set_01a.adx", 1461, &at) == 20);
    CHECK(songkit_playing(BGM "s_set_01a.adx", 1462, &at) == 9 && at == 0); /* round again */
    CHECK(songkit_playing(BGM "s_set_01a.adx", 1454.3 * 5 + 210, &at) == 15);
    CHECK(songkit_playing(BGM "title.adx", 5, &at) == -1 && songkit_playing("", 5, &at) == -1);
    {
        static const char *const sets[] = {"s_set_01b", "s_set_02a", "s_set_02b", "s_set_03a", "s_set_03b", "s_set_05a",
                                           "s_set_05b", "s_set_06",  "set_06",    "set_04",    "s_set_07a", "s_set_07b",
                                           "s_set_08a", "s_set_08b", "s_set_09a", "s_set_09b"};
        for (int i = 0; i < 16; i++) { /* every set known, its songs in order and different from the last */
            char p[64];
            double last = -1;
            int song = -1;
            sprintf(p, BGM "%s.adx", sets[i]);
            CHECK(songkit_replaced(p));
            for (double t = 0; t < 650; t += 1) {
                int s = songkit_playing(p, t, &at);
                CHECK(s >= 0 && s < SONGS_IN_GAME && at <= t && at >= last);
                CHECK(at == last || s != song);
                last = at, song = s;
            }
        }
    }
}

static void sound(void)
{
    unsigned char b[256];
    SongWav w;
    float out[16];
    size_t h = wav_head(b, 1, 2, 44100, 16, 8);
    le(b + h, 0x4000, 2), le(b + h + 2, 0xC000, 2), le(b + h + 4, 0, 2), le(b + h + 6, 0x8000, 2);
    CHECK(songkit_wav(b, sizeof b, h + 8, &w) == 1);
    CHECK(w.channels == 2 && w.rate == 44100 && w.data == h && w.bytes == 8 && w.align == 4);
    songkit_to_stereo(&w, b + h, 2, out);
    CHECK(out[0] == 0.5f && out[1] == -0.5f && out[2] == 0 && out[3] == -1);
    CHECK(songkit_wav(b, sizeof b, h + 6, &w) == 1 && w.bytes == 4); /* the file is shorter than it says */
    le(b + h - 4, 0xFFFFFFFFu, 4);
    CHECK(songkit_wav(b, sizeof b, h + 8, &w) == 1 && w.bytes == 8); /* or doesn't say */
    CHECK(songkit_wav(b, sizeof b, h, &w) == 0 && songkit_wav(b, 20, 5000, &w) == 0 && songkit_wav(b, 0, 0, &w) == 0);
    h = wav_head(b, 1, 1, 48000, 24, 3);
    b[h] = 0, b[h + 1] = 0, b[h + 2] = 0xC0;
    CHECK(songkit_wav(b, sizeof b, h + 3, &w) == 1);
    songkit_to_stereo(&w, b + h, 1, out);
    CHECK(out[0] == -0.5f && out[1] == -0.5f); /* mono: both sides */
    h = wav_head(b, 1, 1, 48000, 8, 1), b[h] = 192;
    CHECK(songkit_wav(b, sizeof b, h + 1, &w) == 1);
    songkit_to_stereo(&w, b + h, 1, out);
    CHECK(out[0] == 0.5f);
    h = wav_head(b, 3, 1, 48000, 32, 4);
    le(b + h, 0x7FC00000u, 4); /* not a number */
    CHECK(songkit_wav(b, sizeof b, h + 4, &w) == 1);
    songkit_to_stereo(&w, b + h, 1, out);
    CHECK(out[0] == 0);
    wav_head(b, 2, 2, 44100, 4, 8); /* ADPCM: left to Windows */
    CHECK(songkit_wav(b, sizeof b, 200, &w) == 0);
    wav_head(b, 1, 0, 44100, 16, 8);
    CHECK(songkit_wav(b, sizeof b, 200, &w) == 0);
}

static void resample(void)
{
    static float in[4410 * 2], out[4800 * 2 + 16];
    SongResample r;
    unsigned n = 0, sum = 0;
    float worst = 0;
    for (int i = 0; i < 4410; i++) {
        in[2 * i] = (float)sin(6.283185307 * 440 * i / 44100);
        in[2 * i + 1] = 0.25f;
    }
    memset(&r, 0, sizeof r);
    for (unsigned at = 0; at < 4410; at += n) { /* in uneven pieces, as files come */
        unsigned k;
        n = at % 7 * 100 + 63;
        if (n > 4410 - at)
            n = 4410 - at;
        k = songkit_resample(&r, in + 2 * at, n, 44100, 48000, out + 2 * sum);
        CHECK(k <= songkit_resample_max(n, 44100, 48000));
        sum += k;
    }
    CHECK(sum >= 4799 && sum <= 4801);
    for (unsigned i = 20; i < sum; i++) { /* two frames late at the old rate */
        float want = (float)sin(6.283185307 * 440 * (i / 48000.0 - 2 / 44100.0)), d = fabsf(out[2 * i] - want);
        worst = d > worst ? d : worst;
        CHECK(fabsf(out[2 * i + 1] - 0.25f) < 1e-5f);
    }
    CHECK(worst < 0.002f);
    memset(&r, 0, sizeof r);
    CHECK(songkit_resample(&r, in, 1000, 48000, 48000, out) == 1000);
    CHECK(out[2 * 502] == in[2 * 500]); /* the same rate: untouched */
}

static void loudness(void)
{
    float same[3] = {0.0794f, 0.0794f, 0.0794f}, quiet[4] = {0.0141f, 0.0141f, 0.00001f, 0.0141f}, loud[2] = {0.3f, 0.3f},
          silent[3] = {0}, faint[2] = {0.0001f, 0.0001f};
    CHECK(fabsf(songkit_gain(same, 3, 1.0f) - 1.0f) < 0.001f);
    CHECK(fabsf(songkit_gain(quiet, 4, 0.65f) - 2.373f) < 0.01f); /* the gap doesn't count */
    CHECK(fabsf(songkit_gain(quiet, 4, 1.0f) - 1.6f) < 0.001f);   /* no further than its peaks allow */
    CHECK(fabsf(songkit_gain(loud, 2, 1.0f) - 0.5145f) < 0.001f);
    CHECK(songkit_gain(silent, 3, 0.0f) == 1.0f && songkit_gain(NULL, 0, 0.0f) == 1.0f);
    CHECK(songkit_gain(faint, 2, 0.1f) == 3.0f);
}

static void shuffle(void)
{
    unsigned seed = 7;
    int o[50], last = 3;
    for (int round = 0; round < 200; round++) {
        int seen[50] = {0}, ok = 1, n = round % 50 + 1;
        songkit_shuffle(o, n, last < n ? last : -1, &seed);
        for (int i = 0; i < n; i++)
            ok &= o[i] >= 0 && o[i] < n && !seen[o[i]]++;
        CHECK(ok);
        CHECK(n == 1 || o[0] != last);
        last = o[n - 1];
    }
    songkit_shuffle(o, 0, -1, &seed);
}

void test_songkit(void)
{
    names();
    tags();
    game_songs();
    sound();
    resample();
    loudness();
    shuffle();
}
