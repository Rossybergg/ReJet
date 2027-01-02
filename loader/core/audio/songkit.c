/* The radio's pure parts (songkit.h). */
#include "songkit.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int lower(int c)
{
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

/* The file in `path` if the folder it's in is `dir` (three letters, lower case). */
static const char *in_folder(const char *path, const char *dir)
{
    const char *file = path ? strrchr(path, '\\') : NULL;
    if (!file || file - path < 4 || file[-4] != '\\')
        return NULL;
    for (int i = 0; i < 3; i++)
        if (lower((unsigned char)file[i - 3]) != dir[i])
            return NULL;
    return file + 1;
}

SoundKind songkit_kind(const char *path)
{
    return in_folder(path, "bgm") ? SOUND_MUSIC : in_folder(path, "env") ? SOUND_EFFECT : SOUND_SPEECH;
}

/* "D:\Media\Z_ADX\BGM\s_set_01a.adx" -> "s_set_01a" if it is in the BGM folder. */
static int bgm_name(const char *path, char out[16])
{
    const char *file = in_folder(path, "bgm");
    size_t n = 0;
    if (!file)
        return 0;
    for (; file[n] && file[n] != '.'; n++) {
        if (n >= 15)
            return 0;
        out[n] = (char)lower((unsigned char)file[n]);
    }
    out[n] = 0;
    return n > 0;
}

int songkit_replaced(const char *path)
{
    static const char *const stay[] = {"title", "clear", "clr_dj1", "g_over", "dj_demo1", "ending", "ending_l", "ending_s"};
    char name[16];
    if (!bgm_name(path, name))
        return 0;
    for (int i = 0; i < (int)(sizeof stay / sizeof stay[0]); i++)
        if (!strcmp(name, stay[i]))
            return 0;
    return 1;
}

int songkit_is_audio(const wchar_t *file)
{
    static const char *const ok[] = {"wav", "mp3", "flac", "m4a", "aac", "wma", "ogg", "opus"};
    const wchar_t *dot = wcsrchr(file, L'.');
    if (!dot || dot == file || file[0] == L'.') /* hidden files, and the "._" ones Macs leave */
        return 0;
    for (int i = 0; i < (int)(sizeof ok / sizeof ok[0]); i++) {
        size_t k = 0;
        while (ok[i][k] && dot[1 + k] < 128 && lower((int)dot[1 + k]) == ok[i][k])
            k++;
        if (!ok[i][k] && !dot[1 + k])
            return 1;
    }
    return 0;
}

/* One character of a name, as the font can show it. */
static void put(char *out, size_t cap, size_t *n, unsigned c)
{
    if (c == 0x2018 || c == 0x2019)
        c = '\'';
    else if (c == 0x201C || c == 0x201D)
        c = '"';
    else if (c == 0x2013 || c == 0x2014)
        c = '-';
    if (c < 32 || (c >= 127 && c < 160))
        return;
    if (*n + 1 < cap)
        out[(*n)++] = (char)(c < 256 ? c : '?');
}

static void trim(char *s)
{
    size_t a = 0, n = strlen(s);
    while (s[a] == ' ')
        a++;
    while (n > a && s[n - 1] == ' ')
        n--;
    memmove(s, s + a, n - a);
    s[n - a] = 0;
}

void songkit_name_from_file(const wchar_t *file, SongName *out)
{
    const wchar_t *slash = wcsrchr(file, L'\\'), *dot, *cut = NULL, *p;
    size_t n = 0;
    memset(out, 0, sizeof *out);
    if (slash)
        file = slash + 1;
    dot = wcsrchr(file, L'.');
    if (!dot || dot == file)
        dot = file + wcslen(file);
    /* A track number: "03 - Song", "03. Song", "03 Song"; but "99 Problems" and "7 Days" are titles. */
    for (p = file; p < dot && *p >= L'0' && *p <= L'9'; p++)
        ;
    if (p > file && p - file <= 3 && p < dot && (*p == L' ' || *p == L'.')) {
        const wchar_t *q = p;
        while (q < dot && (*q == L' ' || *q == L'.' || *q == L'-'))
            q++;
        if (q < dot && (q - p > 1 || *p == L'.' || file[0] == L'0'))
            file = q;
    }
    for (p = file; p + 2 < dot && !cut; p++)
        if (p > file && p[0] == L' ' && p[1] == L'-' && p[2] == L' ')
            cut = p;
    if (cut) {
        for (p = file; p < cut; p++)
            put(out->artist, SONG_TEXT, &n, *p);
        file = cut + 3;
        n = 0;
    }
    for (p = file; p < dot; p++)
        put(out->title, SONG_TEXT, &n, *p);
    trim(out->artist);
    trim(out->title);
}

/* ------------------------------------------------------------------ tags */

static void from_latin(const unsigned char *p, size_t n, char *out)
{
    size_t k = 0;
    for (size_t i = 0; i < n && p[i]; i++)
        put(out, SONG_TEXT, &k, p[i]);
    out[k] = 0;
    trim(out);
}

static void from_utf8(const unsigned char *p, size_t n, char *out)
{
    size_t k = 0;
    for (size_t i = 0; i < n && p[i];) {
        unsigned c = p[i++], more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        if (more) {
            c &= 0x3Fu >> more;
            while (more-- && i < n && (p[i] & 0xC0) == 0x80)
                c = c << 6 | (p[i++] & 0x3Fu);
        }
        put(out, SONG_TEXT, &k, c);
    }
    out[k] = 0;
    trim(out);
}

static void from_utf16(const unsigned char *p, size_t n, int big, char *out)
{
    size_t k = 0, i = 0;
    if (n >= 2 && ((p[0] == 0xFF && p[1] == 0xFE) || (p[0] == 0xFE && p[1] == 0xFF)))
        big = p[0] == 0xFE, i = 2;
    for (; i + 1 < n; i += 2) {
        unsigned c = big ? (unsigned)p[i] << 8 | p[i + 1] : (unsigned)p[i + 1] << 8 | p[i];
        if (!c)
            break;
        if (c >= 0xDC00 && c < 0xE000) /* the second half of a pair: one "?" for both */
            continue;
        put(out, SONG_TEXT, &k, c);
    }
    out[k] = 0;
    trim(out);
}

static unsigned be32(const unsigned char *p)
{
    return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3];
}

