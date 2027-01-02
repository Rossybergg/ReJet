/* High frame rate mode (see smooth.h).
 *
 * The device's methods are replaced by ones that also write the call down. At the end of a frame each draw is paired with
 * the one like it a frame ago, and the calls are made again with the matrices (fixed function) and the vertex program's
 * constants (which hold the bones) halfway between the two. Nothing of the game's is touched, and its frames are as ever. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "capture.h"
#include "env.h"
#include "kernel.h"
#include "smooth.h"

#define CONSTS 198 /* a vertex program's (vsh.c) */
#define XFORMS 7   /* world, view, projection, texture 0 to 3 */
#define MAX_DRAWS 6000
#define MAX_REFS 20000
#define BUCKETS 4096

typedef HRESULT(STDMETHODCALLTYPE *BlockFn)(IDirect3DStateBlock9 *);

enum { C_RS, C_SS, C_TSS, C_TEX, C_VS, C_PS, C_FVF, C_DECL, C_PSC, C_MAT, C_LIGHT, C_LIGHTON, C_RT, C_DS, C_VP, C_SCISSOR, C_CLEAR,
       C_STRETCH, C_DRAW, C_CAPTURE, C_APPLY };

typedef struct State { /* what moves */
    float c[CONSTS][4];
    D3DMATRIX x[XFORMS];
} State;

typedef struct Draw {
    unsigned key, like;  /* the same thing; something of the same kind */
    unsigned state;      /* in Frame.states */
    unsigned verts, idx; /* in Frame.data; idx 0 = none */
    UINT lo, n, prims, stride;
    D3DPRIMITIVETYPE pt;
    DWORD fvf;           /* 0 = a vertex program */
    int next_key, next_like, used;
    int bone;            /* a program's first matrix among its constants, or 0 */
} Draw;

typedef struct Frame {
    BYTE *data; size_t used, cap;      /* vertices and indices */
    DWORD *cmd; size_t ncmd, cmdcap;
    State *states; unsigned nstates, statecap;
    Draw *draws; unsigned ndraws;
    IUnknown *refs[MAX_REFS]; unsigned nrefs;
    int key_first[BUCKETS], like_first[BUCKETS];
    IDirect3DSurface9 *rt, *ds;        /* at its start */
    int good;
} Frame;

static IDirect3DDevice9Ex *g_d;
/* Direct3D's own methods go by what's behind the table too (a second one, for more than one thread): room for it. */
#define BEHIND 2048
static union { IDirect3DDevice9ExVtbl t; BYTE all[sizeof(IDirect3DDevice9ExVtbl) + BEHIND]; } g_table, g_own;
#define g_vt g_table.t
static const IDirect3DDevice9ExVtbl *O; /* Direct3D's own */
static union { IDirect3DStateBlock9Vtbl t; BYTE all[sizeof(IDirect3DStateBlock9Vtbl) + 256]; } g_btable, g_bown;
#define g_bvt g_btable.t
static const IDirect3DStateBlock9Vtbl *BO;
static Frame g_f[2], *F = &g_f[0], *P = &g_f[1];
static int g_on, g_rec;  /* the device writes down; a frame is being written down */
static State g_now;      /* what the device has */
static int g_new = 1;    /* since the last draw */
static IDirect3DBaseTexture9 *g_tex0;
static IDirect3DVertexShader9 *g_vs;
static DWORD g_fvf;
static IDirect3DStateBlock9 *g_start, *g_end;
static IDirect3DSurface9 *g_kept;
static struct { IDirect3DStateBlock9 *b; State s; IDirect3DVertexShader9 *vs; DWORD fvf; IDirect3DBaseTexture9 *tex; } g_blocks[4];

static double ms(void)
{
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&f);
    return (double)t.QuadPart * 1000 / (double)f.QuadPart;
}

static DWORD *put(int op, unsigned dwords)
{
    DWORD *p;
    if (F->ncmd + dwords + 2 > F->cmdcap) {
        const size_t cap = F->cmdcap ? F->cmdcap * 2 : 65536;
        DWORD *n = (DWORD *)realloc(F->cmd, cap * sizeof *n);
        if (!n) {
            g_rec = 0;
            return NULL;
        }
        F->cmd = n, F->cmdcap = cap;
    }
    p = F->cmd + F->ncmd;
    p[0] = (DWORD)op, p[1] = dwords;
    F->ncmd += dwords + 2;
    return p + 2;
}

static void hold(void *o)
{
    if (!o)
        return;
    if (F->nrefs >= MAX_REFS) {
        g_rec = 0;
        return;
    }
    ((IUnknown *)o)->lpVtbl->AddRef((IUnknown *)o);
    F->refs[F->nrefs++] = (IUnknown *)o;
}

static unsigned keep(const void *src, size_t n)
{
    unsigned at;
    if (F->used + n + 16 > F->cap) {
        size_t cap = F->cap ? F->cap : 4u << 20;
        BYTE *d;
        while (cap < F->used + n + 16)
            cap *= 2;
        d = (BYTE *)realloc(F->data, cap);
        if (!d) {
            g_rec = 0;
            return 0;
        }
        F->data = d, F->cap = cap;
    }
    at = (unsigned)F->used;
    memcpy(F->data + at, src, n);
    F->used += (n + 15) & ~(size_t)15;
    return at;
}

