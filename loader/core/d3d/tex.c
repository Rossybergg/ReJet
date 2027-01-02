/* Xbox texture resources -> Direct3D 9 textures.
 *
 * Host textures are cached per Xbox texture header and re-uploaded when the Xbox data
 * changes (sampled hash: catches whole-surface updates such as movie frames; lock tracking
 * comes later). Swizzled formats are unswizzled (Xbox bit interleave: x then y, until the
 * smaller dimension runs out); linear formats are copied row by row using their pitch and
 * sampled with texel coordinates on Xbox, so they report a texcoord scale. */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <wincodec.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "env.h"
#include "hdtex.h"
#include "kernel.h"
#include "memstats.h"
#include "perf.h"
#include "ptrmap.h"
#include "tex.h"
#include "texconv.h"
#include "ui/btnart.h"

typedef struct Entry {
    uint32_t data, format, size;
    unsigned long long hash; /* sample_hash: the texture's name for HD replacements */
    unsigned long long quick; /* quick_hash: the per-frame change check */
    unsigned long checked; /* tex frame of the last content check */
    unsigned light;        /* light_hash: the check in between whole ones */
    unsigned same;         /* whole checks since it last changed */
    int rewritten;         /* it changed after an upload: the game writes it, so check it whole every frame */
    IDirect3DBaseTexture9 *host;
    IDirect3DBaseTexture9 *stage; /* system-memory copy, kept for textures that are re-uploaded */
    int hd; /* host is an HD replacement (hdtex.c), not sized like the original */
    unsigned art; /* the button pictures drawn over it (ui/btnart.h); 0 = none */
    int decoded; /* DXT decoded to A8R8G8B8 (FormatInfo.decode) */
    LONG host_bytes; /* about: for the memory counters */
} Entry;

static Entry g_tex[PTRMAP_MAX];
static PtrMap g_map; /* Xbox header address -> its entry in g_tex */
static unsigned long g_tex_frame = 1;

static void host_made(Entry *e, unsigned bytes)
{
    e->host_bytes = (LONG)bytes;
    mem_add(MEM_TEX, 1);
    mem_add(MEM_TEX_BYTES, e->host_bytes);
}

static void release_host(Entry *e)
{
    IDirect3DBaseTexture9_Release(e->host);
    e->host = NULL;
    mem_add(MEM_TEX, -1);
    mem_add(MEM_TEX_BYTES, -e->host_bytes);
}

unsigned long long tex_name(const XD3DPixelContainer *x)
{
    int i = ptrmap_find(&g_map, x);
    return i >= 0 ? g_tex[i].hash : 0;
}

/* Textures made but not uploaded yet, for tex_prepare. Only compressed ones: the game's art, which it loads once. The
 * others are few, or drawn into, or written by the game as it plays. */
typedef struct Coming {
    const XD3DPixelContainer *x;
    unsigned long long quick; /* its contents when last looked at */
    unsigned long since;      /* the frame it was made in */
} Coming;
static Coming g_coming[1024];
static int g_coming_n;
static SRWLOCK g_coming_lock = SRWLOCK_INIT; /* the game may load on another thread */
#define COMING_FRAMES 3600 /* not filled in after a minute: leave it until it's drawn, if ever */

void tex_expect(const XD3DPixelContainer *x)
{
    FormatInfo fi;
    if (!format_info(XFMT_FORMAT(x->Format), &fi) || !fi.dxt || (x->Format & XFMT_CUBEMAP) ||
        XFMT_DIMENSION(x->Format) == 3 || x->Size)
        return;
    AcquireSRWLockExclusive(&g_coming_lock);
    if (g_coming_n < (int)(sizeof g_coming / sizeof g_coming[0])) /* full: uploaded when drawn, as it used to be */
        g_coming[g_coming_n++] = (Coming){x, 0, g_tex_frame};
    ReleaseSRWLockExclusive(&g_coming_lock);
}

static void not_coming(const XD3DPixelContainer *x)
{
    AcquireSRWLockExclusive(&g_coming_lock);
    for (int i = 0; i < g_coming_n; i++)
        if (g_coming[i].x == x) {
            g_coming[i] = g_coming[--g_coming_n];
            break;
        }
    ReleaseSRWLockExclusive(&g_coming_lock);
}

void tex_forget(const XD3DPixelContainer *x)
{
    int i = ptrmap_remove(&g_map, x);
    not_coming(x);
    if (i < 0)
        return;
    if (g_tex[i].host)
        release_host(&g_tex[i]);
    if (g_tex[i].stage) {
        IDirect3DBaseTexture9_Release(g_tex[i].stage);
        g_tex[i].stage = NULL;
    }
}