static unsigned le32(const unsigned char *p)
{
    return (unsigned)p[3] << 24 | (unsigned)p[2] << 16 | (unsigned)p[1] << 8 | p[0];
}

static unsigned le16(const unsigned char *p)
{
    return (unsigned)p[1] << 8 | p[0];
}

static unsigned syncsafe(const unsigned char *p)
{
    return (unsigned)(p[0] & 127) << 21 | (unsigned)(p[1] & 127) << 14 | (unsigned)(p[2] & 127) << 7 | (p[3] & 127u);
}

static void id3_text(const unsigned char *p, size_t n, char *out)
{
    if (n < 2)
        return;
    if (p[0] == 0)
        from_latin(p + 1, n - 1, out);
    else if (p[0] == 3)
        from_utf8(p + 1, n - 1, out);
    else if (p[0] <= 2)
        from_utf16(p + 1, n - 1, p[0] == 2, out);
}

static void id3(const unsigned char *p, size_t n, SongName *out)
{
    int v = p[3], old = v == 2;
    size_t end = 10 + (size_t)syncsafe(p + 6), at = 10, head = old ? 6 : 10;
    if (v < 2 || v > 4)
        return;
    if (end > n)
        end = n;
    if (!old && (p[5] & 0x40) && end >= 14) { /* an extended header */
        size_t skip = v == 4 ? syncsafe(p + 10) : (size_t)be32(p + 10) + 4;
        if (skip > end - 10)
            return;
        at += skip;
    }
    while (at + head <= end && p[at]) {
        const unsigned char *f = p + at;
        size_t len = old ? (size_t)f[3] << 16 | (size_t)f[4] << 8 | f[5] : v == 4 ? syncsafe(f + 4) : be32(f + 4);
        if (len > end - at - head)
            return;
        if (!memcmp(f, old ? "TT2" : "TIT2", old ? 3 : 4))
            id3_text(f + head, len, out->title);
        else if (!memcmp(f, old ? "TP1" : "TPE1", old ? 3 : 4))
            id3_text(f + head, len, out->artist);
        at += head + len;
    }
}

