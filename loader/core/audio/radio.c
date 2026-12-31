/* ReJet Radio (radio.h): finds the songs, reads them ahead on a thread of its own and hands them to the mixer.
 * WAV files are read here; the rest (mp3, m4a, flac, wma...) by Windows' own decoders (Media Foundation), loaded only when
 * needed so that ReJet starts on a Windows without them. */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <shellapi.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "radio.h"
#include "songkit.h"
#include "dsound.h"
#include "datadir.h"
#include "disc.h"
#include "kernel.h"
#include "settings.h"
#include "ui/menu.h"

#define RATE 48000u
#define RING (RATE * 2) /* frames read ahead: two seconds */
#define BLOCK 4096      /* frames read from a file at a time */
#define MAX_SONGS 4000
#define MAX_DEPTH 4
#define MARKS 8

/* The ring: the reader's thread moves g_head, the mixer g_tail; both only ever count up. */
static float g_ring[RING * 2];
static volatile LONG64 g_head, g_tail;
static volatile LONG g_ready;   /* there is something to hear: set by the reader, cleared when it has no song left */
static volatile LONG g_skip;    /* "Next song" was pressed */
static volatile LONG g_count = -1;
static LONG g_started;
static HANDLE g_wake;

/* Where songs start in the ring, so that a name changes when its song is heard, not when it is read. */
static CRITICAL_SECTION g_lock; /* the marks, g_playing, and the tail; only ever held for a moment */
static struct Mark {
    LONG64 at;
    SongName name;
} g_marks[MARKS];
static int g_nmarks;
static SongName g_playing;
static volatile LONG g_seq;
static INIT_ONCE g_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK init_once(INIT_ONCE *once, void *param, void **ctx)
{
    (void)once, (void)param, (void)ctx;
    InitializeCriticalSection(&g_lock);
    return TRUE;
}

/* ------------------------------------------------------------------ the mixer's side */

int radio_on_air(void)
{
    return g_settings.radio && g_ready;
}

void radio_mix(float *out, unsigned frames, float from, float to)
{
    LONG64 tail, left;
    unsigned n;
    EnterCriticalSection(&g_lock);
    tail = g_tail, left = InterlockedCompareExchange64(&g_head, 0, 0) - tail;
    n = left < frames ? (unsigned)left : frames;
    for (unsigned i = 0; i < n; i++) {
        const float *s = g_ring + (size_t)((tail + i) % RING) * 2;
        float g = from + (to - from) * (float)i / (float)frames;
        out[2 * i] += s[0] * g;
        out[2 * i + 1] += s[1] * g;
    }
    InterlockedExchange64(&g_tail, tail + n);
    LeaveCriticalSection(&g_lock);
}

/* ------------------------------------------------------------------ the folder */

typedef struct Library {
    WCHAR **path;
    int n;
} Library;

static const WCHAR *folder(void)
{
    static WCHAR dir[MAX_PATH];
    if (!dir[0])
        swprintf(dir, MAX_PATH, L"%ls\\music", datadir());
    CreateDirectoryW(datadir(), NULL); /* each time: it may have been removed since */
    CreateDirectoryW(dir, NULL);
    return dir;
}

const char *radio_folder_label(void)
{
    return datadir_portable() ? "data\\music, beside ReJet.exe" : "%LOCALAPPDATA%\\rejet\\music";
}

int radio_open_folder(void)
{
    INT_PTR r = (INT_PTR)ShellExecuteW(NULL, L"explore", folder(), NULL, NULL, SW_SHOWNORMAL);
    if (r <= 32)
        r = (INT_PTR)ShellExecuteW(NULL, NULL, L"explorer.exe", folder(), NULL, SW_SHOWNORMAL);
    log_printf("radio: open the folder %ls: %s\n", folder(), r > 32 ? "done" : "failed");
    return r > 32;
}

