/* Decals on walls: decalkit.h. */
#include "d3d/decalkit.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define MAX_PASSES 16384    /* passes remembered before starting over */
#define MAX_TRIS 400000     /* triangles remembered before starting over (about 23 MB) */
#define PASS_SLOTS 32768    /* pass lookup table (twice MAX_PASSES) */
#define CAND_SLOTS 4096     /* passes seen once, waiting for a second frame (overwritten freely) */
#define PLANE_SLOTS 65536   /* plane buckets */
#define MAX_PARTNERS 8
#define NORMAL_STEPS 16.0f  /* a normal's components are bucketed in 1/16ths */
#define SAME_PLANE 0.9995f  /* cosine of the largest angle between a decal and its wall (1.8 degrees) */
#define RELEARN_FRAMES 600  /* a pass whose vertices change sooner than this after the last change is moving */
#define COPLANAR 0.01f      /* closer than this (model units) counts as on the plane: the later pass wins the tie */

/* A partner: the pass, the plane they share (normal pointing into one half-space, as filed) and how far this pass
 * lies along that normal from the partner's surface. */
typedef struct Partner {
    int pass;
    float n[3], d, gap;
} Partner;

typedef struct Pass {
    const void *verts, *idx;
    unsigned count, prim, sum, where; /* sum: the vertices it draws; where: its world matrix */
    unsigned stride, learned_frame, drawn_frame, next_tri; /* next_tri: learning's progress */
    float world[16];
    int has_world, queued, layer, moving;
    Partner partners[MAX_PARTNERS];
    int npartners;
} Pass;

typedef struct Cand {
    const void *verts, *idx;
    unsigned count, prim, sum, where, frame;
} Cand;

typedef struct Tri {
    float p[3][3], n[3], d; /* world space */
    float lo[3], hi[3];     /* its bounds, grown by DECAL_GAP */
    int pass, next;         /* next in its plane bucket, or -1 */
} Tri;

struct DecalKit {
    Pass *passes;
    unsigned npasses;
    int *pass_slot; /* PASS_SLOTS entries: pass index + 1, or 0 */
    Cand *cand;
    Tri *tris;
    unsigned ntris, pairs;
    int *bucket; /* PLANE_SLOTS heads: triangle index, or -1 */
    int *queue;  /* passes waiting to be learned (a ring of MAX_PASSES) */
    unsigned qhead, qtail;
    unsigned frame;
};

static void reset(DecalKit *k)
{
    k->npasses = k->ntris = k->pairs = k->qhead = k->qtail = 0;
    memset(k->pass_slot, 0, sizeof(int) * PASS_SLOTS);
    memset(k->cand, 0, sizeof(Cand) * CAND_SLOTS);
    memset(k->bucket, 0xFF, sizeof(int) * PLANE_SLOTS);
}

DecalKit *decal_new(void)
{
    DecalKit *k = (DecalKit *)calloc(1, sizeof *k);
    if (!k)
        return NULL;
    k->passes = (Pass *)malloc(sizeof(Pass) * MAX_PASSES);
    k->pass_slot = (int *)malloc(sizeof(int) * PASS_SLOTS);
    k->cand = (Cand *)malloc(sizeof(Cand) * CAND_SLOTS);
    k->tris = (Tri *)malloc(sizeof(Tri) * MAX_TRIS);
    k->bucket = (int *)malloc(sizeof(int) * PLANE_SLOTS);
    k->queue = (int *)malloc(sizeof(int) * MAX_PASSES);
    if (!k->passes || !k->pass_slot || !k->cand || !k->tris || !k->bucket || !k->queue) {
        decal_free(k);
        return NULL;
    }
    reset(k);
    return k;
}

void decal_free(DecalKit *k)
{
    if (!k)
        return;
    free(k->passes);
    free(k->pass_slot);
    free(k->cand);
    free(k->tris);
    free(k->bucket);
    free(k->queue);
    free(k);
}

void decal_stats(const DecalKit *k, unsigned *passes, unsigned *tris, unsigned *pairs)
{
    *passes = k ? k->npasses : 0;
    *tris = k ? k->ntris : 0;
    *pairs = k ? k->pairs : 0;
}

static unsigned mix(unsigned h, unsigned v)
{
    h ^= v + 0x9E3779B9u + (h << 6) + (h >> 2);
    return h;
}

static unsigned mix_floats(unsigned h, const float *f, int n)
{
    for (int i = 0; i < n; i++) {
        unsigned w;
        memcpy(&w, &f[i], 4);
        h = mix(h, w);
    }
    return h;
}