static int key_is(const unsigned char *p, size_t n, const char *key)
{
    size_t k = strlen(key);
    if (n < k)
        return 0;
    for (size_t i = 0; i < k; i++)
        if (lower(p[i]) != key[i])
            return 0;
    return 1;
}

static void flac(const unsigned char *p, size_t n, SongName *out)
{
    size_t at = 4;
    while (at + 4 <= n) {
        size_t len = (size_t)p[at + 1] << 16 | (size_t)p[at + 2] << 8 | p[at + 3], end = at + 4 + len;
        if (end > n)
            return;
        if ((p[at] & 127) == 4 && len >= 8) {
            size_t q = at + 4, vendor = le32(p + q);
            unsigned count;
            if (vendor > len - 8)
                return;
            q += 4 + vendor;
            count = le32(p + q);
            q += 4;
            while (count-- && q + 4 <= end) {
                size_t l = le32(p + q);
                q += 4;
                if (l > end - q)
                    return;
                if (key_is(p + q, l, "title="))
                    from_utf8(p + q + 6, l - 6, out->title);
                else if (key_is(p + q, l, "artist="))
                    from_utf8(p + q + 7, l - 7, out->artist);
                q += l;
            }
            return;
        }
        if (p[at] & 128)
            return;
        at = end;
    }
}

static void riff(const unsigned char *p, size_t n, SongName *out)
{
    size_t at = 12;
    while (at + 8 <= n) {
        size_t len = le32(p + at + 4), end;
        if (len > n - at - 8)
            return;
        end = at + 8 + len;
        if (!memcmp(p + at, "LIST", 4) && len >= 4 && !memcmp(p + at + 8, "INFO", 4))
            for (size_t q = at + 12; q + 8 <= end;) {
                size_t l = le32(p + q + 4);
                if (l > end - q - 8)
                    break;
                if (!memcmp(p + q, "INAM", 4))
                    from_utf8(p + q + 8, l, out->title);
                else if (!memcmp(p + q, "IART", 4))
                    from_utf8(p + q + 8, l, out->artist);
                q += 8 + l + (l & 1);
            }
        else if ((!memcmp(p + at, "id3 ", 4) || !memcmp(p + at, "ID3 ", 4)) && len >= 10 && !memcmp(p + at + 8, "ID3", 3))
            id3(p + at + 8, len, out);
        at = end + (len & 1);
    }
}

int songkit_name_from_tags(const unsigned char *p, size_t n, SongName *out)
{
    SongName t;
    memset(&t, 0, sizeof t);
    if (n >= 10 && !memcmp(p, "ID3", 3))
        id3(p, n, &t);
    else if (n >= 8 && !memcmp(p, "fLaC", 4))
        flac(p, n, &t);
    else if (n >= 12 && !memcmp(p, "RIFF", 4) && !memcmp(p + 8, "WAVE", 4))
        riff(p, n, &t);
    if (!t.title[0]) /* an artist alone would go with the file name's title, which may have one too */
        return 0;
    *out = t;
    return 1;
}

void songkit_game_text(const char *in, char *out, size_t cap)
{
    size_t n = 0;
    if (!cap)
        return;
    for (; *in && n + 1 < cap; in++) {
        char c = *in;
        if (c == '$' && in[1]) {
            in++;
            c = ' ';
        }
        if (c == ' ' && (!n || out[n - 1] == ' '))
            continue;
        out[n++] = c;
    }
    while (n && out[n - 1] == ' ')
        n--;
    out[n] = 0;
}