void tex_new_frame(void)
{
    g_tex_frame++;
}

/* Copy one level into a locked host rect. */
static void upload_level(const FormatInfo *fi, const unsigned char *src, unsigned w, unsigned h, unsigned pitch,
                         D3DLOCKED_RECT *lr)
{
    unsigned char *dst = (unsigned char *)lr->pBits;
    if (fi->decode) {
        DWORD *px;
        if (lr->Pitch == (INT)(w * 4)) { /* as it is for these: in place, with no copy */
            dxt_decode(fi, src, w, h, (DWORD *)dst);
            bleed_colour((DWORD *)dst, w, h);
            return;
        }
        px = (DWORD *)malloc((size_t)w * h * 4);
        if (!px)
            return;
        dxt_decode(fi, src, w, h, px);
        bleed_colour(px, w, h);
        for (unsigned y = 0; y < h; y++)
            memcpy(dst + y * lr->Pitch, px + (size_t)y * w, (size_t)w * 4);
        free(px);
        return;
    }
    if (fi->dxt) {
        unsigned row = ((w + 3) / 4) * fi->bpp * 2;
        for (unsigned y = 0; y < (h + 3) / 4; y++)
            memcpy(dst + y * lr->Pitch, src + y * row, row);
        return;
    }
    if (fi->linear) {
        unsigned row = w * fi->bpp / 8;
        for (unsigned y = 0; y < h; y++) {
            if (fi->expand_al8) {
                for (unsigned x = 0; x < w; x++)
                    ((unsigned short *)(dst + y * lr->Pitch))[x] = (unsigned short)(src[y * pitch + x] * 0x0101);
            }
            else if (fi->widen) {
                for (unsigned x = 0; x < w; x++)
                    ((DWORD *)(dst + y * lr->Pitch))[x] =
                        expand_texel(fi->widen, ((const unsigned short *)(src + y * pitch))[x]);
            }
            else {
                memcpy(dst + y * lr->Pitch, src + y * pitch, row);
            }
        }
        return;
    }
    {
        /* The swizzle interleaves x and y bits, so an offset is the OR of an x part and a y part:
         * one table per axis instead of the bit loop per texel (uploads at area loads were
         * 3.5 ms a texture and stalled frames). */
        unsigned bpp = fi->bpp / 8;
        unsigned *sx = (unsigned *)malloc(((size_t)w + h) * sizeof *sx), *sy = sx + w;
        if (!sx)
            return;
        for (unsigned x = 0; x < w; x++)
            sx[x] = swizzle(x, 0, w, h);
        for (unsigned y = 0; y < h; y++)
            sy[y] = swizzle(0, y, w, h);
        for (unsigned y = 0; y < h; y++) {
            unsigned char *d = dst + y * lr->Pitch;
            const unsigned yo = sy[y];
            if (fi->expand_al8)
                for (unsigned x = 0; x < w; x++)
                    ((unsigned short *)d)[x] = (unsigned short)(src[sx[x] | yo] * 0x0101);
            else if (fi->widen)
                for (unsigned x = 0; x < w; x++)
                    ((DWORD *)d)[x] = expand_texel(fi->widen, ((const unsigned short *)src)[sx[x] | yo]);
            else if (bpp == 4)
                for (unsigned x = 0; x < w; x++)
                    ((DWORD *)d)[x] = ((const DWORD *)src)[sx[x] | yo];
            else if (bpp == 2)
                for (unsigned x = 0; x < w; x++)
                    ((unsigned short *)d)[x] = ((const unsigned short *)src)[sx[x] | yo];
            else
                for (unsigned x = 0; x < w; x++)
                    memcpy(d + x * bpp, src + (size_t)(sx[x] | yo) * bpp, bpp);
        }
        free(sx);
    }
}

/* Copy one volume level into a locked host box. Uncompressed volumes are 3D-swizzled.
 * Compressed volumes are stored in groups of 4 slices: for each 4x4 block position (rows,
 * then columns) the blocks of the group's slices follow each other; D3D9 wants each slice
 * as its own block grid. */