static void add_folder(Library *lib, const WCHAR *dir, int depth)
{
    WCHAR path[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    if (swprintf(path, MAX_PATH, L"%ls\\*", dir) < 0 || (h = FindFirstFileW(path, &fd)) == INVALID_HANDLE_VALUE)
        return;
    do {
        if (fd.cFileName[0] == L'.' || swprintf(path, MAX_PATH, L"%ls\\%ls", dir, fd.cFileName) < 0)
            continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (depth < MAX_DEPTH && !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
                add_folder(lib, path, depth + 1);
        }
        else if (songkit_is_audio(fd.cFileName) && lib->n < MAX_SONGS && (lib->path[lib->n] = _wcsdup(path)) != NULL)
            lib->n++;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static int by_path(const void *a, const void *b)
{
    return _wcsicmp(*(WCHAR *const *)a, *(WCHAR *const *)b);
}

static void clear(Library *lib)
{
    for (int i = 0; i < lib->n; i++)
        free(lib->path[i]);
    lib->n = 0;
}

/* Look again. Returns 1 if the songs aren't the same ones as before. */
static int look(Library *lib)
{
    static WCHAR *a[MAX_SONGS], *b[MAX_SONGS];
    Library now;
    int same;
    if (!lib->path)
        lib->path = a;
    now.path = lib->path == a ? b : a;
    now.n = 0;
    add_folder(&now, folder(), 0);
    qsort(now.path, (size_t)now.n, sizeof now.path[0], by_path);
    same = now.n == lib->n;
    for (int i = 0; same && i < now.n; i++)
        same = !wcscmp(now.path[i], lib->path[i]);
    clear(lib);
    *lib = now;
    InterlockedExchange(&g_count, now.n);
    return !same;
}

/* ------------------------------------------------------------------ reading a song */

typedef struct Song {
    SongWav fmt;
    HANDLE file; /* a WAV */
    unsigned long long left;
    IMFSourceReader *mf; /* anything else */
    float gain;          /* to be as loud as the game's own songs */
} Song;

static HRESULT(WINAPI *p_startup)(ULONG, DWORD);
static HRESULT(WINAPI *p_media_type)(IMFMediaType **);
static HRESULT(WINAPI *p_reader)(LPCWSTR, IMFAttributes *, IMFSourceReader **);

static int mf_ready(void)
{
    static int state; /* 1 yes, -1 no */
    if (!state) {
        HMODULE plat = LoadLibraryExW(L"mfplat.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32),
                rw = LoadLibraryExW(L"mfreadwrite.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
        state = -1;
        if (plat && rw) {
            *(FARPROC *)&p_startup = GetProcAddress(plat, "MFStartup");
            *(FARPROC *)&p_media_type = GetProcAddress(plat, "MFCreateMediaType");
            *(FARPROC *)&p_reader = GetProcAddress(rw, "MFCreateSourceReaderFromURL");
            if (p_startup && p_media_type && p_reader && SUCCEEDED(p_startup(MF_VERSION, MFSTARTUP_LITE)))
                state = 1;
        }
        if (state < 0)
            log_printf("radio: this Windows has no media decoders: only WAV files will play\n");
    }
    return state > 0;
}

static int open_mf(Song *s, const WCHAR *path)
{
    IMFMediaType *want = NULL, *got = NULL;
    UINT32 v = 0;
    HRESULT hr;
    if (!mf_ready())
        return 0;
    hr = p_reader(path, NULL, &s->mf);
    if (SUCCEEDED(hr))
        hr = p_media_type(&want);
    if (SUCCEEDED(hr)) {
        IMFMediaType_SetGUID(want, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
        IMFMediaType_SetGUID(want, &MF_MT_SUBTYPE, &MFAudioFormat_PCM);
        IMFSourceReader_SetStreamSelection(s->mf, (DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE); /* not a cover picture */
        IMFSourceReader_SetStreamSelection(s->mf, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, TRUE);
        hr = IMFSourceReader_SetCurrentMediaType(s->mf, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, NULL, want);
    }
    if (SUCCEEDED(hr))
        hr = IMFSourceReader_GetCurrentMediaType(s->mf, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, &got);
    if (SUCCEEDED(hr)) {
        IMFMediaType_GetUINT32(got, &MF_MT_AUDIO_NUM_CHANNELS, &v), s->fmt.channels = v;
        v = 0, IMFMediaType_GetUINT32(got, &MF_MT_AUDIO_SAMPLES_PER_SECOND, &v), s->fmt.rate = v;
        v = 16, IMFMediaType_GetUINT32(got, &MF_MT_AUDIO_BITS_PER_SAMPLE, &v), s->fmt.bits = v;
        s->fmt.align = s->fmt.channels * s->fmt.bits / 8;
        if (!s->fmt.channels || s->fmt.channels > 8 || s->fmt.rate < 8000 || s->fmt.rate > 192000 ||
            (s->fmt.bits != 8 && s->fmt.bits != 16 && s->fmt.bits != 24 && s->fmt.bits != 32))
            hr = E_FAIL;
    }
    if (want)
        IMFMediaType_Release(want);
    if (got)
        IMFMediaType_Release(got);
    if (FAILED(hr))
        log_printf("radio: can't play it (%08lX)\n", hr);
    return SUCCEEDED(hr);
}

static void song_close(Song *s)
{
    if (s->file && s->file != INVALID_HANDLE_VALUE)
        CloseHandle(s->file);
    if (s->mf)
        IMFSourceReader_Release(s->mf);
    memset(s, 0, sizeof *s);
}

static int song_open(Song *s, const WCHAR *path, SongName *name)
{
    enum { HEAD = 1 << 20 }; /* enough for the tags in front of a cover picture, and most behind one */
    unsigned char *head = (unsigned char *)malloc(HEAD);
    DWORD got = 0;
    LARGE_INTEGER size = {0};
    int wav = 0, ok;
    memset(s, 0, sizeof *s);
    songkit_name_from_file(path, name);
    s->file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    ok = head && s->file != INVALID_HANDLE_VALUE && GetFileSizeEx(s->file, &size) && ReadFile(s->file, head, HEAD, &got, NULL);
    if (ok) {
        songkit_name_from_tags(head, got, name);
        wav = songkit_wav(head, got, (unsigned long long)size.QuadPart, &s->fmt);
    }
    free(head);
    if (ok && wav) {
        LARGE_INTEGER at;
        at.QuadPart = s->fmt.data;
        s->left = s->fmt.bytes;
        ok = SetFilePointerEx(s->file, at, NULL, FILE_BEGIN);
    }
    else if (ok) {
        CloseHandle(s->file);
        s->file = NULL;
        ok = open_mf(s, path);
    }
    if (!ok)
        song_close(s);
    return ok;
}

/* A stretch of the song for song_level: how loud, and its peak. */
static int probe(Song *s, float *mean_square, float *peak)
{
    static unsigned char in[BLOCK * 32];
    static float st[BLOCK * 2];
    double sum = 0.0;
    unsigned total = 0;
    while (total < s->fmt.rate / 3) {
        const unsigned char *p = in;
        IMFSample *sample = NULL;
        IMFMediaBuffer *buf = NULL;
        DWORD flags = 0, len = 0;
        if (s->mf) {
            BYTE *q = NULL;
            if (FAILED(IMFSourceReader_ReadSample(s->mf, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, NULL, &flags, NULL, &sample)) ||
                (flags & (MF_SOURCE_READERF_ENDOFSTREAM | MF_SOURCE_READERF_ERROR)) || !sample ||
                FAILED(IMFSample_ConvertToContiguousBuffer(sample, &buf)) || FAILED(IMFMediaBuffer_Lock(buf, &q, NULL, &len)))
                len = 0;
            p = q;
        }
        else if (!ReadFile(s->file, in, BLOCK * s->fmt.align, &len, NULL))
            len = 0;
        for (unsigned left = len / s->fmt.align; left;) {
            unsigned n = left < BLOCK ? left : BLOCK;
            songkit_to_stereo(&s->fmt, p, n, st);
            for (unsigned i = 0; i < n * 2; i++) {
                float v = st[i] < 0.0f ? -st[i] : st[i];
                sum += (double)v * v;
                *peak = v > *peak ? v : *peak;
            }
            total += n, left -= n, p += (size_t)n * s->fmt.align;
        }
        if (buf && len)
            IMFMediaBuffer_Unlock(buf);
        if (buf)
            IMFMediaBuffer_Release(buf);
        if (sample)
            IMFSample_Release(sample);
        if (!len)
            break;
    }
    *mean_square = total ? (float)(sum / total / 2) : 0.0f;
    return total > 0;
}

/* How much louder or quieter to play a song, from ten stretches across it. It's opened again for that, so that the one
 * being played always starts at its first sample. */
static float song_level(const WCHAR *path)
{
    static const GUID any = {0}; /* the time format: 100 ns units */
    Song s;
    SongName name;
    float ms[10], peak = 0.0f;
    int n = 0;
    LONGLONG length = 0;
    if (!song_open(&s, path, &name))
        return 1.0f;
    if (s.mf) {
        PROPVARIANT v;
        memset(&v, 0, sizeof v);
        if (SUCCEEDED(IMFSourceReader_GetPresentationAttribute(s.mf, (DWORD)MF_SOURCE_READER_MEDIASOURCE, &MF_PD_DURATION, &v)) && v.vt == VT_UI8)
            length = (LONGLONG)v.uhVal.QuadPart;
    }
    for (int i = 0; i < 10; i++) {
        if (s.mf) {
            PROPVARIANT v;
            memset(&v, 0, sizeof v);
            v.vt = VT_I8;
            v.hVal.QuadPart = length / 20 * (2 * i + 1);
            if (!length || FAILED(IMFSourceReader_SetCurrentPosition(s.mf, &any, &v)))
                break;
        }
        else {
            LARGE_INTEGER to;
            to.QuadPart = s.fmt.data + (LONGLONG)(s.fmt.bytes / s.fmt.align / 20 * (unsigned)(2 * i + 1)) * s.fmt.align;
            if (!SetFilePointerEx(s.file, to, NULL, FILE_BEGIN))
                break;
        }
        if (probe(&s, &ms[n], &peak))
            n++;
    }
    song_close(&s);
    return songkit_gain(ms, n, peak);
}

/* The mixer has reached a song's start: it's the one playing. */
static void turn_marks(void)
{
    LONG64 tail = InterlockedCompareExchange64(&g_tail, 0, 0);
    EnterCriticalSection(&g_lock);
    while (g_nmarks && tail > g_marks[0].at) {
        g_playing = g_marks[0].name;
        memmove(g_marks, g_marks + 1, sizeof g_marks[0] * (size_t)--g_nmarks);
        InterlockedIncrement(&g_seq);
    }
    LeaveCriticalSection(&g_lock);
}

/* Room in the ring for `frames`, waiting for the mixer to make it. 0: give the song up (skipped, or the radio is off). */
static int wait_room(unsigned frames)
{
    while (g_head - InterlockedCompareExchange64(&g_tail, 0, 0) + frames > RING) {
        if (g_skip || !g_settings.radio)
            return 0;
        turn_marks();
        WaitForSingleObject(g_wake, 20);
    }
    return !g_skip;
}

/* A block of the song, resampled, into the ring. */
static int put_block(const Song *s, SongResample *rs, const unsigned char *in, unsigned frames)
{
    static float st[BLOCK * 2], out[(BLOCK * 6 + 8) * 2]; /* from 8 kHz, six for one */
    while (frames) {
        unsigned n = frames < BLOCK ? frames : BLOCK, k;
        LONG64 head;
        songkit_to_stereo(&s->fmt, in, n, st);
        k = songkit_resample(rs, st, n, s->fmt.rate, RATE, out);
        if (!wait_room(k))
            return 0;
        head = g_head;
        for (unsigned i = 0; i < k; i++) {
            float *to = g_ring + (size_t)((head + i) % RING) * 2;
            to[0] = out[2 * i] * s->gain;
            to[1] = out[2 * i + 1] * s->gain;
        }
        InterlockedExchange64(&g_head, head + k);
        in += (size_t)n * s->fmt.align;
        frames -= n;
    }
    return 1;
}

/* The next stretch of the song into the ring. 0: it's over. */
static int song_step(Song *s, SongResample *rs, int *heard)
{
    if (s->mf) {
        IMFSample *sample = NULL;
        IMFMediaBuffer *buf = NULL;
        BYTE *p;
        DWORD flags = 0, len = 0;
        int more = 1;
        if (FAILED(IMFSourceReader_ReadSample(s->mf, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, NULL, &flags, NULL, &sample)) ||
            (flags & (MF_SOURCE_READERF_ENDOFSTREAM | MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED)))
            more = 0;
        if (more && sample && SUCCEEDED(IMFSample_ConvertToContiguousBuffer(sample, &buf))) {
            if (SUCCEEDED(IMFMediaBuffer_Lock(buf, &p, NULL, &len))) {
                more = put_block(s, rs, p, len / s->fmt.align);
                *heard |= len > 0;
                IMFMediaBuffer_Unlock(buf);
            }
            IMFMediaBuffer_Release(buf);
        }
        if (sample)
            IMFSample_Release(sample);
        return more;
    }
    {
        static unsigned char in[BLOCK * 32]; /* eight channels of 32 bits */
        DWORD want = BLOCK * s->fmt.align, got = 0;
        if (want > s->left)
            want = (DWORD)s->left;
        if (!want || !ReadFile(s->file, in, want, &got, NULL) || got < s->fmt.align)
            return 0;
        s->left -= got;
        *heard = 1;
        return put_block(s, rs, in, got / s->fmt.align);
    }
}

/* ------------------------------------------------------------------ the station */

/* What was read ahead is dropped, so "Next song" is heard at once. */
static void drop_ahead(void)
{
    EnterCriticalSection(&g_lock);
    g_nmarks = 0;
    InterlockedExchange64(&g_tail, g_head);
    LeaveCriticalSection(&g_lock);
}

static DWORD WINAPI station(void *arg)
{
    static int order[MAX_SONGS];
    Library lib = {0};
    WCHAR *last = NULL;
    unsigned seed = GetTickCount() ^ GetCurrentProcessId() << 12;
    int at = 0, n = 0, shuffled = -1, failed = 0;
    (void)arg;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    for (;;) {
        Song song;
        SongName name;
        SongResample rs;
        int heard = 0, i, now = -1, changed;
        if (!g_settings.radio) {
            WaitForSingleObject(g_wake, 1000);
            continue;
        }
        changed = failed && failed < n ? 0 : look(&lib); /* not after every song it can't play */
        if (changed || shuffled != g_settings.radio_shuffle || at >= n) {
            for (i = 0; last && i < lib.n; i++)
                if (!_wcsicmp(lib.path[i], last))
                    now = i;
            if (changed)
                log_printf("radio: %d songs in the music folder\n", lib.n), failed = 0;
            n = lib.n;
            shuffled = g_settings.radio_shuffle;
            if (shuffled)
                songkit_shuffle(order, n, now, &seed), at = 0;
            else {
                for (i = 0; i < n; i++)
                    order[i] = i;
                at = now >= 0 && now + 1 < n ? now + 1 : 0;
            }
        }
        if (!n || failed >= n) { /* nothing it can play: the game's own music is back until the folder changes */
            if (g_head == g_tail)
                InterlockedExchange(&g_ready, 0);
            InterlockedExchange(&g_skip, 0);
            turn_marks();
            WaitForSingleObject(g_wake, 2000);
            continue;
        }
        i = order[at++];
        free(last);
        last = _wcsdup(lib.path[i]);
        if (!song_open(&song, lib.path[i], &name)) {
            failed++;
            log_printf("radio: skipped %ls\n", wcsrchr(lib.path[i], L'\\') + 1);
            continue;
        }
        song.gain = song_level(lib.path[i]);
        log_printf("radio: song %d of %d, played at %.2f\n", at, n, song.gain);
        memset(&rs, 0, sizeof rs);
        EnterCriticalSection(&g_lock);
        if (g_nmarks < MARKS) {
            g_marks[g_nmarks].at = g_head;
            g_marks[g_nmarks++].name = name;
        }
        LeaveCriticalSection(&g_lock);
        while (g_settings.radio && song_step(&song, &rs, &heard)) {
            if (heard)
                InterlockedExchange(&g_ready, 1);
            turn_marks();
        }
        song_close(&song);
        failed = heard ? 0 : failed + 1;
        if (!g_settings.radio)
            InterlockedExchange(&g_ready, 0);
        if (InterlockedExchange(&g_skip, 0) || !g_settings.radio)
            drop_ahead();
    }
}

void radio_changed(void)
{
    if (g_settings.radio && !InterlockedExchange(&g_started, 1)) {
        HANDLE t;
        InitOnceExecuteOnce(&g_once, init_once, NULL, NULL);
        g_wake = CreateEventW(NULL, FALSE, FALSE, NULL);
        if ((t = CreateThread(NULL, 0, station, NULL, 0, NULL)) != NULL)
            CloseHandle(t);
    }
    if (g_wake)
        SetEvent(g_wake);
}

void radio_next(void)
{
    if (!radio_on_air())
        return;
    InterlockedExchange(&g_skip, 1);
    SetEvent(g_wake);
}

int radio_songs(void)
{
    return g_started ? g_count : -1;
}

/* ------------------------------------------------------------------ what is playing */

void radio_now(RadioNow *out)
{
    static RadioNow now;
    static LONG own_seq;
    static int game_song = -1;
    static double game_start;
    static char game_file[64];
    char file[64];
    double seconds, start;
    int muted;
    if (dsound_song_now(file, sizeof file, &seconds, &muted)) {
        if (muted) {
            LONG seq = g_seq;
            game_song = -1;
            if (seq > 0 && seq != own_seq) {
                own_seq = seq;
                EnterCriticalSection(&g_lock);
                memcpy(now.title, g_playing.title, sizeof now.title);
                memcpy(now.artist, g_playing.artist, sizeof now.artist);
                LeaveCriticalSection(&g_lock);
                now.own = 1;
                now.seq++;
            }
        }
        else {
            int song = songkit_playing(file, seconds, &start);
            if (song >= 0 && (song != game_song || start != game_start || strcmp(file, game_file))) {
                const char *const *titles = (const char *const *)GA(0x0022BC50u), *const *artists = (const char *const *)GA(0x0022BCC8u);
                songkit_game_text(titles[song], now.title, sizeof now.title);
                songkit_game_text(artists[song], now.artist, sizeof now.artist);
                game_song = song;
                game_start = start;
                strncpy_s(game_file, sizeof game_file, file, _TRUNCATE);
                now.own = 0;
                now.seq++;
                own_seq = -1; /* back to the player's: say its name again */
                log_printf("radio: the game plays \"%s\" (%.0f s into %s)\n", now.title, seconds, file);
            }
        }
    }
    *out = now;
}