static void clear_frame(Frame *f)
{
    for (unsigned i = 0; i < f->nrefs; i++)
        f->refs[i]->lpVtbl->Release(f->refs[i]);
    f->nrefs = f->ndraws = f->nstates = 0;
    f->ncmd = 0;
    f->used = 16; /* 0 means none */
    f->good = 0;
    memset(f->key_first, 0xFF, sizeof f->key_first);
    memset(f->like_first, 0xFF, sizeof f->like_first);
}

static unsigned hash(unsigned h, const void *p, size_t n)
{
    const BYTE *b = (const BYTE *)p;
    while (n--)
        h = (h ^ *b++) * 16777619u;
    return h;
}

/* ------------------------------------------------------------------ writing it down */

#define DEV IDirect3DDevice9Ex *d
#define HOOK static HRESULT STDMETHODCALLTYPE

HOOK h_rs(DEV, D3DRENDERSTATETYPE s, DWORD v)
{
    DWORD *p = g_rec ? put(C_RS, 2) : NULL;
    if (p)
        p[0] = s, p[1] = v;
    return O->SetRenderState(d, s, v);
}
HOOK h_ss(DEV, DWORD u, D3DSAMPLERSTATETYPE s, DWORD v)
{
    DWORD *p = g_rec ? put(C_SS, 3) : NULL;
    if (p)
        p[0] = u, p[1] = s, p[2] = v;
    return O->SetSamplerState(d, u, s, v);
}
HOOK h_tss(DEV, DWORD u, D3DTEXTURESTAGESTATETYPE s, DWORD v)
{
    DWORD *p = g_rec ? put(C_TSS, 3) : NULL;
    if (p)
        p[0] = u, p[1] = s, p[2] = v;
    return O->SetTextureStageState(d, u, s, v);
}
static void one(int op, DWORD a, void *o)
{
    DWORD *p = g_rec ? put(op, 2) : NULL;
    if (p) {
        p[0] = a, p[1] = (DWORD)(UINT_PTR)o;
        if (op != C_FVF && op != C_CAPTURE && op != C_APPLY)
            hold(o);
    }
}
HOOK h_tex(DEV, DWORD u, IDirect3DBaseTexture9 *t)
{
    if (!u)
        g_tex0 = t;
    one(C_TEX, u, t);
    return O->SetTexture(d, u, t);
}
HOOK h_vs(DEV, IDirect3DVertexShader9 *s) { g_vs = s; one(C_VS, 0, s); return O->SetVertexShader(d, s); }
HOOK h_ps(DEV, IDirect3DPixelShader9 *s) { one(C_PS, 0, s); return O->SetPixelShader(d, s); }
HOOK h_fvf(DEV, DWORD f) { g_fvf = f; one(C_FVF, f, NULL); return O->SetFVF(d, f); }
HOOK h_decl(DEV, IDirect3DVertexDeclaration9 *v) { one(C_DECL, 0, v); return O->SetVertexDeclaration(d, v); }
HOOK h_rt(DEV, DWORD i, IDirect3DSurface9 *s) { one(C_RT, i, s); return O->SetRenderTarget(d, i, s); }
HOOK h_ds(DEV, IDirect3DSurface9 *s) { one(C_DS, 0, s); return O->SetDepthStencilSurface(d, s); }
HOOK h_vsc(DEV, UINT first, const float *v, UINT n)
{
    if (first + n <= CONSTS) {
        memcpy(g_now.c[first], v, n * 16);
        g_new = 1;
    }
    return O->SetVertexShaderConstantF(d, first, v, n);
}
HOOK h_psc(DEV, UINT first, const float *v, UINT n)
{
    DWORD *p = g_rec ? put(C_PSC, 2 + n * 4) : NULL;
    if (p)
        p[0] = first, p[1] = n, memcpy(p + 2, v, n * 16);
    return O->SetPixelShaderConstantF(d, first, v, n);
}
static const D3DTRANSFORMSTATETYPE XF[XFORMS] = {D3DTS_WORLD, D3DTS_VIEW, D3DTS_PROJECTION, D3DTS_TEXTURE0, D3DTS_TEXTURE1, D3DTS_TEXTURE2,
                                                 D3DTS_TEXTURE3};