static void upload_volume_level(const FormatInfo *fi, const unsigned char *src, unsigned w, unsigned h, unsigned d,
                                D3DLOCKED_BOX *lb)
{
    unsigned bpp = fi->bpp / 8;
    if (fi->dxt) {
        unsigned block = fi->bpp * 2, bw = (w + 3) / 4, bh = (h + 3) / 4;
        for (unsigned z0 = 0; z0 < d; z0 += 4) {
            unsigned ns = d - z0 < 4 ? d - z0 : 4;
            for (unsigned by = 0; by < bh; by++) {
                for (unsigned bx = 0; bx < bw; bx++) {
                    for (unsigned sl = 0; sl < ns; sl++) {
                        unsigned char *dst = (unsigned char *)lb->pBits + (z0 + sl) * lb->SlicePitch +
                                             by * lb->RowPitch + bx * block;
                        memcpy(dst, src, block);
                        src += block;
                    }
                }
            }
        }
        return;
    }
    for (unsigned z = 0; z < d; z++) {
        for (unsigned y = 0; y < h; y++) {
            unsigned char *row = (unsigned char *)lb->pBits + z * lb->SlicePitch + y * lb->RowPitch;
            for (unsigned x = 0; x < w; x++) {
                const unsigned char *t = src + swizzle3(x, y, z, w, h, d) * bpp;
                if (fi->expand_al8)
                    ((unsigned short *)row)[x] = (unsigned short)(t[0] * 0x0101);
                else if (fi->widen)
                    ((DWORD *)row)[x] = expand_texel(fi->widen, *(const unsigned short *)t);
                else
                    memcpy(row + x * bpp, t, bpp);
            }
        }
    }
}

int tex_is_depth(const XD3DPixelContainer *x)
{
    uint32_t xf = XFMT_FORMAT(x->Format);
    return xf == XD3DFMT_D24S8 || xf == XD3DFMT_LIN_D24S8 || xf == XD3DFMT_F24S8 || xf == XD3DFMT_D16 ||
           xf == XD3DFMT_LIN_D16 || xf == XD3DFMT_F16;
}

/* REJET_TEXCHECK=1: every texture checked whole every frame, as before 0.13 (for comparing). REJET_TEXFULL too. */
static int check_all(void)
{
    static int all = -1;
    if (all < 0)
        all = env_flag("REJET_TEXCHECK") || env_present("REJET_TEXFULL");
    return all;
}