static const float *vertex(const unsigned char *verts, unsigned stride, const unsigned short *idx, unsigned i)
{
    return (const float *)(verts + (size_t)(idx ? idx[i] : i) * stride);
}

static unsigned tri_count(unsigned prim, unsigned count)
{
    switch (prim) {
    case 5: return count / 3;
    case 6: return count >= 3 ? count - 2 : 0;
    case 8: return count / 4 * 2;
    default: return 0;
    }
}

static void tri_corners(unsigned prim, unsigned t, unsigned v[3])
{
    switch (prim) {
    case 5: v[0] = 3 * t, v[1] = 3 * t + 1, v[2] = 3 * t + 2; break;
    case 6: v[0] = t, v[1] = t + 1, v[2] = t + 2; break;
    default: v[0] = 4 * (t / 2), v[1] = v[0] + 1 + (t & 1), v[2] = v[0] + 2 + (t & 1); break;
    }
}

/* A fingerprint of the vertices a pass draws (its first, middle and last), so a reused buffer is noticed. */
static unsigned pass_sum(const unsigned char *verts, unsigned stride, const unsigned short *idx, unsigned count)
{
    unsigned h = mix_floats(count, vertex(verts, stride, idx, 0), 3);
    h = mix_floats(h, vertex(verts, stride, idx, count / 2), 3);
    h = mix_floats(h, vertex(verts, stride, idx, count - 1), 3);
    if (idx)
        h = mix(mix(h, idx[0]), idx[count - 1]);
    return h;
}

static unsigned key_hash(const void *verts, const void *idx, unsigned count, unsigned prim)
{
    return mix(mix(mix((unsigned)(uintptr_t)verts, (unsigned)(uintptr_t)idx), count), prim);
}

static unsigned bucket_of(int qx, int qy, int qz, int qd)
{
    return mix(mix(mix(mix(0, (unsigned)qx), (unsigned)qy), (unsigned)qz), (unsigned)qd) & (PLANE_SLOTS - 1);
}

static int quant(float v, float step)
{
    return (int)floorf(v * step + 0.5f);
}

/* Planes are filed by their normal pointing into one half-space, so a surface facing the other way is found too. */
static float filed_sign(const float n[3])
{
    int flip = n[0] < -1e-6f || (fabsf(n[0]) <= 1e-6f && (n[1] < -1e-6f || (fabsf(n[1]) <= 1e-6f && n[2] < 0.0f)));
    return flip ? -1.0f : 1.0f;
}

static void canonical(const float n[3], float d, int q[4])
{
    float s = filed_sign(n);
    q[0] = quant(s * n[0], NORMAL_STEPS), q[1] = quant(s * n[1], NORMAL_STEPS), q[2] = quant(s * n[2], NORMAL_STEPS);
    q[3] = quant(s * d, 1.0f);
}

static int plane(const float p[3][3], float n[3], float *d)
{
    float a[3], b[3], len;
    for (int i = 0; i < 3; i++)
        a[i] = p[1][i] - p[0][i], b[i] = p[2][i] - p[0][i];
    n[0] = a[1] * b[2] - a[2] * b[1];
    n[1] = a[2] * b[0] - a[0] * b[2];
    n[2] = a[0] * b[1] - a[1] * b[0];
    len = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (!(len > 1e-6f))
        return 0;
    for (int i = 0; i < 3; i++)
        n[i] /= len;
    *d = n[0] * p[0][0] + n[1] * p[0][1] + n[2] * p[0][2];
    return 1;
}

/* Whether point q (on or near the plane with normal n) is strictly inside triangle p, seen along n. */
static int inside(const float p[3][3], const float n[3], const float q[3])
{
    int ax = fabsf(n[0]) > fabsf(n[1]) ? (fabsf(n[0]) > fabsf(n[2]) ? 0 : 2) : (fabsf(n[1]) > fabsf(n[2]) ? 1 : 2);
    int u = ax == 0 ? 1 : 0, v = ax == 2 ? 1 : 2;
    float x[3], y[3], area, b0, b1;
    for (int i = 0; i < 3; i++)
        x[i] = p[i][u] - q[u], y[i] = p[i][v] - q[v];
    area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
    if (fabsf(area) < 1e-9f)
        return 0;
    b0 = (x[1] * y[2] - x[2] * y[1]) / area;
    b1 = (x[2] * y[0] - x[0] * y[2]) / area;
    return b0 > 1e-4f && b1 > 1e-4f && 1.0f - b0 - b1 > 1e-4f;
}

static void centroid(const float p[3][3], float c[3])
{
    for (int i = 0; i < 3; i++)
        c[i] = (p[0][i] + p[1][i] + p[2][i]) / 3.0f;
}