HOOK h_xf(DEV, D3DTRANSFORMSTATETYPE s, const D3DMATRIX *m)
{
    for (int i = 0; i < XFORMS; i++)
        if (XF[i] == s)
            g_now.x[i] = *m, g_new = 1;
    return O->SetTransform(d, s, m);
}
HOOK h_mat(DEV, const D3DMATERIAL9 *m)
{
    DWORD *p = g_rec ? put(C_MAT, sizeof *m / 4) : NULL;
    if (p)
        memcpy(p, m, sizeof *m);
    return O->SetMaterial(d, m);
}
HOOK h_light(DEV, DWORD i, const D3DLIGHT9 *l)
{
    DWORD *p = g_rec ? put(C_LIGHT, 1 + sizeof *l / 4) : NULL;
    if (p)
        p[0] = i, memcpy(p + 1, l, sizeof *l);
    return O->SetLight(d, i, l);
}
HOOK h_lighton(DEV, DWORD i, BOOL on)
{
    DWORD *p = g_rec ? put(C_LIGHTON, 2) : NULL;
    if (p)
        p[0] = i, p[1] = (DWORD)on;
    return O->LightEnable(d, i, on);
}
HOOK h_vp(DEV, const D3DVIEWPORT9 *v)
{
    DWORD *p = g_rec ? put(C_VP, sizeof *v / 4) : NULL;
    if (p)
        memcpy(p, v, sizeof *v);
    return O->SetViewport(d, v);
}
HOOK h_sc(DEV, const RECT *r)
{
    DWORD *p = g_rec ? put(C_SCISSOR, 4) : NULL;
    if (p)
        memcpy(p, r, sizeof *r);
    return O->SetScissorRect(d, r);
}
HOOK h_clear(DEV, DWORD n, const D3DRECT *r, DWORD flags, D3DCOLOR c, float z, DWORD st)
{
    DWORD *p = g_rec ? put(C_CLEAR, 5 + n * 4) : NULL;
    if (p) {
        p[0] = n, p[1] = flags, p[2] = c, p[4] = st;
        memcpy(p + 3, &z, 4);
        if (n)
            memcpy(p + 5, r, n * sizeof *r);
    }
    return O->Clear(d, n, r, flags, c, z, st);
}
HOOK h_sr(DEV, IDirect3DSurface9 *a, const RECT *ar, IDirect3DSurface9 *b, const RECT *br, D3DTEXTUREFILTERTYPE f)
{
    DWORD *p = g_rec ? put(C_STRETCH, 13) : NULL;
    if (p) {
        memset(p, 0, 13 * 4);
        p[0] = (DWORD)(UINT_PTR)a, p[1] = (DWORD)(UINT_PTR)b, p[2] = f, p[3] = ar != NULL, p[4] = br != NULL;
        if (ar)
            memcpy(p + 5, ar, 16);
        if (br)
            memcpy(p + 9, br, 16);
        hold(a), hold(b);
    }
    return O->StretchRect(d, a, ar, b, br, f);
}

static int first_bone(const State *s);

static void draw(D3DPRIMITIVETYPE pt, UINT lo, UINT n, UINT prims, const WORD *idx, UINT nidx, const void *verts, UINT stride)
{
    Draw *w;
    const BYTE *v = (const BYTE *)verts + (size_t)lo * stride;
    DWORD *p;
    unsigned h;
    if (F->ndraws >= MAX_DRAWS || !(p = put(C_DRAW, 1))) {
        g_rec = 0;
        return;
    }
    if (g_new || !F->nstates) {
        if (F->nstates == F->statecap) {
            const unsigned cap = F->statecap ? F->statecap * 2 : 256;
            State *s = (State *)realloc(F->states, cap * sizeof *s);
            if (!s) {
                g_rec = 0;
                return;
            }
            F->states = s, F->statecap = cap;
        }
        F->states[F->nstates++] = g_now;
        g_new = 0;
    }
    p[0] = F->ndraws;
    w = &F->draws[F->ndraws];
    memset(w, 0, sizeof *w);
    w->pt = pt, w->lo = lo, w->n = n, w->prims = prims, w->stride = stride, w->fvf = g_vs ? 0 : g_fvf;
    w->state = F->nstates - 1;
    w->bone = w->fvf ? 0 : first_bone(&g_now);
    w->verts = keep(v, (size_t)n * stride);
    w->idx = idx ? keep(idx, nidx * sizeof *idx) : 0;
    h = hash(2166136261u, &pt, 4);
    h = hash(h, &n, 4), h = hash(h, &prims, 4), h = hash(h, &stride, 4), h = hash(h, &g_tex0, 4), h = hash(h, &g_vs, 4), h = hash(h, &w->fvf, 4);
    w->like = h;
    h = hash(h, v, stride < 32 ? stride : 32);
    w->key = hash(h, v + (size_t)(n - 1) * stride, stride < 32 ? stride : 32);
    if (idx) /* parts of one mesh share its vertices */
        w->key = hash(w->key, idx, (nidx < 24 ? nidx : 24) * sizeof *idx);
    F->ndraws++;
}

static UINT indices(D3DPRIMITIVETYPE t, UINT prims)
{
    return t == D3DPT_TRIANGLELIST ? prims * 3 : t == D3DPT_LINELIST ? prims * 2 : t == D3DPT_LINESTRIP ? prims + 1 : t == D3DPT_POINTLIST ? prims
                                                                                                                                         : prims + 2;
}
HOOK h_dp(DEV, D3DPRIMITIVETYPE t, UINT prims, const void *v, UINT stride)
{
    if (g_rec && prims)
        draw(t, 0, indices(t, prims), prims, NULL, 0, v, stride);
    return O->DrawPrimitiveUP(d, t, prims, v, stride);
}
HOOK h_dip(DEV, D3DPRIMITIVETYPE t, UINT lo, UINT n, UINT prims, const void *idx, D3DFORMAT f, const void *v, UINT stride)
{
    if (g_rec && prims)
        draw(t, lo, n, prims, (const WORD *)idx, indices(t, prims), v, stride);
    return O->DrawIndexedPrimitiveUP(d, t, lo, n, prims, idx, f, v, stride);
}