IDirect3DBaseTexture9 *tex_get(IDirect3DDevice9 *dev, const XD3DPixelContainer *x, float texcoord_scale[2])
{
    FormatInfo fi;
    uint32_t xf = XFMT_FORMAT(x->Format);
    unsigned w, h, depth = 1, levels, pitch = 0, total = 0, faces = (x->Format & XFMT_CUBEMAP) ? 6 : 1;
    int volume = XFMT_DIMENSION(x->Format) == 3;
    const unsigned char *data = (const unsigned char *)(UINT_PTR)x->Resource.Data;
    Entry *e = NULL;
    unsigned long long hash, quick;
    LONGLONG t_up;
    int keep_stage;

    texcoord_scale[0] = texcoord_scale[1] = 1.0f;
    if (tex_is_depth(x)) {
        /* Depth textures are sampled as shadow maps (NV2A compares and returns lit = 1). Until
         * shadow maps are rendered, report everything as lit instead of everything in shadow.
         * Linear depth textures are still addressed in texels, so keep their texcoord scale. */
        static IDirect3DTexture9 *white;
        if (x->Size) {
            texcoord_scale[0] = 1.0f / (float)XSIZE_WIDTH(x->Size);
            texcoord_scale[1] = 1.0f / (float)XSIZE_HEIGHT(x->Size);
        }
        if (!white && SUCCEEDED(IDirect3DDevice9_CreateTexture(dev, 1, 1, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT,
                                                                &white, NULL))) {
            IDirect3DTexture9 *staging;
            D3DLOCKED_RECT lr;
            if (SUCCEEDED(IDirect3DDevice9_CreateTexture(dev, 1, 1, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM,
                                                         &staging, NULL))) {
                if (SUCCEEDED(IDirect3DTexture9_LockRect(staging, 0, &lr, NULL, 0))) {
                    *(DWORD *)lr.pBits = 0xFFFFFFFF;
                    IDirect3DTexture9_UnlockRect(staging, 0);
                    IDirect3DDevice9_UpdateTexture(dev, (IDirect3DBaseTexture9 *)staging,
                                                   (IDirect3DBaseTexture9 *)white);
                }
                IDirect3DTexture9_Release(staging);
            }
        }
        return (IDirect3DBaseTexture9 *)white;
    }
    if (!data || !format_info(xf, &fi)) {
        static LONG warned[256];
        if (!InterlockedExchange(&warned[xf & 0xFF], 1))
            log_printf("tex: unsupported Xbox format %02X (or no data)\n", xf);
        return NULL;
    }
    if (volume && x->Size) { /* linear volumes: not seen in this game */
        static LONG warned3d;
        if (!InterlockedExchange(&warned3d, 1))
            log_printf("tex: linear volume texture format %02X not supported yet\n", xf);
        return NULL;
    }
    if (x->Size) { /* linear */
        w = XSIZE_WIDTH(x->Size);
        h = XSIZE_HEIGHT(x->Size);
        pitch = XSIZE_PITCH(x->Size);
        levels = 1;
        total = pitch * h;
        texcoord_scale[0] = 1.0f / (float)w;
        texcoord_scale[1] = 1.0f / (float)h;
    }
    else {
        w = 1u << XFMT_USIZE(x->Format);
        h = 1u << XFMT_VSIZE(x->Format);
        depth = volume ? 1u << XFMT_PSIZE(x->Format) : 1;
        levels = XFMT_MIPMAPS(x->Format) ? XFMT_MIPMAPS(x->Format) : 1;
        for (unsigned l = 0, lw = w, lh = h, ld = depth; l < levels;
             l++, lw = lw > 1 ? lw / 2 : 1, lh = lh > 1 ? lh / 2 : 1, ld = ld > 1 ? ld / 2 : 1)
            total += level_bytes(&fi, lw, lh) * ld;
        total *= faces;
    }
    {
        int i = ptrmap_find(&g_map, x);
        if (i < 0) {
            i = ptrmap_add(&g_map, x);
            if (i < 0) {
                static LONG logged; /* it would be every draw */
                if (!InterlockedExchange(&logged, 1))
                    log_printf("tex: cache full, new textures won't show\n");
                return NULL;
            }
            memset(&g_tex[i], 0, sizeof g_tex[i]);
        }
        e = &g_tex[i];
    }
    if (e->host && btnart_want(e->hash) != e->art) /* another controller is in use now */
        release_host(e);
    /* Contents are checked at most once per frame per texture, and not always whole (whole_check_due). */
    if (e->host && e->data == x->Resource.Data && e->format == x->Format && e->size == x->Size) {
        if (e->checked == g_tex_frame)
            return e->host;
        {
            /* linear ones are what the game writes as it plays: the graffiti menus load each design into one */
            const int written = x->Size || e->rewritten;
            const int whole = check_all() || whole_check_due(g_tex_frame, (unsigned)(e - g_tex), e->same, written,
                                                             e->checked + 1 == g_tex_frame);
            e->checked = g_tex_frame;
            if (!whole && e->light == light_hash(data, total))
                return e->host;
        }
        quick = quick_hash(data, total);
        if (e->quick == quick) {
            e->same++;
            return e->host;
        }
        hash = sample_hash(data, total);
        e->rewritten = 1;
    }
    else {
        e->rewritten = 0;
        hash = sample_hash(data, total);
        quick = quick_hash(data, total);
    }
    e->checked = g_tex_frame;
    e->light = light_hash(data, total);
    e->same = 0;
    t_up = perf_now();
    if (e->host && (e->hd || e->format != x->Format || e->size != x->Size ||
                    (!volume && faces == 1 && hdtex_has(hash)))) { /* it was still being filled in, and now has one */
        release_host(e);
    }
    e->hd = 0;
    if (!e->host && !volume && faces == 1 && hdtex_has(hash) &&
        (e->host = (IDirect3DBaseTexture9 *)hdtex_load(dev, hash)) != NULL) {
        e->hd = 1;
        host_made(e, total);
        e->data = x->Resource.Data;
        e->format = x->Format;
        e->size = x->Size;
        e->hash = hash;
        e->quick = quick;
        perf_end(PERF_TEXUP, t_up);
        return e->host;
    }
    if (fi.dxt && !volume && faces == 1 && !x->Size && dxt_has_transparency(&fi, data, w, h)) {
        fi.decode = 1; /* see dxt_decode: no dark seams around 2D art */
        fi.host = D3DFMT_A8R8G8B8;
    }
    e->art = fi.decode ? btnart_want(hash) : 0;
    if (e->art) { /* the game's button pictures, redrawn for this controller */
        DWORD *px = (DWORD *)malloc((size_t)w * h * 4);
        IDirect3DTexture9 *t = NULL;
        if (px) {
            dxt_decode(&fi, data, w, h, px);
            bleed_colour(px, w, h);
            t = btnart_texture(dev, px);
            free(px);
        }
        if (t) {
            if (e->host)
                release_host(e);
            e->host = (IDirect3DBaseTexture9 *)t;
            e->hd = 1;
            host_made(e, w * h * 16);
            e->data = x->Resource.Data;
            e->format = x->Format;
            e->size = x->Size;
            e->hash = hash;
            e->quick = quick;
            perf_end(PERF_TEXUP, t_up);
            return e->host;
        }
    }
    if (e->host && e->decoded != fi.decode) { /* transparency appeared or went: other host format */
        release_host(e);
    }
    e->decoded = fi.decode;
    /* Uploads go through a system-memory texture and UpdateTexture into an ordinary (static)
     * texture in video memory. Dynamic video-memory textures, locked directly, cost the driver
     * milliseconds each to create and lock (2-3 ms for a 128x128 DXT1), and area loads upload
     * a hundred at once. A texture uploaded a second time keeps its staging copy. */
    if (!e->host && e->stage) {
        IDirect3DBaseTexture9_Release(e->stage);
        e->stage = NULL;
    }
    keep_stage = e->host != NULL;
    if (keep_stage) { /* contents changed after the first upload: the game writes this texture */
        static LONG logged;
        if (InterlockedIncrement(&logged) <= 200)
            log_printf("tex: changed %ux%u fmt %02X @%08X (header %p), frame %lu\n", w, h, xf, x->Resource.Data,
                       (const void *)x, g_tex_frame);
    }
    if (!e->host) {
        HRESULT hr;
        if (volume) {
            static LONG logged;
            hr = IDirect3DDevice9_CreateVolumeTexture(dev, w, h, depth, levels, 0, fi.host, D3DPOOL_DEFAULT,
                                                      (IDirect3DVolumeTexture9 **)&e->host, NULL);
            if (InterlockedIncrement(&logged) <= 8)
                log_printf("tex: volume %ux%ux%u levels %u fmt %02X -> %08lX\n", w, h, depth, levels, xf, hr);
        }
        else if (faces == 6)
            hr = IDirect3DDevice9_CreateCubeTexture(dev, w, levels, 0, fi.host, D3DPOOL_DEFAULT,
                                                    (IDirect3DCubeTexture9 **)&e->host, NULL);
        else
            hr = IDirect3DDevice9_CreateTexture(dev, w, h, levels, 0, fi.host, D3DPOOL_DEFAULT,
                                                (IDirect3DTexture9 **)&e->host, NULL);
        if (FAILED(hr)) {
            log_printf("tex: CreateTexture %ux%u fmt %02X failed (%08lX)\n", w, h, xf, hr);
            e->host = NULL;
            return NULL;
        }
        host_made(e, (fi.dxt && fi.decode) || fi.widen ? total * 32 / fi.bpp : total);
    }
    if (!e->stage) {
        HRESULT hr;
        if (volume)
            hr = IDirect3DDevice9_CreateVolumeTexture(dev, w, h, depth, levels, 0, fi.host, D3DPOOL_SYSTEMMEM,
                                                      (IDirect3DVolumeTexture9 **)&e->stage, NULL);
        else if (faces == 6)
            hr = IDirect3DDevice9_CreateCubeTexture(dev, w, levels, 0, fi.host, D3DPOOL_SYSTEMMEM,
                                                    (IDirect3DCubeTexture9 **)&e->stage, NULL);
        else
            hr = IDirect3DDevice9_CreateTexture(dev, w, h, levels, 0, fi.host, D3DPOOL_SYSTEMMEM,
                                                (IDirect3DTexture9 **)&e->stage, NULL);
        if (FAILED(hr)) {
            log_printf("tex: staging texture %ux%u fmt %02X failed (%08lX)\n", w, h, xf, hr);
            e->stage = NULL;
            return e->host;
        }
    }
    {
        /* REJET_DUMPTEX=<min width>: level 0 of wide textures as raw files */
        static long dump_min = -2;
        if (dump_min == -2)
            dump_min = env_long("REJET_DUMPTEX", -1);
        if (dump_min >= 0 && w >= (unsigned)dump_min) {
            char name[96];
            FILE *fp;
            snprintf(name, sizeof name, "tex_%08X_%ux%u_fmt%02X.bin", x->Resource.Data, w, h, xf);
            if ((fp = fopen(name, "wb")) != NULL) {
                fwrite(data, 1, total, fp);
                fclose(fp);
            }
        }
    }
    if (volume) {
        const unsigned char *p = data;
        unsigned lw = w, lh = h, ld = depth;
        for (unsigned l = 0; l < levels; l++) {
            D3DLOCKED_BOX lb;
            if (SUCCEEDED(IDirect3DVolumeTexture9_LockBox((IDirect3DVolumeTexture9 *)e->stage, l, &lb, NULL, 0))) {
                upload_volume_level(&fi, p, lw, lh, ld, &lb);
                IDirect3DVolumeTexture9_UnlockBox((IDirect3DVolumeTexture9 *)e->stage, l);
            }
            p += level_bytes(&fi, lw, lh) * ld;
            lw = lw > 1 ? lw / 2 : 1;
            lh = lh > 1 ? lh / 2 : 1;
            ld = ld > 1 ? ld / 2 : 1;
        }
    }
    else {
        const unsigned char *p = data;
        for (unsigned f = 0; f < faces; f++) {
            unsigned lw = w, lh = h;
            for (unsigned l = 0; l < levels; l++) {
                D3DLOCKED_RECT lr;
                const DWORD lock = 0;
                HRESULT hr = faces == 6
                    ? IDirect3DCubeTexture9_LockRect((IDirect3DCubeTexture9 *)e->stage, (D3DCUBEMAP_FACES)f, l, &lr,
                                                     NULL, lock)
                    : IDirect3DTexture9_LockRect((IDirect3DTexture9 *)e->stage, l, &lr, NULL, lock);
                if (SUCCEEDED(hr)) {
                    upload_level(&fi, p, lw, lh, pitch, &lr);
                    if (faces == 6)
                        IDirect3DCubeTexture9_UnlockRect((IDirect3DCubeTexture9 *)e->stage, (D3DCUBEMAP_FACES)f, l);
                    else
                        IDirect3DTexture9_UnlockRect((IDirect3DTexture9 *)e->stage, l);
                }
                p += level_bytes(&fi, lw, lh);
                lw = lw > 1 ? lw / 2 : 1;
                lh = lh > 1 ? lh / 2 : 1;
            }
        }
    }
    if (!volume && faces == 1) {
        /* REJET_DUMPHOST=<min width>: write level 0 as converted for the host (texdump\h<hash>_<w>x<h>_f<host
         * format>.bin), for upscaling experiments. */
        /* REJET_DUMPMOVIE=1: movie frames (X8R8G8B8, 640x480 and up) in order, as
         * movie\f<tex frame>_<w>x<h>.bin, for video upscaling tests. */
        static int dump_movie = -1, dump_host_min = -2;
        if (dump_movie < 0) {
            dump_movie = env_present("REJET_DUMPMOVIE");
            dump_host_min = env_long("REJET_DUMPHOST", -1);
        }
        if (dump_movie && fi.host == D3DFMT_X8R8G8B8 && w >= 640 && h >= 480) {
            D3DLOCKED_RECT lr;
            char name[96];
            FILE *fp;
            CreateDirectoryA("movie", NULL);
            snprintf(name, sizeof name, "movie\\f%06lu_%ux%u.bin", g_tex_frame, w, h);
            if (SUCCEEDED(IDirect3DTexture9_LockRect((IDirect3DTexture9 *)e->stage, 0, &lr, NULL, D3DLOCK_READONLY))) {
                if ((fp = fopen(name, "wb")) != NULL) {
                    for (unsigned y = 0; y < h; y++)
                        fwrite((const unsigned char *)lr.pBits + y * lr.Pitch, 4, w, fp);
                    fclose(fp);
                }
                IDirect3DTexture9_UnlockRect((IDirect3DTexture9 *)e->stage, 0);
            }
        }
        if (dump_host_min >= 0 && w >= (unsigned)dump_host_min) {
            D3DLOCKED_RECT lr;
            int blocks = (unsigned)fi.host > 0xFFFF; /* DXT: a FourCC; the others are widened from palettes and the like */
            unsigned rows = blocks ? (h + 3) / 4 : h, row = blocks ? level_bytes(&fi, w, h) / rows
                                                      : w * (fi.host == D3DFMT_A8R8G8B8 || fi.host == D3DFMT_X8R8G8B8 ? 4 : fi.host == D3DFMT_L8 || fi.host == D3DFMT_A8 ? 1 : 2);
            char name[96];
            FILE *fp;
            CreateDirectoryA("texdump", NULL);
            snprintf(name, sizeof name, "texdump\\h%016llX_%ux%u_f%08lX.bin", hash, w, h, (unsigned long)fi.host);
            if (GetFileAttributesA(name) == INVALID_FILE_ATTRIBUTES &&
                SUCCEEDED(IDirect3DTexture9_LockRect((IDirect3DTexture9 *)e->stage, 0, &lr, NULL, D3DLOCK_READONLY))) {
                if ((fp = fopen(name, "wb")) != NULL) {
                    for (unsigned y = 0; y < rows; y++)
                        fwrite((const unsigned char *)lr.pBits + y * lr.Pitch, 1, row, fp);
                    fclose(fp);
                }
                IDirect3DTexture9_UnlockRect((IDirect3DTexture9 *)e->stage, 0);
            }
        }
    }
    IDirect3DDevice9_UpdateTexture(dev, e->stage, e->host);
    if (!keep_stage) {
        IDirect3DBaseTexture9_Release(e->stage);
        e->stage = NULL;
    }
    e->data = x->Resource.Data;
    e->format = x->Format;
    e->size = x->Size;
    e->hash = hash;
    e->quick = quick;
    { /* uploads that stall a frame, for REJET_PERFLOG investigations */
        static LONGLONG freq;
        static LONG logged;
        LONGLONG dt = perf_now() - t_up;
        if (!freq) {
            LARGE_INTEGER f;
            QueryPerformanceFrequency(&f);
            freq = f.QuadPart;
        }
        if (dt * 1000 > 2 * freq && InterlockedIncrement(&logged) <= 64)
            log_printf("tex: slow upload %.1f ms: %ux%u x%u levels %u faces %u fmt %02X%s%s\n",
                       (double)dt * 1000.0 / (double)freq, w, h, depth, levels, faces, xf,
                       fi.decode ? " (DXT decoded)" : "", fi.linear ? " linear" : "");
    }
    perf_end(PERF_TEXUP, t_up);
    return e->host;
}

