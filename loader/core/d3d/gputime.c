/* When the graphics card finishes each frame: logs\gpu_<date and time>.csv, a row a frame, with REJET_PERFLOG=1.
 *
 * The frame profiler (perf.c) sees when a frame is handed to Windows, not when it can be shown: Present returns at once
 * and the card finishes the frame later, by an amount that changes with its clock and the scene. The compositor takes
 * the newest finished frame at each refresh, so on a 240 Hz display a frame finishing 1 ms either side of that moment
 * is on screen for 3 or 5 refreshes instead of 4, with every Present on time. Timestamp queries give the moment without
 * waiting for the card; they are matched to QPC once at the start and once a minute (that waits for the card, a few
 * milliseconds; the row says so). */
#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <stdio.h>

#include "d3d/gputime.h"
#include "env.h"
#include "kernel.h"

#define RING 16
#define CALIBRATE_EVERY 3600

typedef struct GpuFrame {
    IDirect3DQuery9 *start, *end; /* after the previous present; after this one (its copy to the window included) */
    unsigned long frame;
    double due, period, vblank;
    LONGLONG present, returned;
    int pending, calibrated;
} GpuFrame;

static GpuFrame g_ring[RING];
static IDirect3DQuery9 *g_event;
static int g_on = -1;
static unsigned g_head, g_tail; /* next to issue, oldest not read */
static double g_scale, g_offset, g_qpf; /* QPC = timestamp x scale + offset */
static LONGLONG g_t0;
static FILE *g_csv;

static LONGLONG qpc(void)
{
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return c.QuadPart;
}

/* Waits for the query's data (at most half a second). */
static int wait_data(IDirect3DQuery9 *q, void *out, DWORD size)
{
    LONGLONG until = qpc() + (LONGLONG)(g_qpf / 2);
    HRESULT hr;
    while ((hr = IDirect3DQuery9_GetData(q, out, size, D3DGETDATA_FLUSH)) == S_FALSE)
        if (qpc() > until)
            return 0;
    return hr == S_OK;
}

/* The smallest gap over a few tries: a try can only see the timestamp late. */
static void calibrate(IDirect3DDevice9Ex *dev)
{
    IDirect3DQuery9 *ts = NULL;
    double best = 0;
    int n = 0;
    if (FAILED(IDirect3DDevice9Ex_CreateQuery(dev, D3DQUERYTYPE_TIMESTAMP, &ts)))
        return;
    for (int i = 0; i < 8; i++) {
        UINT64 t = 0;
        BOOL done = FALSE;
        double gap;
        LONGLONG seen;
        IDirect3DQuery9_Issue(ts, D3DISSUE_END);
        IDirect3DQuery9_Issue(g_event, D3DISSUE_END);
        if (!wait_data(g_event, &done, sizeof done))
            break;
        seen = qpc();
        if (!wait_data(ts, &t, sizeof t))
            break;
        gap = (double)seen - (double)t * g_scale;
        if (!n++ || gap < best)
            best = gap;
    }
    if (n) {
        if (g_offset != 0)
            log_printf("gpu: clock matched again, moved %.3f ms\n", (best - g_offset) * 1000 / g_qpf);
        g_offset = best;
    }
    IDirect3DQuery9_Release(ts);
}