static void block(IDirect3DStateBlock9 *b, int apply)
{
    int i = 0;
    while (i < 3 && g_blocks[i].b && g_blocks[i].b != b)
        i++;
    if (!apply)
        g_blocks[i].b = b, g_blocks[i].s = g_now, g_blocks[i].vs = g_vs, g_blocks[i].fvf = g_fvf, g_blocks[i].tex = g_tex0;
    else if (g_blocks[i].b == b)
        g_now = g_blocks[i].s, g_vs = g_blocks[i].vs, g_fvf = g_blocks[i].fvf, g_tex0 = g_blocks[i].tex, g_new = 1;
    one(apply ? C_APPLY : C_CAPTURE, 0, b);
}
HOOK h_capture(IDirect3DStateBlock9 *b) { block(b, 0); return BO->Capture(b); }
HOOK h_apply(IDirect3DStateBlock9 *b) { block(b, 1); return BO->Apply(b); }
static void copy_table(void *to, const void *table, size_t size);
HOOK h_csb(DEV, D3DSTATEBLOCKTYPE t, IDirect3DStateBlock9 **out)
{
    const HRESULT hr = O->CreateStateBlock(d, t, out);
    if (SUCCEEDED(hr) && *out) {
        if (!BO) {
            copy_table(&g_btable, (*out)->lpVtbl, sizeof g_btable);
            g_bown = g_btable;
            BO = &g_bown.t;
            g_bvt.Capture = h_capture, g_bvt.Apply = h_apply;
        }
        (*out)->lpVtbl = &g_bvt;
        block(*out, 0);
    }
    return hr;
}

/* ------------------------------------------------------------------ pairing */

/* How far the camera moved and turned (degrees) from one view to the next. */
static void moved(const D3DMATRIX *a, const D3DMATRIX *b, float *far_, float *turn)
{
    float t = 0, d2 = 0;
    for (int i = 0; i < 3; i++) {
        const float ea = -(a->m[3][0] * a->m[i][0] + a->m[3][1] * a->m[i][1] + a->m[3][2] * a->m[i][2]);
        const float eb = -(b->m[3][0] * b->m[i][0] + b->m[3][1] * b->m[i][1] + b->m[3][2] * b->m[i][2]);
        d2 += (ea - eb) * (ea - eb);
        t += a->m[i][0] * b->m[i][0] + a->m[i][1] * b->m[i][1] + a->m[i][2] * b->m[i][2];
    }
    *far_ = sqrtf(d2);
    t = (t - 1) / 2;
    *turn = acosf(t > 1 ? 1 : t < -1 ? -1 : t) * 57.29578f;
}

static float g_far, g_turn, g_far_was, g_turn_was; /* the camera's move this frame, and the last */

static D3DMATRIX times(const D3DMATRIX *a, const D3DMATRIX *b)
{
    D3DMATRIX o;
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++)
            o.m[r][c] = a->m[r][0] * b->m[0][c] + a->m[r][1] * b->m[1][c] + a->m[r][2] * b->m[2][c] + a->m[r][3] * b->m[3][c];
    return o;
}

/* Of a matrix that only turns and moves. */
static D3DMATRIX back(const D3DMATRIX *a)
{
    D3DMATRIX o = {0};
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++)
            o.m[r][c] = a->m[c][r];
        o.m[3][r] = -(a->m[3][0] * a->m[r][0] + a->m[3][1] * a->m[r][1] + a->m[3][2] * a->m[r][2]);
    }
    o.m[3][3] = 1;
    return o;
}

/* A program's matrices: three rows of a turn and a move, then 0 0 0 1. Of what the camera sees, as the world matrices. */
static int is_bone(const State *s, int r)
{
    const float *m = s->c[r], *l = s->c[r + 3];
    if (l[0] != 0 || l[1] != 0 || l[2] != 0 || l[3] != 1)
        return 0;
    for (int i = 0; i < 3; i++, m += 4) {
        const float n = m[0] * m[0] + m[1] * m[1] + m[2] * m[2];
        if (n < 0.5f || n > 2)
            return 0;
    }
    return 1;
}

static int first_bone(const State *s)
{
    for (int r = 96; r < 130; r++)
        if (is_bone(s, r))
            return r;
    return 0;
}

static void place(const Draw *w, const State *s, float at[3])
{
    for (int i = 0; i < 3; i++)
        at[i] = w->bone ? s->c[w->bone + i][3] : s->x[0].m[3][i];
}

static int is_world(const Draw *w)
{
    return w->fvf && (w->fvf & D3DFVF_POSITION_MASK) == D3DFVF_XYZ;
}

static D3DMATRIX g_cam; /* from what the camera saw a frame ago to what it sees now */
static float g_reach;   /* how far a thing can have gone by itself */
static unsigned g_refused;