static int blank(const unsigned char *p, unsigned bytes)
{
    for (unsigned i = 0; i + 4 <= bytes; i += 4)
        if (*(const unsigned *)(p + i))
            return 0;
    return 1;
}

void tex_prepare(IDirect3DDevice9 *dev, LONGLONG until, int loading)
{
    static int off = -1; /* REJET_NOPREPARE=1: every texture as it's drawn, as before 0.13 (for comparing) */
    static int next;
    static double per_byte; /* how long an upload takes, beyond what any one does: the slowest lately, in counter ticks */
    static LONGLONG any;    /* what any one does: 0.2 ms */
    if (off < 0)
        off = env_flag("REJET_NOPREPARE");
    if (off)
        return;
    if (!any) {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        any = f.QuadPart / 5000;
    }
    for (int looked = 0; looked < g_coming_n; looked++) {
        Coming c;
        FormatInfo fi;
        unsigned w, h, total = 0;
        unsigned long long quick;
        const unsigned char *data;
        float scale[2];
        int i, blank_yet;
        LONGLONG now = perf_now();
        if (now >= until)
            return;
        AcquireSRWLockShared(&g_coming_lock);
        next = next < g_coming_n ? next : 0;
        c = g_coming[next];
        ReleaseSRWLockShared(&g_coming_lock);
        i = ptrmap_find(&g_map, c.x);
        data = (const unsigned char *)(UINT_PTR)c.x->Resource.Data;
        if ((i >= 0 && g_tex[i].host) || !data || !(c.x->Resource.Common & XD3DCOMMON_REFCOUNT_MASK) ||
            g_tex_frame - c.since > COMING_FRAMES || !format_info(XFMT_FORMAT(c.x->Format), &fi)) {
            not_coming(c.x); /* the last one takes its place: look at `next` again */
            looked--;
            continue;
        }
        w = 1u << XFMT_USIZE(c.x->Format);
        h = 1u << XFMT_VSIZE(c.x->Format);
        for (unsigned l = 0; l < (XFMT_MIPMAPS(c.x->Format) ? XFMT_MIPMAPS(c.x->Format) : 1); l++) {
            total += level_bytes(&fi, w, h);
            w = w > 1 ? w / 2 : 1;
            h = h > 1 ? h / 2 : 1;
        }
        /* Filled in: something is there, and the same as a frame ago. If more comes after all, the check each
         * time it's drawn uploads it again. */
        quick = quick_hash(data, total);
        blank_yet = blank(data, total);
        if (blank_yet || (quick != c.quick && !loading)) {
            AcquireSRWLockExclusive(&g_coming_lock);
            g_coming[next].quick = blank_yet ? 0 : quick;
            ReleaseSRWLockExclusive(&g_coming_lock);
            next++;
            continue;
        }
        if (now + any + (LONGLONG)(per_byte * total) >= until) { /* no time for this one: first in the next frame */
            per_byte *= 0.98; /* one slow upload mustn't put them off for good */
            return;
        }
        tex_get(dev, c.x, scale);
        {
            const LONGLONG took = perf_now() - now - any;
            const double rate = took > 0 ? (double)took / (double)(total > 16384 ? total : 16384) : 0;
            per_byte = rate > per_byte ? rate : per_byte * 0.95 + rate * 0.05;
        }
        not_coming(c.x);
        looked--;
    }
}