/* ------------------------------------------------------------------ sound */

int songkit_wav(const unsigned char *p, size_t n, unsigned long long file_size, SongWav *w)
{
    size_t at = 12;
    memset(w, 0, sizeof *w);
    if (n < 12 || memcmp(p, "RIFF", 4) || memcmp(p + 8, "WAVE", 4))
        return 0;
    while (at + 8 <= n) {
        size_t len = le32(p + at + 4);
        if (!memcmp(p + at, "fmt ", 4) && len >= 16 && at + 8 + 16 <= n) {
            const unsigned char *f = p + at + 8;
            unsigned tag = le16(f);
            if (tag == 0xFFFE && len >= 26 && at + 8 + 26 <= n) /* extensible: the real one is in its GUID */
                tag = le16(f + 24);
            w->channels = le16(f + 2);
            w->rate = le32(f + 4);
            w->align = le16(f + 12);
            w->bits = le16(f + 14);
            w->is_float = tag == 3;
            if ((tag != 1 && tag != 3) || !w->channels || w->channels > 8 || w->rate < 8000 || w->rate > 192000 ||
                (w->is_float ? w->bits != 32 : w->bits != 8 && w->bits != 16 && w->bits != 24 && w->bits != 32) ||
                w->align != w->channels * w->bits / 8)
                return 0;
        }
        else if (!memcmp(p + at, "data", 4)) {
            unsigned long long left;
            if (!w->channels || at + 8 >= file_size)
                return 0;
            left = file_size - (at + 8);
            w->data = (unsigned)(at + 8);
            w->bytes = len && len < left ? len : left; /* some writers leave the size at 0 or at its most */
            w->bytes -= w->bytes % w->align;
            return w->bytes > 0;
        }
        if (len > n - at - 8)
            return 0;
        at += 8 + len + (len & 1);
    }
    return 0;
}

static float sample(const SongWav *w, const unsigned char *p)
{
    if (w->is_float) {
        float f;
        memcpy(&f, p, 4);
        return f > -8.0f && f < 8.0f ? f : 0.0f; /* not a number too */
    }
    switch (w->bits) {
    case 8:
        return ((int)p[0] - 128) / 128.0f;
    case 16:
        return (short)le16(p) / 32768.0f;
    case 24:
        return (int)((unsigned)p[0] << 8 | (unsigned)p[1] << 16 | (unsigned)p[2] << 24) / 2147483648.0f;
    default:
        return (int)le32(p) / 2147483648.0f;
    }
}

void songkit_to_stereo(const SongWav *w, const unsigned char *in, unsigned frames, float *out)
{
    for (unsigned i = 0; i < frames; i++, in += w->align) {
        out[2 * i] = sample(w, in);
        out[2 * i + 1] = w->channels > 1 ? sample(w, in + w->bits / 8) : out[2 * i];
    }
}

unsigned songkit_resample_max(unsigned n, unsigned from, unsigned to)
{
    return (unsigned)((unsigned long long)n * to / from) + 2;
}

unsigned songkit_resample(SongResample *s, const float *in, unsigned n, unsigned from, unsigned to, float *out)
{
    double step = (double)from / to;
    unsigned k = 0;
    for (unsigned i = 0; i < n; i++) {
        memmove(s->h[0], s->h[1], sizeof s->h[0] * 3);
        s->h[3][0] = in[2 * i];
        s->h[3][1] = in[2 * i + 1];
        for (; s->pos < 1.0; s->pos += step, k++) {
            float t = (float)s->pos;
            for (int c = 0; c < 2; c++) {
                float a = s->h[0][c], b = s->h[1][c], d = s->h[2][c], e = s->h[3][c];
                out[2 * k + c] = b + 0.5f * t * (d - a + t * (2 * a - 5 * b + 4 * d - e + t * (3 * (b - d) + e - a)));
            }
        }
        s->pos -= 1.0;
    }
    return k;
}