static Draw *partner(const Draw *w)
{
    const int placed = is_world(w) || w->bone;
    float here[3];
    Draw *best = NULL;
    place(w, &F->states[w->state], here);
    for (int pass = 0; pass < 2 && !best; pass++) {
        float least = g_reach * g_reach;
        int seen = 0;
        for (int i = pass ? P->like_first[w->like % BUCKETS] : P->key_first[w->key % BUCKETS]; i >= 0;
             i = pass ? P->draws[i].next_like : P->draws[i].next_key) {
            Draw *q = &P->draws[i];
            float was[3], d = 0;
            if (q->used || (pass ? q->like != w->like : q->key != w->key) || q->bone != w->bone)
                continue;
            if (!placed) {
                best = q;
                break;
            }
            place(q, &P->states[q->state], was);
            for (int k = 0; k < 3; k++) {
                const float e = was[0] * g_cam.m[0][k] + was[1] * g_cam.m[1][k] + was[2] * g_cam.m[2][k] + g_cam.m[3][k] - here[k];
                d += e * e;
            }
            if (d < least || (!best && d == least))
                best = q, least = d;
            if (++seen > 200)
                break;
        }
        if (!best && seen)
            g_refused++;
    }
    if (best)
        best->used = 1;
    return best;
}

static int rigid(const D3DMATRIX *m)
{
    for (int r = 0; r < 3; r++)
        if (fabsf(m->m[r][0] * m->m[r][0] + m->m[r][1] * m->m[r][1] + m->m[r][2] * m->m[r][2] - 1) > 0.01f)
            return 0;
    return 1;
}

static int agree(const D3DMATRIX *a, const D3DMATRIX *b)
{
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 3; c++)
            if (fabsf(a->m[r][c] - b->m[r][c]) > (r == 3 ? 0.2f : 0.002f))
                return 0;
    return 1;
}

/* The camera's own move: the one most of the scenery (counted in vertices) made. */
static int camera_move(void)
{
    static struct { D3DMATRIX m; UINT n; } moves[512];
    int n = 0, best = -1;
    UINT most = 0;
    for (unsigned i = 0; i < F->ndraws && n < 512; i++) {
        const Draw *w = &F->draws[i], *q = NULL;
        int same = 0;
        if (!is_world(w) || !rigid(&F->states[w->state].x[0]))
            continue;
        for (int k = P->key_first[w->key % BUCKETS]; k >= 0; k = P->draws[k].next_key)
            if (P->draws[k].key == w->key)
                q = &P->draws[k], same++;
        if (same == 1 && rigid(&P->states[q->state].x[0])) {
            const D3DMATRIX inv = back(&P->states[q->state].x[0]);
            moves[n].m = times(&inv, &F->states[w->state].x[0]);
            moves[n++].n = w->n;
        }
    }
    for (int i = 0; i < n; i++) {
        UINT votes = 0;
        if (best >= 0 && agree(&moves[i].m, &moves[best].m))
            continue;
        for (int k = 0; k < n; k++)
            votes += agree(&moves[i].m, &moves[k].m) ? moves[k].n : 0;
        if (votes > most)
            most = votes, best = i;
    }
    if (best < 0)
        return 0;
    g_cam = moves[best].m;
    {
        const D3DMATRIX none = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        moved(&none, &g_cam, &g_far, &g_turn);
    }
    return 1;
}

/* Half the camera's move taken back: from what it sees now to what it saw halfway. */
static D3DMATRIX half_back(void)
{
    const D3DMATRIX inv = back(&g_cam);
    D3DMATRIX o = {0};
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++)
            o.m[r][c] = (inv.m[r][c] + (r == c ? 1.0f : 0.0f)) * 0.5f;
    return o;
}

static void see_from(State *s, const Draw *w, const D3DMATRIX *h)
{
    if (is_world(w))
        s->x[0] = times(&s->x[0], h);
    for (int r = w->bone; r && r + 3 < 192 && is_bone(s, r); r += 4) {
        float m[3][4];
        memcpy(m, s->c[r], sizeof m);
        for (int j = 0; j < 3; j++) {
            for (int k = 0; k < 4; k++)
                s->c[r + j][k] = m[0][k] * h->m[0][j] + m[1][k] * h->m[1][j] + m[2][k] * h->m[2][j];
            s->c[r + j][3] += h->m[3][j];
        }
    }
}

static void between(State *out, const State *a, const State *b)
{
    const float *x = (const float *)a, *y = (const float *)b;
    float *o = (float *)out;
    *out = *b;
    for (size_t k = 0; k < sizeof *out / 4; k += 4)
        if (memcmp(x + k, y + k, 16))
            for (size_t i = k; i < k + 4; i++)
                o[i] = (x[i] + y[i]) * 0.5f;
    for (int t = 3; t < XFORMS; t++) /* a texture that starts over */
        for (int k = 0; k < 16; k++)
            if (fabsf((&a->x[t]._11)[k] - (&b->x[t]._11)[k]) > 0.4f)
                out->x[t] = b->x[t];
}

/* ------------------------------------------------------------------ going over it */

/* Only what the draw reads, and of that what isn't so already. */
static void set_state(const State *s, int fixed, State *have, int *known)
{
    if (fixed) {
        for (int i = 0; i < XFORMS; i++)
            if (!(*known & 1) || memcmp(&s->x[i], &have->x[i], sizeof have->x[i])) {
                O->SetTransform(g_d, XF[i], &s->x[i]);
                have->x[i] = s->x[i];
            }
        *known |= 1;
        return;
    }
    {
        int lo = 0, hi = CONSTS - 1;
        if (*known & 2) {
            while (lo <= hi && !memcmp(s->c[lo], have->c[lo], 16))
                lo++;
            while (hi >= lo && !memcmp(s->c[hi], have->c[hi], 16))
                hi--;
        }
        if (hi >= lo) {
            O->SetVertexShaderConstantF(g_d, (UINT)lo, s->c[lo], (UINT)(hi - lo + 1));
            memcpy(have->c[lo], s->c[lo], (size_t)(hi - lo + 1) * 16);
        }
        *known |= 2;
    }
}

