/* KOSMOS Maths tests: the record strips_check.c hands to strips_kernels.c, and the loop written the
   plain way

   strips_jobs.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM
*/

#ifndef STRIPS_JOBS_H
#define STRIPS_JOBS_H

#include <stdint.h>

#define STRIPS_SQ_BASE 0xe0000000u   /* the store queues' area */
#define STRIPS_MARK    0xc1000000u   /* the first word of the stand-in clipper's vertex */

/* Send a store-queue half the way a caller does (KallistiOS's sq_flush): one PREF with a memory
   clobber, so no store to the half is dropped as overwritten. */
#define STRIPS_SQ_FLUSH(p) __asm__ __volatile__("pref @%0" : : "r"(p) : "memory")

/* One run of one form. In: the batch (addresses in the interpreter's RAM) and the walk's settings;
   ring 1 sends to the store queues, 0 writes to out. Out: what the run left. The three forms: 0 the
   routine, 1 its plain C form, 2 the loop written the plain way (run only when the kernels were
   built with -ffp-contract=fast: plain = 1). */
typedef struct {
    uint32_t xf, codes, argb, idx, count;
    uint32_t budget, reserve, reject, clip, cull, oargb;
    float sx, sy, cx, cy, zs;
    uint32_t ring, out, log, log_cap;
    uint32_t addr_out, n_log, budget_out, tris, strips, calls, next, strip_end, odd, plain;
} job_strips_t;

/* The stand-in for the caller's clipper: it records the triangle, sends one vertex of its own (the
   mark, the three indices) the way the walk sends, and spends 1 to 3 vertices of the budget (never
   more than is left). */
static inline uintptr_t strips_clip_stub(job_strips_t *j, uintptr_t a, int ring, uint32_t ia,
                                         uint32_t ib, uint32_t ic, uint32_t *budget) {
    uint32_t *log = (uint32_t *)(uintptr_t)j->log;
    uint32_t *o;
    uint32_t cost = 1u + (ia + ib + ic) % 3u;

    if (j->n_log < j->log_cap) {
        log[3 * j->n_log] = ia;
        log[3 * j->n_log + 1] = ib;
        log[3 * j->n_log + 2] = ic;
    }
    if (ring)
        a ^= 32u;
    o = (uint32_t *)a;
    o[0] = STRIPS_MARK | j->n_log;
    o[1] = ia;
    o[2] = ib;
    o[3] = ic;
    o[4] = 0u;
    o[5] = 0u;
    o[6] = 0u;
    o[7] = 0u;
    if (ring)
        STRIPS_SQ_FLUSH(o);
    else
        a += 32u;
    j->n_log++;
    *budget -= cost < *budget ? cost : *budget;
    return a;
}

/* One run of the fan sender. In: the polygon and its colours (addresses in the interpreter's RAM),
   n, stride, keep and the settings; ring as above. Out: the address back. The two forms: 0 the
   routine, 1 the sender written the plain way (run only with -ffp-contract=fast: plain = 1). */
typedef struct {
    uint32_t poly;
    uint32_t argb;
    uint32_t n;
    uint32_t stride;
    uint32_t keep;
    uint32_t oargb;
    uint32_t ring;
    uint32_t out;
    float sx;
    float sy;
    float cx;
    float cy;
    float zs;
    uint32_t addr_out;
    uint32_t plain;
} job_fan_t;

#ifdef STRIPS_PLAIN_LOOP
typedef struct {
    const float *xf;
    const uint32_t *xa;
    uint32_t oconst;
    float cx, cy, sx, sy, zs;
} strips_plain_ctx_t;

typedef struct {
    strips_plain_ctx_t s;
    uint32_t vl, acc;
    int32_t pending;
} strips_plain_state_t;

/* What a caller has before it uses the routine: a vertex sent with the products kept apart from the
   reciprocal (the barrier), the facing test through SH4ZAM's cross and dot products, written the
   plain way. The stores are in the PVR's word order. */
static inline __attribute__((always_inline)) uintptr_t
strips_plain_send(const strips_plain_ctx_t *s, uintptr_t a, int ring, uint32_t i,
                  uint32_t flags) {
    const float *v = &s->xf[i * 8u];
    const float vx = v[0], vy = v[1], vz = v[2], vu = v[3], vv = v[4];
    const uint32_t argb = s->xa[i], oargb = s->oconst;
    const float inv = shz_invf_fsrra(vz);
    float px = vx * s->sx, py = vy * s->sy;
    __asm__("" : "+f" (px), "+f" (py));
    const float sx_ = s->cx + px * inv, sy_ = s->cy - py * inv;
    float *out;

    if (ring)
        a ^= 32u;
    out = (float *)a;
    ((shz_alias_uint32_t *)out)[0] = flags;
    out[1] = sx_;
    out[2] = sy_;
    out[3] = inv * s->zs;
    out[4] = vu;
    out[5] = vv;
    ((shz_alias_uint32_t *)out)[6] = argb;
    ((shz_alias_uint32_t *)out)[7] = oargb;
    if (ring)
        SHZ_PREFETCH(out);
    else
        a += 32u;
    return a;
}

static inline __attribute__((always_inline)) int
strips_plain_back_facing(const float *a, const float *b, const float *c) {
    shz_vec3_t normal = shz_vec3_cross(shz_vec3_init(b[0], b[1], b[2]),
                                       shz_vec3_init(c[0], c[1], c[2]));
    return shz_vec3_dot(shz_vec3_init(a[0], a[1], a[2]), normal) <= 0.0f;
}