/* Triangle a lies on triangle b (or b on a): on the same plane either way round, within DECAL_GAP, one's middle
 * inside the other. *gap: how far a lies from b's plane along b's filed normal. */
static int on_top(const Tri *a, const Tri *b, float *gap)
{
    float ca[3], cb[3];
    if (fabsf(a->n[0] * b->n[0] + a->n[1] * b->n[1] + a->n[2] * b->n[2]) < SAME_PLANE)
        return 0;
    centroid(a->p, ca);
    *gap = b->n[0] * ca[0] + b->n[1] * ca[1] + b->n[2] * ca[2] - b->d;
    if (fabsf(*gap) > DECAL_GAP)
        return 0;
    centroid(b->p, cb);
    if (!inside(b->p, b->n, ca) && !inside(a->p, a->n, cb))
        return 0;
    *gap *= filed_sign(b->n); /* along the filed normal */
    return 1;
}

static void add_partner(DecalKit *k, int a, int b, const Tri *tb, float gap)
{
    Pass *p = &k->passes[a], *q = &k->passes[b];
    float s = filed_sign(tb->n);
    for (int i = 0; i < p->npartners; i++)
        if (p->partners[i].pass == b)
            return;
    if (p->npartners >= MAX_PARTNERS || q->npartners >= MAX_PARTNERS)
        return;
    {
        Partner *pa = &p->partners[p->npartners++], *pb = &q->partners[q->npartners++];
        for (int i = 0; i < 3; i++)
            pa->n[i] = pb->n[i] = s * tb->n[i];
        pa->d = pb->d = s * tb->d;
        pa->pass = b, pa->gap = gap;
        pb->pass = a, pb->gap = -gap;
    }
    k->pairs++;
}

static void to_world(const float *m, const float *v, float out[3])
{
    if (!m) {
        memcpy(out, v, sizeof(float[3]));
        return;
    }
    for (int i = 0; i < 3; i++)
        out[i] = v[0] * m[i] + v[1] * m[4 + i] + v[2] * m[8 + i] + m[12 + i];
}

/* Learning, a little at a time (decal_learn): each of a pass's triangles is compared with those filed so far, then
 * filed itself, so a pass never pairs with itself. Returns the comparisons made; stops after budget. */
static unsigned learn(DecalKit *k, int pi, unsigned budget)
{
    Pass *p = &k->passes[pi];
    unsigned n = tri_count(p->prim, p->count), done = 0;
    const float *world = p->has_world ? p->world : NULL;
    while (p->next_tri < n && k->ntris < MAX_TRIS && done < budget) {
        unsigned v[3], b;
        int q[4];
        Tri *tr = &k->tris[k->ntris];
        tri_corners(p->prim, p->next_tri++, v);
        for (int i = 0; i < 3; i++)
            to_world(world, vertex((const unsigned char *)p->verts, p->stride, (const unsigned short *)p->idx, v[i]),
                     tr->p[i]);
        if (!plane((const float(*)[3])tr->p, tr->n, &tr->d))
            continue;
        for (int i = 0; i < 3; i++) {
            tr->lo[i] = fminf(tr->p[0][i], fminf(tr->p[1][i], tr->p[2][i])) - DECAL_GAP;
            tr->hi[i] = fmaxf(tr->p[0][i], fmaxf(tr->p[1][i], tr->p[2][i])) + DECAL_GAP;
        }
        tr->pass = pi;
        canonical(tr->n, tr->d, q);
        for (int dx = -1; dx <= 1; dx++)
            for (int dy = -1; dy <= 1; dy++)
                for (int dz = -1; dz <= 1; dz++)
                    for (int dd = -1; dd <= 1; dd++)
                        for (int o = k->bucket[bucket_of(q[0] + dx, q[1] + dy, q[2] + dz, q[3] + dd)]; o >= 0;
                             o = k->tris[o].next) {
                            const Tri *other = &k->tris[o];
                            float gap;
                            done++;
                            if (other->pass == pi || other->lo[0] > tr->hi[0] || other->hi[0] < tr->lo[0] ||
                                other->lo[1] > tr->hi[1] || other->hi[1] < tr->lo[1] || other->lo[2] > tr->hi[2] ||
                                other->hi[2] < tr->lo[2])
                                continue;
                            if (on_top(tr, other, &gap))
                                add_partner(k, pi, other->pass, other, gap);
                        }
        b = bucket_of(q[0], q[1], q[2], q[3]);
        tr->next = k->bucket[b];
        k->bucket[b] = (int)k->ntris++;
    }
    return done + 1;
}