static void go_over(const State *mid, const int *at)
{
    static State have;
    int known = 0;
    O->BeginScene(g_d);
    for (size_t c = 0; c < F->ncmd; c += F->cmd[c + 1] + 2) {
        const DWORD *p = F->cmd + c + 2;
        void *o = (void *)(UINT_PTR)p[1];
        float z;
        switch (F->cmd[c]) {
        case C_RS: O->SetRenderState(g_d, (D3DRENDERSTATETYPE)p[0], p[1]); break;
        case C_SS: O->SetSamplerState(g_d, p[0], (D3DSAMPLERSTATETYPE)p[1], p[2]); break;
        case C_TSS: O->SetTextureStageState(g_d, p[0], (D3DTEXTURESTAGESTATETYPE)p[1], p[2]); break;
        case C_TEX: O->SetTexture(g_d, p[0], (IDirect3DBaseTexture9 *)o); break;
        case C_VS: O->SetVertexShader(g_d, (IDirect3DVertexShader9 *)o); break;
        case C_PS: O->SetPixelShader(g_d, (IDirect3DPixelShader9 *)o); break;
        case C_FVF: O->SetFVF(g_d, p[0]); break;
        case C_DECL: O->SetVertexDeclaration(g_d, (IDirect3DVertexDeclaration9 *)o); break;
        case C_PSC: O->SetPixelShaderConstantF(g_d, p[0], (const float *)(p + 2), p[1]); break;
        case C_MAT: O->SetMaterial(g_d, (const D3DMATERIAL9 *)p); break;
        case C_LIGHT: O->SetLight(g_d, p[0], (const D3DLIGHT9 *)(p + 1)); break;
        case C_LIGHTON: O->LightEnable(g_d, p[0], (BOOL)p[1]); break;
        case C_RT: O->SetRenderTarget(g_d, p[0], (IDirect3DSurface9 *)o); break;
        case C_DS: O->SetDepthStencilSurface(g_d, (IDirect3DSurface9 *)o); break;
        case C_VP: O->SetViewport(g_d, (const D3DVIEWPORT9 *)p); break;
        case C_SCISSOR: O->SetScissorRect(g_d, (const RECT *)p); break;
        case C_CLEAR:
            memcpy(&z, p + 3, 4);
            O->Clear(g_d, p[0], p[0] ? (const D3DRECT *)(p + 5) : NULL, p[1], p[2], z, p[4]);
            break;
        case C_STRETCH:
            O->StretchRect(g_d, (IDirect3DSurface9 *)(UINT_PTR)p[0], p[3] ? (const RECT *)(p + 5) : NULL, (IDirect3DSurface9 *)o,
                           p[4] ? (const RECT *)(p + 9) : NULL, (D3DTEXTUREFILTERTYPE)p[2]);
            break;
        case C_CAPTURE: BO->Capture((IDirect3DStateBlock9 *)o); break;
        case C_APPLY: BO->Apply((IDirect3DStateBlock9 *)o); known = 0; break;
        case C_DRAW: {
            const Draw *w = &F->draws[p[0]];
            set_state(mid + at[p[0]], w->fvf != 0, &have, &known);
            if (w->idx) /* its vertices were kept from `lo` on */
                O->DrawIndexedPrimitiveUP(g_d, w->pt, w->lo, w->n, w->prims, F->data + w->idx, D3DFMT_INDEX16,
                                          F->data + w->verts - (size_t)w->lo * w->stride, w->stride);
            else
                O->DrawPrimitiveUP(g_d, w->pt, w->prims, F->data + w->verts, w->stride);
            break;
        }
        default: break;
        }
    }
    O->EndScene(g_d);
}

static void release_targets(Frame *f)
{
    if (f->rt)
        IDirect3DSurface9_Release(f->rt);
    if (f->ds)
        IDirect3DSurface9_Release(f->ds);
    f->rt = f->ds = NULL;
}

/* REJET_SMOOTHSHOT=<n>: twelve halfway pictures from the nth on (h) and the frames after them (n), as smooth_*.bmp. */
static void picture(IDirect3DSurface9 *src, const char *name)
{
    D3DSURFACE_DESC sd;
    IDirect3DSurface9 *m = NULL;
    D3DLOCKED_RECT lr;
    FILE *f;
    IDirect3DSurface9_GetDesc(src, &sd);
    if (FAILED(O->CreateOffscreenPlainSurface(g_d, sd.Width, sd.Height, sd.Format, D3DPOOL_SYSTEMMEM, &m, NULL)))
        return;
    if (SUCCEEDED(O->GetRenderTargetData(g_d, src, m)) && SUCCEEDED(IDirect3DSurface9_LockRect(m, &lr, NULL, D3DLOCK_READONLY))) {
        f = fopen(name, "wb");
        if (f) {
            BITMAPFILEHEADER h = {0x4D42, 54 + sd.Width * sd.Height * 4, 0, 0, 54};
            BITMAPINFOHEADER b = {40, (LONG)sd.Width, -(LONG)sd.Height, 1, 32, 0, 0, 0, 0, 0, 0};
            fwrite(&h, sizeof h, 1, f), fwrite(&b, sizeof b, 1, f);
            for (UINT y = 0; y < sd.Height; y++)
                fwrite((BYTE *)lr.pBits + (size_t)y * lr.Pitch, 4, sd.Width, f);
            fclose(f);
        }
        IDirect3DSurface9_UnlockRect(m);
    }
    IDirect3DSurface9_Release(m);
}