/* ------------------------------------------------------------------ PNG dump (REJET_HUDTEX) */

/* Write w x h A8R8G8B8 pixels as a PNG with the Windows imaging component. */
static int save_png(const char *path, const DWORD *px, unsigned w, unsigned h)
{
    IWICImagingFactory *wic = NULL;
    IWICStream *stream = NULL;
    IWICBitmapEncoder *enc = NULL;
    IWICBitmapFrameEncode *frame = NULL;
    WCHAR wpath[MAX_PATH];
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    int ok = 0;
    MultiByteToWideChar(CP_ACP, 0, path, -1, wpath, MAX_PATH);
    CoInitializeEx(NULL, COINIT_MULTITHREADED); /* this thread may not have COM yet; a mismatch is fine */
    if (SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory,
                                   (void **)&wic)) &&
        SUCCEEDED(IWICImagingFactory_CreateStream(wic, &stream)) &&
        SUCCEEDED(IWICStream_InitializeFromFilename(stream, wpath, GENERIC_WRITE)) &&
        SUCCEEDED(IWICImagingFactory_CreateEncoder(wic, &GUID_ContainerFormatPng, NULL, &enc)) &&
        SUCCEEDED(IWICBitmapEncoder_Initialize(enc, (IStream *)stream, WICBitmapEncoderNoCache)) &&
        SUCCEEDED(IWICBitmapEncoder_CreateNewFrame(enc, &frame, NULL)) &&
        SUCCEEDED(IWICBitmapFrameEncode_Initialize(frame, NULL)) &&
        SUCCEEDED(IWICBitmapFrameEncode_SetSize(frame, w, h)) &&
        SUCCEEDED(IWICBitmapFrameEncode_SetPixelFormat(frame, &fmt)) &&
        SUCCEEDED(IWICBitmapFrameEncode_WritePixels(frame, h, w * 4, w * h * 4, (BYTE *)px)) &&
        SUCCEEDED(IWICBitmapFrameEncode_Commit(frame)) && SUCCEEDED(IWICBitmapEncoder_Commit(enc)))
        ok = 1;
    if (frame)
        IWICBitmapFrameEncode_Release(frame);
    if (enc)
        IWICBitmapEncoder_Release(enc);
    if (stream)
        IWICStream_Release(stream);
    if (wic)
        IWICImagingFactory_Release(wic);
    return ok;
}