static void queue_pass(DecalKit *k, int pi)
{
    Pass *p = &k->passes[pi];
    p->next_tri = 0;
    p->npartners = 0;
    if (!p->queued) {
        p->queued = 1;
        k->queue[k->qtail++ % MAX_PASSES] = pi;
    }
}

void decal_learn(DecalKit *k, unsigned budget)
{
    unsigned done = 0;
    while (k && k->qhead != k->qtail && done < budget) {
        int pi = k->queue[k->qhead % MAX_PASSES];
        Pass *p = &k->passes[pi];
        done += learn(k, pi, budget - done);
        if (p->next_tri >= tri_count(p->prim, p->count) || k->ntris >= MAX_TRIS) {
            p->queued = 0;
            k->qhead++;
        }
    }
}

int decal_layer(DecalKit *k, unsigned frame, const float *world, const float *camera, const unsigned char *verts,
                unsigned stride, const unsigned short *idx, unsigned count, unsigned prim)
{
    unsigned sum, where, h, slot;
    int pi = -1, layer = 0;
    Pass *p;
    if (!k || !verts || stride < 12 || !tri_count(prim, count))
        return 0;
    k->frame = frame;
    sum = pass_sum(verts, stride, idx, count);
    where = world ? mix_floats(1, world, 16) : 0;
    h = mix(key_hash(verts, idx, count, prim), where); /* a model placed twice is two passes */
    for (slot = h & (PASS_SLOTS - 1); k->pass_slot[slot]; slot = (slot + 1) & (PASS_SLOTS - 1)) {
        Pass *q = &k->passes[k->pass_slot[slot] - 1];
        if (q->verts == verts && q->idx == idx && q->count == count && q->prim == prim && q->where == where) {
            pi = k->pass_slot[slot] - 1;
            break;
        }
    }
    if (pi >= 0) {
        p = &k->passes[pi];
        if (p->moving)
            return 0;
        if (p->sum != sum) { /* other vertices: moving, or a buffer reused for another area's model */
            if (frame - p->learned_frame < RELEARN_FRAMES) {
                p->moving = 1;
                return 0;
            }
            p->sum = sum;
            p->learned_frame = frame;
            queue_pass(k, pi); /* its old triangles stay filed: harmless, and cleared at the next start-over */
        }
    }
    else { /* learned only when seen in a second frame: one-off draws (streamed, rebuilt) never are */
        Cand *c = &k->cand[h & (CAND_SLOTS - 1)];
        if (!(c->verts == verts && c->idx == idx && c->count == count && c->prim == prim && c->sum == sum &&
              c->where == where && c->frame != frame)) {
            c->verts = verts, c->idx = idx, c->count = count, c->prim = prim, c->sum = sum, c->where = where;
            c->frame = frame;
            return 0;
        }
        if (k->npasses >= MAX_PASSES || k->ntris >= MAX_TRIS) { /* full: start over (rare: a long session) */
            reset(k);
            slot = h & (PASS_SLOTS - 1);
        }
        pi = (int)k->npasses++;
        p = &k->passes[pi];
        memset(p, 0, sizeof *p);
        p->verts = verts, p->idx = idx, p->count = count, p->prim = prim, p->sum = sum, p->where = where;
        p->stride = stride;
        p->learned_frame = frame;
        p->drawn_frame = frame - 1;
        if (world) {
            memcpy(p->world, world, sizeof p->world);
            p->has_world = 1;
        }
        k->pass_slot[slot] = pi + 1;
        queue_pass(k, pi);
    }
    p = &k->passes[pi];
    for (int i = 0; i < p->npartners; i++) {
        const Partner *pt = &p->partners[i];
        const Pass *q = &k->passes[pt->pass];
        int over;
        if (q->moving)
            continue;
        if (fabsf(pt->gap) < COPLANAR || !camera) /* on the plane: the later pass wins, as the depth test */
            over = q->drawn_frame == frame;
        else { /* in front of it or behind it, seen from the camera: only the one in front is pulled forward */
            float side = pt->n[0] * camera[0] + pt->n[1] * camera[1] + pt->n[2] * camera[2] - pt->d;
            over = pt->gap * side > 0.0f;
        }
        if (over) {
            int below = q->drawn_frame == frame ? q->layer : 0;
            if (below + 1 > layer)
                layer = below + 1;
        }
    }
    if (layer > DECAL_MAX_LAYER)
        layer = DECAL_MAX_LAYER;
    p->drawn_frame = frame;
    p->layer = layer;
    return layer;
}