int smooth_halfway(IDirect3DSurface9 *bb, int late)
{
    static long shot = -1, count;
    static State *mid;
    static int *at;
    static float far_most, turn_most;
    static unsigned cap, shown, cuts, paired, drawn, frames;
    static double spent, most;
    const double t0 = ms();
    unsigned n = 0, found = 0, three_d = 0;
    int cut = 0;
    D3DSURFACE_DESC sd;
    IDirect3DSurface9 *rt = NULL, *ds = NULL;
    Frame *swap;
    if (!g_on || !g_rec)
        return 0;
    g_rec = 0;
    F->good = F->ndraws > 0;
    if (late)
        goto done;
    g_far_was = g_far, g_turn_was = g_turn;
    g_far = g_turn = 0;
    if (!P->good || !F->good)
        goto done;
    if (F->ndraws * 2 + 2 > cap) {
        cap = F->ndraws * 2 + 512;
        mid = (State *)realloc(mid, cap * sizeof *mid);
        at = (int *)realloc(at, cap * sizeof *at);
        if (!mid || !at) {
            cap = 0;
            goto done;
        }
    }
    for (int i = (int)P->ndraws - 1; i >= 0; i--) { /* so that the first comes first */
        Draw *q = &P->draws[i];
        q->used = 0;
        q->next_key = P->key_first[q->key % BUCKETS], P->key_first[q->key % BUCKETS] = i;
        q->next_like = P->like_first[q->like % BUCKETS], P->like_first[q->like % BUCKETS] = i;
    }
    if (!camera_move()) { /* nothing to go by: a menu, or nothing yet */
        memset(&g_cam, 0, sizeof g_cam);
        for (int k = 0; k < 4; k++)
            g_cam.m[k][k] = 1;
    }
    cut = g_far > 3 * g_far_was + 3 || g_turn > 3 * g_turn_was + 4;
    g_reach = 8 + 1.5f * g_far;
    if (!cut) {
        const D3DMATRIX h = half_back();
        unsigned fs = ~0u, ps = ~0u;
        for (unsigned i = 0; i < F->ndraws; i++) {
            const Draw *w = &F->draws[i], *q = partner(w);
            const State *now = &F->states[w->state];
            three_d += is_world(w) || w->bone;
            if (!q) {
                mid[n] = *now;
                see_from(&mid[n++], w, &h);
                fs = ~0u;
            }
            else {
                found += is_world(w) || w->bone;
                if (w->state != fs || q->state != ps) {
                    between(&mid[n++], &P->states[q->state], now);
                    fs = w->state, ps = q->state;
                }
            }
            at[i] = (int)n - 1;
        }
    }
    frames++, drawn += three_d, paired += found;
    if (cut || found * 2 < three_d) {
        cuts++;
        if (cut) /* it says nothing about the next */
            g_far = g_far_was, g_turn = g_turn_was;
        goto done;
    }
    if (!g_kept) {
        IDirect3DSurface9_GetDesc(bb, &sd);
        if (FAILED(O->CreateRenderTarget(g_d, sd.Width, sd.Height, sd.Format, D3DMULTISAMPLE_NONE, 0, FALSE, &g_kept, NULL))) {
            g_kept = NULL;
            goto done;
        }
    }
    O->StretchRect(g_d, bb, NULL, g_kept, NULL, D3DTEXF_NONE);
    O->GetRenderTarget(g_d, 0, &rt);
    O->GetDepthStencilSurface(g_d, &ds);
    if (!g_end)
        O->CreateStateBlock(g_d, D3DSBT_ALL, &g_end);
    IDirect3DStateBlock9_Capture(g_end);
    O->SetRenderTarget(g_d, 0, F->rt);
    O->SetDepthStencilSurface(g_d, F->ds);
    IDirect3DStateBlock9_Apply(g_start);
    go_over(mid, at);
    O->SetRenderTarget(g_d, 0, rt);
    O->SetDepthStencilSurface(g_d, ds);
    IDirect3DStateBlock9_Apply(g_end);
    if (rt)
        IDirect3DSurface9_Release(rt);
    if (ds)
        IDirect3DSurface9_Release(ds);
    if (shot < 0)
        shot = env_long("REJET_SMOOTHSHOT", 0);
    if (shot && ++count >= shot && count < shot + 12) {
        char name[32];
        snprintf(name, sizeof name, "smooth_%02ldh.bmp", count - shot);
        picture(bb, name);
        snprintf(name, sizeof name, "smooth_%02ldn.bmp", count - shot);
        picture(g_kept, name);
    }
    {
        char name[MAX_PATH]; /* F9: this one beside the frame itself */
        if (capture_burst_shot(name, sizeof name)) {
            strcat_s(name, sizeof name, "h.bmp");
            picture(bb, name);
        }
    }
    far_most = fmaxf(far_most, g_far), turn_most = fmaxf(turn_most, g_turn);
    shown++;
    cut = -1;
done:
    release_targets(F);
    swap = F, F = P, P = swap;
    spent += ms() - t0;
    most = fmax(most, ms() - t0);
    if (frames >= 3600) { /* about a minute */
        log_printf("smooth: %u of %u frames with one halfway, %u cuts; %.1f%% of %u draws paired, %u refused; "
                   "%.2f ms a frame, at most %.2f; camera at most %.1f far, %.1f degrees\n",
                   shown, frames, cuts, 100.0 * paired / (drawn ? drawn : 1), drawn / frames, g_refused, spent / frames,
                   most, far_most, turn_most);
        far_most = turn_most = 0, g_refused = 0;
        shown = cuts = paired = drawn = frames = 0;
        spent = most = 0;
    }
    return cut == -1;
}