static inline __attribute__((always_inline)) uintptr_t
strips_plain_tri(job_strips_t *j, strips_plain_state_t *t, const uint8_t *xo, uintptr_t a, int ring,
                 uint32_t ia, uint32_t ib, uint32_t ic, int odd, int cull, uint32_t reject,
                 uint32_t clip) {
    const float *xfp = t->s.xf;
    const uint8_t oa = xo[ia], ob = xo[ib], oc = xo[ic];
    const float *pa = &xfp[ia * 8u], *pb = &xfp[ib * 8u], *pc = &xfp[ic * 8u];

    if ((oa & ob & oc & reject) ||
        (cull && (odd ? strips_plain_back_facing(pb, pa, pc)
                      : strips_plain_back_facing(pa, pb, pc)))) {
        if (t->pending >= 0) {
            a = strips_plain_send(&t->s, a, ring, (uint32_t)t->pending, KSMA_STRIPS_VERTEX_EOL);
            t->pending = -1;
        }
        return a;
    }
    if ((oa | ob | oc) & clip) {
        if (t->pending >= 0) {
            a = strips_plain_send(&t->s, a, ring, (uint32_t)t->pending, KSMA_STRIPS_VERTEX_EOL);
            t->pending = -1;
        }
        if (odd)
            return strips_clip_stub(j, a, ring, ib, ia, ic, &t->vl);
        return strips_clip_stub(j, a, ring, ia, ib, ic, &t->vl);
    }
    if (t->pending < 0) {
        a = strips_plain_send(&t->s, a, ring, ia, KSMA_STRIPS_VERTEX);
        t->pending = (int32_t)ib;
        t->vl -= 2;
        t->acc += 1u << 20;
    }
    a = strips_plain_send(&t->s, a, ring, (uint32_t)t->pending, KSMA_STRIPS_VERTEX);
    t->pending = (int32_t)ic;
    t->vl -= 1;
    t->acc += 1;
    return a;
}

/* the walk of a batch, as a caller writes it: one call, the clipper called in place */
static inline uintptr_t strips_plain_loop(job_strips_t *j, uintptr_t a, int ring) {
    strips_plain_state_t t = { { (const float *)(uintptr_t)j->xf,
                                 (const uint32_t *)(uintptr_t)j->argb, j->oargb, j->cx, j->cy,
                                 j->sx, j->sy, j->zs },
                               j->budget, 0, -1 };
    const uint8_t *xo = (const uint8_t *)(uintptr_t)j->codes;
    const uint16_t *p = (const uint16_t *)(uintptr_t)j->idx, *const end = p + j->count;
    const uint32_t reserve = j->reserve, reject = j->reject & 0xffu, clip = j->clip & 0xffu;
    const int cull = j->cull != 0u;

    while (p < end && t.vl > reserve) {
        uint32_t tris = *p++;
        const uint16_t *st = p;
        p += tris;
        if (p > end)
            break;
        tris = tris >= 3 ? tris - 2 : 0;
        while (tris && t.vl > reserve) {
            a = strips_plain_tri(j, &t, xo, a, ring, st[0], st[1], st[2], 0, cull, reject, clip);
            if (!--tris || t.vl <= reserve)
                break;
            a = strips_plain_tri(j, &t, xo, a, ring, st[1], st[2], st[3], 1, cull, reject, clip);
            st += 2;
            tris--;
        }
        if (t.pending >= 0) {
            a = strips_plain_send(&t.s, a, ring, (uint32_t)t.pending, KSMA_STRIPS_VERTEX_EOL);
            t.pending = -1;
        }
    }
    j->budget_out = t.vl;
    j->tris = t.acc & 0xfffffu;
    j->strips = t.acc >> 20;
    return a;
}

/* What a caller has before it uses the fan sender: each kept fan triangle sent as three vertices,
   each vertex projected where it is sent, cx + x inv sx and cy - y inv sy, written the plain
   way. */
static inline uintptr_t fan_plain_send(const job_fan_t *j, uintptr_t a, int ring) {
    const float *poly = (const float *)(uintptr_t)j->poly;
    const uint32_t *argb = (const uint32_t *)(uintptr_t)j->argb;
    uint32_t i;
    uint32_t c;

    for (i = 1u; i + 1u < j->n; i++) {
        const uint32_t ix[3] = { 0u, i, i + 1u };

        if (!((j->keep >> (i - 1u)) & 1u))
            continue;
        for (c = 0u; c < 3u; c++) {
            const float *v = poly + ix[c] * j->stride;
            const shz_alias_uint32_t *vw = (const shz_alias_uint32_t *)v;
            const float inv = shz_invf_fsrra(v[2]);
            ksma_strips_vtx_t *o;

            if (ring)
                a ^= 32u;
            o = (ksma_strips_vtx_t *)a;
            o->flags = c == 2u ? KSMA_STRIPS_VERTEX_EOL : KSMA_STRIPS_VERTEX;
            o->argb = argb[ix[c]];
            o->oargb = j->oargb;
            o->x = j->cx + v[0] * inv * j->sx;
            o->y = j->cy - v[1] * inv * j->sy;
            o->z = inv * j->zs;
            o->u = vw[3];
            o->v = vw[4];
            if (ring)
                STRIPS_SQ_FLUSH(o);
            else
                a += 32u;
        }
    }
    return a;
}
#endif

#endif /* STRIPS_JOBS_H */