int tex_dump_png(const XD3DPixelContainer *x, const char *path)
{
    FormatInfo fi;
    uint32_t xf = XFMT_FORMAT(x->Format);
    const unsigned char *data = (const unsigned char *)(UINT_PTR)x->Resource.Data;
    unsigned w, h, pitch;
    DWORD *px;
    int ok;
    if (!data || !format_info(xf, &fi) || XFMT_DIMENSION(x->Format) == 3 || (x->Format & XFMT_CUBEMAP))
        return 0;
    if (x->Size) {
        w = XSIZE_WIDTH(x->Size);
        h = XSIZE_HEIGHT(x->Size);
        pitch = XSIZE_PITCH(x->Size);
    }
    else {
        w = 1u << XFMT_USIZE(x->Format);
        h = 1u << XFMT_VSIZE(x->Format);
        pitch = w * fi.bpp / 8;
    }
    if (!(px = (DWORD *)malloc((size_t)w * h * 4)))
        return 0;
    if (fi.dxt)
        dxt_decode(&fi, data, w, h, px);
    else
        for (unsigned y = 0; y < h; y++)
            for (unsigned xx = 0; xx < w; xx++) {
                unsigned i = fi.linear ? y * (pitch * 8 / fi.bpp) + xx : swizzle(xx, y, w, h);
                DWORD v;
                if (fi.bpp == 32)
                    v = ((const DWORD *)data)[i] | (fi.host == D3DFMT_X8R8G8B8 ? 0xFF000000u : 0);
                else if (fi.bpp == 16)
                    v = expand_texel(fi.widen ? fi.widen : fi.host, ((const WORD *)data)[i]);
                else
                    v = expand_texel(fi.expand_al8 ? D3DFMT_A8L8 : fi.host,
                                     fi.expand_al8 ? data[i] * 0x101u : data[i]);
                px[y * w + xx] = v;
            }
    ok = save_png(path, px, w, h);
    free(px);
    return ok;
}