float songkit_gain(const float *mean_square, int n, float peak)
{
    const float game = 0.0794f; /* -11 dB, as a mean square */
    float most = 0.0f, sum = 0.0f, gain;
    int count = 0;
    for (int i = 0; i < n; i++)
        most = mean_square[i] > most ? mean_square[i] : most;
    if (most < 1e-7f)
        return 1.0f;
    for (int i = 0; i < n; i++)
        if (mean_square[i] >= most * 0.05f) /* 13 dB below the loudest */
            sum += mean_square[i], count++;
    gain = sqrtf(game * (float)count / sum);
    if (gain > 1.0f && gain * peak > 1.6f) /* the game plays its music at 0.6 */
        gain = 1.6f / peak > 1.0f ? 1.6f / peak : 1.0f;
    return gain < 0.3f ? 0.3f : gain > 3.0f ? 3.0f : gain;
}

void songkit_shuffle(int *order, int n, int last, unsigned *seed)
{
    for (int i = 0; i < n; i++)
        order[i] = i;
    for (int i = n - 1; i > 0; i--) {
        int k, t;
        *seed = *seed * 1664525u + 1013904223u;
        k = (int)((*seed >> 8) % (unsigned)(i + 1));
        t = order[i], order[i] = order[k], order[k] = t;
    }
    if (n > 1 && order[0] == last)
        order[0] = order[n - 1], order[n - 1] = last;
}

/* ------------------------------------------------------------------ the game's own songs */

/* In the order of the game's list of titles (0x22BC50) and artists (0x22BCC8), which is also its file list's order. */
enum {
    HUMMING, AISLE10, ANSWER, BABY_T, BIRTHDAY, BOKFRESH, BOUNCE, BUTTERFLY, CONCEPT, DEALER, FUTURE, INTENT, KOTO,
    LATCHULA, LETMOM, LOVELOVE, MIC, MODEL, OLDIES, POOMPOOM, ROCKITON, SCRAPPY, SNEAKMAN, VICTORY, WHATABOUT, PATHETIC,
    LIKEIT, SWEET, THATS, GRACE
};
static const char *const SONG_FILE[SONGS_IN_GAME] = {
    "g_park",   "aisle10",  "answer",  "baby_t",  "birthday", "bokfresh", "bounce",   "buttrfly", "concept",  "dealer",
    "future",   "intent",   "koto",    "latchula", "letmom",  "lovelove", "mic",      "model",    "oldies",   "poompoom",
    "rockiton", "scrappy",  "sneakman", "victory", "whatbout", "pathetic", "likeit",   "sweet",    "thats",    "grace"};

/* The areas' long sets: when each song starts, in seconds, and where the set loops. Measured by finding the single songs'
 * recordings in them (2026-12-30), to about 2 s; a song mixed in over the last one counts from where it's the louder. */