void smooth_whole(IDirect3DSurface9 *bb)
{
    O->StretchRect(g_d, g_kept, NULL, bb, NULL, D3DTEXF_NONE);
}

void smooth_drop(void)
{
    g_rec = 0;
    P->good = 0;
}

void smooth_frame_begin(void)
{
    if (!g_on)
        return;
    clear_frame(F);
    release_targets(F);
    O->GetRenderTarget(g_d, 0, &F->rt);
    O->GetDepthStencilSurface(g_d, &F->ds);
    if (!g_start)
        O->CreateStateBlock(g_d, D3DSBT_ALL, &g_start);
    IDirect3DStateBlock9_Capture(g_start);
    g_rec = 1;
    g_new = 1;
}

void smooth_lost(void)
{
    if (!O)
        return;
    g_rec = 0;
    for (int i = 0; i < 2; i++)
        clear_frame(&g_f[i]), release_targets(&g_f[i]);
    if (g_kept)
        IDirect3DSurface9_Release(g_kept);
    if (g_start)
        IDirect3DStateBlock9_Release(g_start);
    if (g_end)
        IDirect3DStateBlock9_Release(g_end);
    g_kept = NULL, g_start = g_end = NULL;
    memset(g_blocks, 0, sizeof g_blocks);
}

/* A method table and what can be read of what's behind it. */
static void copy_table(void *to, const void *table, size_t size)
{
    const BYTE *from = (const BYTE *)table;
    size_t done = 0;
    while (done < size) {
        MEMORY_BASIC_INFORMATION m;
        size_t n;
        if (!VirtualQuery(from + done, &m, sizeof m) || m.State != MEM_COMMIT || (m.Protect & (PAGE_NOACCESS | PAGE_GUARD)))
            return;
        n = (size_t)((const BYTE *)m.BaseAddress + m.RegionSize - (from + done));
        if (n > size - done)
            n = size - done;
        memcpy((BYTE *)to + done, from + done, n);
        done += n;
    }
}

static int first_time(IDirect3DDevice9Ex *dev)
{
    for (int i = 0; i < 2; i++) {
        if (!g_f[i].draws && !(g_f[i].draws = (Draw *)calloc(MAX_DRAWS, sizeof(Draw))))
            return 0;
        clear_frame(&g_f[i]);
    }
    copy_table(&g_table, dev->lpVtbl, sizeof g_table);
    g_own = g_table;
    O = &g_own.t; /* a copy: Direct3D's own table is in the device, and goes once it's let go of */
    g_vt.SetRenderState = h_rs, g_vt.SetSamplerState = h_ss, g_vt.SetTextureStageState = h_tss, g_vt.SetTexture = h_tex;
    g_vt.SetVertexShader = h_vs, g_vt.SetPixelShader = h_ps, g_vt.SetFVF = h_fvf, g_vt.SetVertexDeclaration = h_decl;
    g_vt.SetRenderTarget = h_rt, g_vt.SetDepthStencilSurface = h_ds, g_vt.SetVertexShaderConstantF = h_vsc;
    g_vt.SetPixelShaderConstantF = h_psc, g_vt.SetTransform = h_xf, g_vt.SetMaterial = h_mat, g_vt.SetLight = h_light;
    g_vt.LightEnable = h_lighton, g_vt.SetViewport = h_vp, g_vt.SetScissorRect = h_sc, g_vt.Clear = h_clear;
    g_vt.StretchRect = h_sr, g_vt.DrawPrimitiveUP = h_dp, g_vt.DrawIndexedPrimitiveUP = h_dip;
    g_vt.CreateStateBlock = h_csb;
    return 1;
}

void smooth_set(IDirect3DDevice9Ex *dev, int on)
{
    if (on) { /* what a new device has, or one just reset */
        memset(&g_now, 0, sizeof g_now);
        for (int i = 0; i < XFORMS; i++)
            for (int k = 0; k < 4; k++)
                g_now.x[i].m[k][k] = 1;
        g_vs = NULL, g_fvf = 0, g_tex0 = NULL, g_new = 1;
    }
    if (on == g_on || (on && !O && !first_time(dev)))
        return;
    g_d = dev;
    dev->lpVtbl = on ? &g_vt : &g_own.t;
    g_on = on;
    log_printf("smooth: high frame rate mode %s\n", on ? "on" : "off");
}

int smooth_is_set(void)
{
    return g_on;
}