static void open_log(IDirect3DDevice9Ex *dev)
{
    char path[MAX_PATH];
    SYSTEMTIME t;
    LARGE_INTEGER f;
    IDirect3DQuery9 *freq = NULL;
    UINT64 hz = 0;
    g_on = 0;
    if (env_long("REJET_PERFLOG", 0) == 0)
        return;
    QueryPerformanceFrequency(&f);
    g_qpf = (double)f.QuadPart;
    if (SUCCEEDED(IDirect3DDevice9Ex_CreateQuery(dev, D3DQUERYTYPE_TIMESTAMPFREQ, &freq))) {
        IDirect3DQuery9_Issue(freq, D3DISSUE_END);
        wait_data(freq, &hz, sizeof hz);
        IDirect3DQuery9_Release(freq);
    }
    if (!hz || FAILED(IDirect3DDevice9Ex_CreateQuery(dev, D3DQUERYTYPE_EVENT, &g_event))) {
        log_printf("gpu: no timestamps on this graphics card\n");
        return;
    }
    for (int i = 0; i < RING; i++)
        if (FAILED(IDirect3DDevice9Ex_CreateQuery(dev, D3DQUERYTYPE_TIMESTAMP, &g_ring[i].start)) ||
            FAILED(IDirect3DDevice9Ex_CreateQuery(dev, D3DQUERYTYPE_TIMESTAMP, &g_ring[i].end)))
            return;
    GetModuleFileNameA(NULL, path, MAX_PATH);
    GetLocalTime(&t);
    snprintf(strrchr(path, '\\'), 64, "\\logs\\gpu_%04u%02u%02u_%02u%02u%02u.csv", t.wYear, t.wMonth, t.wDay, t.wHour,
             t.wMinute, t.wSecond);
    if (!(g_csv = fopen(path, "w"))) {
        log_printf("gpu: cannot write %s\n", path);
        return;
    }
    setvbuf(g_csv, NULL, _IOFBF, 1 << 16);
    g_scale = g_qpf / (double)hz;
    g_t0 = qpc();
    calibrate(dev);
    /* milliseconds from the first row's clock; vblank: a refresh of the display near the frame, period: its length */
    fprintf(g_csv, "frame,due_ms,present_ms,returned_ms,gpu_start_ms,gpu_end_ms,vblank_ms,period_ms,calibrated\n");
    log_printf("gpu: timestamps at %.0f MHz, recording to %s\n", (double)hz / 1e6, path);
    g_on = 1;
}

static double ms(double q)
{
    return (q - (double)g_t0) * 1000 / g_qpf;
}

/* Writes the frames the card has finished; never waits. */
static void read_finished(void)
{
    while (g_tail != g_head) {
        GpuFrame *f = &g_ring[g_tail % RING];
        UINT64 a = 0, b = 0;
        if (IDirect3DQuery9_GetData(f->end, &b, sizeof b, 0) != S_OK ||
            IDirect3DQuery9_GetData(f->start, &a, sizeof a, 0) != S_OK)
            break;
        fprintf(g_csv, "%lu,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.4f,%d\n", f->frame, ms(f->due), ms((double)f->present),
                ms((double)f->returned), ms((double)a * g_scale + g_offset), ms((double)b * g_scale + g_offset),
                ms(f->vblank), f->period * 1000 / g_qpf, f->calibrated);
        g_tail++;
    }
}

void gputime_before_present(IDirect3DDevice9Ex *dev, unsigned long frame, double due, double period, double vblank)
{
    GpuFrame *f = &g_ring[g_head % RING];
    if (g_on < 0)
        open_log(dev);
    if (!g_on || !f->pending) /* its start wasn't marked: the first frame, or the ring was full */
        return;
    f->frame = frame;
    f->due = due;
    f->period = period;
    f->vblank = vblank;
    f->present = qpc();
}

void gputime_after_present(IDirect3DDevice9Ex *dev)
{
    GpuFrame *f = &g_ring[g_head % RING];
    int calibrated = 0;
    if (g_on <= 0)
        return;
    if (f->pending) {
        f->returned = qpc();
        IDirect3DQuery9_Issue(f->end, D3DISSUE_END);
        { /* sent to the card now: left in the queue, it ran with the next frame's drawing and read 16 ms late */
            UINT64 t;
            IDirect3DQuery9_GetData(f->end, &t, sizeof t, D3DGETDATA_FLUSH);
        }
        f->pending = 0;
        g_head++;
    }
    read_finished();
    if (g_head && g_head % CALIBRATE_EVERY == 0) {
        calibrate(dev);
        calibrated = 1;
    }
    if (g_head % 300 == 0) /* every 5 s: closing the game loses little */
        fflush(g_csv);
    if (g_head - g_tail >= RING) /* the card is far behind: skip a frame */
        return;
    f = &g_ring[g_head % RING];
    IDirect3DQuery9_Issue(f->start, D3DISSUE_END);
    f->pending = 1;
    f->calibrated = calibrated;
}