static const struct {
    const char *file;
    float loop_from, loop_to;
    struct {
        short at;
        signed char song;
    } cue[8];
    int n;
} SETS[] = {
    {"s_set_01a", 7.4f, 1461.7f,
     {{0, DEALER}, {202, LOVELOVE}, {444, LETMOM}, {654, BUTTERFLY}, {854, WHATABOUT}, {1063, ROCKITON}}, 6},
    {"s_set_01b", 7.4f, 1461.7f,
     {{0, BUTTERFLY}, {210, WHATABOUT}, {419, ROCKITON}, {821, DEALER}, {1013, LOVELOVE}, {1254, LETMOM}}, 6},
    {"s_set_02a", 7.4f, 1473.8f,
     {{0, INTENT}, {176, POOMPOOM}, {367, AISLE10}, {574, MIC}, {753, OLDIES}, {936, BIRTHDAY}, {1099, LIKEIT}, {1275, SWEET}}, 8},
    {"s_set_02b", 7.4f, 1473.8f,
     {{0, OLDIES}, {190, BIRTHDAY}, {353, LIKEIT}, {528, SWEET}, {727, INTENT}, {896, POOMPOOM}, {1087, AISLE10}, {1294, MIC}}, 8},
    {"s_set_03a", 7.4f, 1127.4f,
     {{0, SNEAKMAN}, {217, PATHETIC}, {435, FUTURE}, {670, LIKEIT}, {833, LETMOM}, {1023, BABY_T}}, 6},
    {"s_set_03b", 7.4f, 1127.4f,
     {{0, LIKEIT}, {173, LETMOM}, {363, BABY_T}, {467, SNEAKMAN}, {684, PATHETIC}, {895, FUTURE}}, 6},
    {"s_set_05a", 7.4f, 1366.5f,
     {{0, BABY_T}, {102, MODEL}, {264, THATS}, {474, LIKEIT}, {645, SWEET}, {823, BIRTHDAY}, {982, BOUNCE}, {1174, OLDIES}}, 8},
    {"s_set_05b", 7.4f, 1366.5f,
     {{0, SWEET}, {185, BIRTHDAY}, {344, BOUNCE}, {536, OLDIES}, {728, BABY_T}, {824, MODEL}, {985, THATS}, {1196, LIKEIT}}, 8},
    {"s_set_06", 14.8f, 663.1f, {{0, LATCHULA}, {244, BOKFRESH}, {459, POOMPOOM}}, 3},
    {"set_06", 7.6f, 655.9f, {{0, LATCHULA}, {237, BOKFRESH}, {452, POOMPOOM}}, 3},
    {"set_04", 14.9f, 1188.1f,
     {{0, SCRAPPY}, {163, KOTO}, {285, MIC}, {461, BOUNCE}, {714, ANSWER}, {967, AISLE10}}, 6},
    {"s_set_07a", 7.4f, 1480.2f,
     {{0, PATHETIC}, {227, WHATABOUT}, {470, BUTTERFLY}, {674, SNEAKMAN}, {915, FUTURE}, {1089, ROCKITON}}, 6},
    {"s_set_07b", 7.4f, 1480.2f,
     {{0, SNEAKMAN}, {247, FUTURE}, {422, ROCKITON}, {823, PATHETIC}, {1030, WHATABOUT}, {1274, BUTTERFLY}}, 6},
    {"s_set_08a", 7.4f, 1406.7f,
     {{0, CONCEPT}, {216, MODEL}, {368, KOTO}, {494, THATS}, {725, FUTURE}, {952, BOKFRESH}, {1162, LATCHULA}}, 7},
    {"s_set_08b", 7.4f, 1406.7f,
     {{0, FUTURE}, {233, BOKFRESH}, {444, LATCHULA}, {689, CONCEPT}, {898, MODEL}, {1049, KOTO}, {1176, THATS}}, 7},
    {"s_set_09a", 7.4f, 1554.7f,
     {{0, DEALER}, {199, PATHETIC}, {409, SNEAKMAN}, {609, BUTTERFLY}, {824, LOVELOVE}, {1031, SCRAPPY}, {1168, INTENT}, {1330, CONCEPT}}, 8},
    {"s_set_09b", 7.4f, 1554.7f,
     {{0, LOVELOVE}, {225, SCRAPPY}, {362, INTENT}, {524, CONCEPT}, {748, DEALER}, {940, PATHETIC}, {1150, SNEAKMAN}, {1350, BUTTERFLY}}, 8},
};

int songkit_playing(const char *path, double t, double *start)
{
    char name[16];
    *start = 0;
    if (!bgm_name(path, name))
        return -1;
    for (int i = 0; i < SONGS_IN_GAME; i++)
        if (!strcmp(name, SONG_FILE[i]))
            return i;
    for (int i = 0; i < (int)(sizeof SETS / sizeof SETS[0]); i++) {
        int k;
        if (strcmp(name, SETS[i].file))
            continue;
        while (t >= SETS[i].loop_to)
            t -= SETS[i].loop_to - SETS[i].loop_from;
        for (k = SETS[i].n - 1; k > 0 && t < SETS[i].cue[k].at; k--)
            ;
        *start = SETS[i].cue[k].at;
        return SETS[i].cue[k].song;
    }
    return -1;
}
