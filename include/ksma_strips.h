/* KOSMOS Maths: short triangle strips of view-space vertices, culled, projected and sent

   ksma_strips.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM
*/

/** \file    ksma_strips.h
    \brief   A list of short triangle strips over vertices already in view space: each
             triangle tested against the clip codes and for facing, the visible runs projected
             and sent to the tile accelerator as 32-byte vertices, and every triangle that
             needs clipping handed back to the caller in stream order.

    This is the per-triangle and per-vertex work of a world renderer that has transformed a
    batch of vertices once (positions in view space, with a clip code each) and now walks the
    batch's strips. Short strips are the case it is built for: when a strip holds one or two
    triangles, the work at a strip's start and end costs as much as the triangles, so the
    walk, the tests and the vertex send are one asm loop that keeps its state in registers.

    The inputs (ksma_strips_t, filled by the caller, then ksma_strips_begin):
    - xf: the vertices, 32 bytes each: floats x y z (view space, z the depth), then the
      words u and v (copied as they are), then 12 bytes that are not read. On a multiple of 4.
    - codes: a clip code byte per vertex. argb: a colour word per vertex (multiple of 4).
    - The index list: strips one after another, each a 16-bit count n, then n 16-bit vertex
      indices (multiple of 2). Triangle k of a strip is (s[k], s[k+1], s[k+2]) for k from 0
      to n - 3; an odd k is turned round for the facing test and for clipping (b, a, c).
    - reject_mask, clip_mask: bits of a clip code, 8 bits each. cull: 0 or 1.
    - sx, sy, cx, cy, zs, oargb: the projection and the constant offset colour.
    - budget, reserve: vertices left in the list and the floor the walk stops at.

    A triangle, in this order:
    1. Rejected when the three codes share a bit of reject_mask, or (cull) when it faces
       away: with b x c = (b1 c2 - b2 c1, b2 c0 - b0 c2, b0 c1 - b1 c0), each component one
       fused multiply-add on the rounded second product, and
       dot = fma(nz, a2, fma(nx, a0, ny a1)), the triangle faces away unless dot > 0 (a NaN
       faces away). A rejected triangle ends the run it was in.
    2. Handed back when any of the codes has a bit of clip_mask: the run is ended first, the
       triangle's indices go into `clipped` (turned round when odd) and the call returns 1.
    3. Otherwise drawn: a run starts with its first two vertices (budget - 2, one strip
       counted), then each triangle adds its third (budget - 1, one triangle counted). The
       last vertex of a run is held back until the next is known, so it goes out with the
       end-of-strip flag. A run also ends at its strip's end.
       The tile accelerator takes the first triangle of a run as an even one, and its cull
       mode goes by that winding. So an odd triangle that would start a run (after a rejected
       or handed-back one) is sent alone as the vertices b, a, c, with the end-of-strip flag
       on c (budget - 3, one strip and one triangle counted), and the next triangle starts a
       new run. Every triangle sent then winds as its source triangle does.
    The walk stops when the list ends or when budget is not above reserve (checked before
    every triangle and every strip), and then returns 0.

    The vertex sent, with inv = FSRRA(z z) (SH4ZAM's shz_invf_fsrra):
        word 0  KSMA_STRIPS_VERTEX, or KSMA_STRIPS_VERTEX_EOL for the last of a run
        x = fma(inv, x sx, cx)     the product x sx rounded, then ONE fused multiply-add
        y = fma(y sy, -inv, cy)    the product y sy rounded, then one fused multiply-add
        z = inv zs
        u, v as the vertex holds them, argb[i], oargb
    Both destinations take the same words in the same order: ksma_strips_send writes them to
    the store queues as KallistiOS's pvr_dr_target / pvr_dr_commit do (the address toggled by
    32, the 8 words stored, PREF), ksma_strips_capture writes them to RAM one after another.

    Clipping hand-off. When a call returns 1, the vertices sent so far are in the stream and
    s->clipped holds the triangle (a, b, c, already turned round when odd). The caller clips
    and sends it (a store-queue caller sends through pvr_dr_addr, which the call has updated),
    takes the vertices it spent off s->budget, and calls again: the walk resumes at the next
    triangle with no run open. The stream is the one a loop that clips in place sends.
    ksma_strips_near_send (or ksma_strips_near_clip, to RAM) clips such a triangle against
    the near plane, sends the pieces when they all fit the budget, and returns the vertices to
    take off the budget; when they do not fit it sends nothing, so the caller can start a new
    batch and clip the same triangle again (see "Drawing without holes" there).

    Counts: s->triangles and s->strips grow by what the walk drew; the vertices it sent are
    triangles + 2 strips, and s->budget went down by the same.

    Order and state: ksma_strips_begin, then the calls. Nothing else in s may change between
    calls but budget (and the caller's own fields, which the walk does not read).
    FPSCR: the SH-4 loop saves the caller's FPSCR, clears PR (bit 19, single precision) and SZ
    (bit 20, the size of an FMOV), and gives the word back; RM (the rounding mode) and DN (bit
    18, denormals flushed to zero) stay the caller's, so the loop rounds as the C form does.
    Limits: budget - reserve at most 32768 at each call; reserve at least 2.

    Alignment: s on a multiple of 4; xf, argb on 4; codes any; the index list on 2; the RAM
    destination on 4 (32 for whole cache lines). The SH-4 loop makes 4-byte accesses only,
    but for the 16-bit indices and the code bytes.

    Bit-identical: the plain C form (ksma_strips_walk_c) does the arithmetic above step by
    step: each product rounded where the text says so, each fused step through
    ksma_vertex_fmaf. That is the arithmetic sh-elf-gcc (checked with 15.2.0) makes, with
    -O2 -ffast-math -ffp-contract=fast and SH4ZAM's dot product on plain multiplies
    (SHZ_SH4_DOT_FIPR off, its default), of a walk that tests facing with shz_vec3_cross and
    shz_vec3_dot and sends each vertex as cx + px inv and cy - py inv with px = x sx and
    py = y sy kept apart from inv.
    The tests prove: (a) the C form gives the words of such a loop, written the plain way and
    built with those flags, on the SH-4; (b) the SH-4 loop gives the C form's words, flags,
    order, clipped triangles and counts in the interpreter, to both destinations; (c) the
    SH-4 loop rounds the same operations GCC emits for that loop: each cross product component
    is one product, a negate and one fused multiply-add, and the dot starts from ny a1, then
    adds nx a0 and nz a2. Only the order of independent steps differs, and sy is negated once
    (y (-sy) is -(y sy) exactly). A different program's compiled loop can order its sums
    differently: check it word for word against this routine before it relies on that.
    The checks run with FPSCR.DN = 1 (KallistiOS's setting), with tiny inputs that it flushes
    to zero. Error bound: none added.

    Version: v0.11
    The effect: nothing on screen. The same vertex stream in fewer SH-4 cycles.
    Use it for: world geometry stored as short strips, transformed and clip-coded once a
      batch by the CPU (ksma_project.h makes such vertices).
*/

#ifndef KSMA_STRIPS_H
#define KSMA_STRIPS_H

#include "ksma_cdefs.h"
#include "ksma_vertex.h"   /* ksma_vertex_fmaf: one fused multiply-add on every back end */

#ifdef __cplusplus
extern "C" {
#endif

#define KSMA_STRIPS_VERTEX     0xe0000000u   /**< \brief PVR_CMD_VERTEX: a vertex of a run. */
#define KSMA_STRIPS_VERTEX_EOL 0xf0000000u   /**< \brief PVR_CMD_VERTEX_EOL: a run's last vertex. */

/** \brief A walk over one batch: what the caller fills (the first block and the masks), and
    the walk's own state. The offsets of the fields up to `clipped` are the ones the SH-4 loop
    reads. */
typedef struct ksma_strips {
    /** \brief Vertices: x y z u v and 12 bytes unread, 32 bytes each. */
    const float *xf;
    const uint8_t *codes;         /**< \brief A clip code per vertex. */
    const uint32_t *argb;         /**< \brief A colour word per vertex. */
    uint32_t oargb;               /**< \brief The offset colour of every vertex. */
    float sx;                     /**< \brief Screen x = cx + x sx / z. */
    float sy;                     /**< \brief Screen y = cy - y sy / z. */
    float cx;
    float cy;
    float zs;                     /**< \brief Depth word = zs / z. */
    const uint16_t *next;         /**< \brief The walk: the next triangle's third index. */
    const uint16_t *strip_end;    /**< \brief The walk: the end of the current strip. */
    const uint16_t *end;          /**< \brief The end of the index list. */
    uint32_t odd;                 /**< \brief The walk: 1 when the next triangle is odd. */
    uint32_t clipped[3];          /**< \brief After a return of 1: the triangle to clip. */
    uint32_t budget;              /**< \brief Vertices left in the list. */
    uint32_t reserve;             /**< \brief The walk stops when budget is not above this. */
    /** \brief Rejected when all three codes share one of these bits. */
    uint32_t reject_mask;
    uint32_t clip_mask;           /**< \brief Handed back when any code has one of these bits. */
    uint32_t cull;                /**< \brief 1: a triangle facing away is dropped. */
    uint32_t triangles;           /**< \brief Triangles drawn. */
    uint32_t strips;              /**< \brief Runs started. */
} ksma_strips_t;

#if KSMA_SH4
typedef char ksma_strips_layout_ok[(offsetof(ksma_strips_t, oargb) == 12u &&
                                    offsetof(ksma_strips_t, next) == 36u &&
                                    offsetof(ksma_strips_t, odd) == 48u &&
                                    offsetof(ksma_strips_t, clipped) == 52u) ? 1 : -1];
#endif

/* Send a store-queue half: one PREF with a memory clobber, as KallistiOS's sq_flush, so the
   compiler keeps every store to the half before it and none of them is dropped as overwritten. */
#if KSMA_SH4
#define KSMA_STRIPS_SQ_FLUSH_(p) __asm__ __volatile__("pref @%0" : : "r"(p) : "memory")
#else
#define KSMA_STRIPS_SQ_FLUSH_(p) SHZ_PREFETCH(p)
#endif

/** \brief One vertex as it is sent. */
typedef struct {
    uint32_t flags;
    float x;
    float y;
    float z;
    uint32_t u;
    uint32_t v;
    uint32_t argb;
    uint32_t oargb;
} SHZ_ALIASING ksma_strips_vtx_t;

/** \brief Start a walk over `count` 16-bit words of strips at `idx`. Sets the walk's state,
    budget and reserve, and zeroes the counts; the caller's fields stay as they are. */
SHZ_INLINE void ksma_strips_begin(ksma_strips_t *s, const uint16_t *idx, size_t count,
                                  uint32_t budget, uint32_t reserve) SHZ_NOEXCEPT {
    s->next = idx;
    s->strip_end = idx;
    s->end = idx + count;
    s->odd = 0u;
    s->budget = budget;
    s->reserve = reserve;
    s->triangles = 0u;
    s->strips = 0u;
}

/** \brief The facing test of the file comment, in plain C: 1 when (a, b, c) faces the eye. */
SHZ_FORCE_INLINE int ksma_strips_front_c(const float *a, const float *b,
                                         const float *c) SHZ_NOEXCEPT {
    const float nx = ksma_vertex_fmaf(b[1], c[2], -(b[2] * c[1]));
    const float ny = ksma_vertex_fmaf(b[2], c[0], -(b[0] * c[2]));
    const float nz = ksma_vertex_fmaf(b[0], c[1], -(b[1] * c[0]));
    const float d = ksma_vertex_fmaf(nz, a[2], ksma_vertex_fmaf(nx, a[0], ny * a[1]));

    return d > 0.0f;
}

/** \brief Send vertex i to address `a` (ring: the store queues, toggled first; otherwise RAM,
    stepped after). Returns the next address. */
SHZ_FORCE_INLINE uintptr_t ksma_strips_put_c(const ksma_strips_t *s, uintptr_t a, int ring,
                                             uint32_t i, uint32_t flags) SHZ_NOEXCEPT {
    const float *v = s->xf + 8u * i;
    const shz_alias_uint32_t *vw = (const shz_alias_uint32_t *)v;
    const float inv = shz_invf_fsrra(v[2]);
    const float px = v[0] * s->sx;
    const float py = v[1] * s->sy;
    ksma_strips_vtx_t *o;

    if (ring)
        a ^= 32u;
    o = (ksma_strips_vtx_t *)a;
    o->flags = flags;
    o->x = ksma_vertex_fmaf(inv, px, s->cx);
    o->y = ksma_vertex_fmaf(py, -inv, s->cy);
    o->z = inv * s->zs;
    o->u = vw[3];
    o->v = vw[4];
    o->argb = s->argb[i];
    o->oargb = s->oargb;
    if (ring)
        KSMA_STRIPS_SQ_FLUSH_(o);
    else
        a += 32u;
    return a;
}

/** \brief The walk in plain C: the reference the SH-4 loop is tested against, and the
    software back end. `addr`: the destination address, read and written back. Returns 1 with
    a triangle in s->clipped, 0 when the walk has stopped. */
SHZ_INLINE int ksma_strips_walk_c(ksma_strips_t *s, uintptr_t *addr, int ring) SHZ_NOEXCEPT {
    const uint16_t *t = s->next;
    const uint16_t *p = s->strip_end;
    const uint16_t *const end = s->end;
    const uint32_t reserve = s->reserve;
    const uint32_t rej = s->reject_mask & 0xffu;
    const uint32_t clp = s->clip_mask & 0xffu;
    const int cull = s->cull != 0u;
    uint32_t odd = s->odd;
    uint32_t vl = s->budget;
    uint32_t tris = 0u;
    uint32_t strips = 0u;
    uintptr_t a = *addr;
    int32_t pend = -1;
    int ret = 0;

    for (;;) {
        uint32_t ia, ib, ic, oa, ob, oc, o;
        const float *va, *vb, *vc;

        if (!(t < p && vl > reserve)) {
            uint32_t n;

            if (pend >= 0) {
                a = ksma_strips_put_c(s, a, ring, (uint32_t)pend, KSMA_STRIPS_VERTEX_EOL);
                pend = -1;
            }
            if (!(p < end && vl > reserve))
                break;
            n = *p;
            t = p + 1;
            p = t + n;
            if (p > end) {
                p = end;
                t = end;
                break;
            }
            if (n < 3u)
                t = p;
            else
                t += 2;
            odd = 0u;
            continue;
        }
        ia = t[-2];
        ib = t[-1];
        ic = t[0];
        t++;
        o = odd;
        odd ^= 1u;
        oa = s->codes[ia];
        ob = s->codes[ib];
        oc = s->codes[ic];
        va = s->xf + 8u * ia;
        vb = s->xf + 8u * ib;
        vc = s->xf + 8u * ic;
        if ((oa & ob & oc & rej) || (cull && !ksma_strips_front_c(o ? vb : va, o ? va : vb, vc))) {
            if (pend >= 0) {
                a = ksma_strips_put_c(s, a, ring, (uint32_t)pend, KSMA_STRIPS_VERTEX_EOL);
                pend = -1;
            }
            continue;
        }
        if ((oa | ob | oc) & clp) {
            if (pend >= 0)
                a = ksma_strips_put_c(s, a, ring, (uint32_t)pend, KSMA_STRIPS_VERTEX_EOL);
            s->clipped[0] = o ? ib : ia;
            s->clipped[1] = o ? ia : ib;
            s->clipped[2] = ic;
            ret = 1;
            break;
        }
        if (pend < 0 && o) {
            /* The tile accelerator reads a run's first triangle as even: an odd triangle
               that would open a run goes out alone, turned round, to keep its winding. */
            a = ksma_strips_put_c(s, a, ring, ib, KSMA_STRIPS_VERTEX);
            a = ksma_strips_put_c(s, a, ring, ia, KSMA_STRIPS_VERTEX);
            a = ksma_strips_put_c(s, a, ring, ic, KSMA_STRIPS_VERTEX_EOL);
            vl -= 3u;
            strips++;
            tris++;
            continue;
        }
        if (pend < 0) {
            a = ksma_strips_put_c(s, a, ring, ia, KSMA_STRIPS_VERTEX);
            pend = (int32_t)ib;
            vl -= 2u;
            strips++;
        }
        a = ksma_strips_put_c(s, a, ring, (uint32_t)pend, KSMA_STRIPS_VERTEX);
        pend = (int32_t)ic;
        vl -= 1u;
        tris++;
    }
    s->next = t;
    s->strip_end = p;
    s->odd = odd;
    s->budget = vl;
    s->triangles += tris;
    s->strips += strips;
    *addr = a;
    return ret;
}

/* ---- the clipper's pieces ---------------------------------------------------------------- */

#define KSMA_STRIPS_FAN_MAX 8u   /* the most vertices of a piece ksma_strips_fan_send takes */

/* One vertex of a piece, projected exactly as the strip walk projects it (ksma_strips_put_c):
   px = x sx, py = y sy, x = cx + inv px, y = cy - py inv, z = inv zs. */
SHZ_FORCE_INLINE void ksma_strips_fan_project_(const ksma_strips_t *s, ksma_strips_vtx_t *o,
                                               const float *v, uint32_t argb) SHZ_NOEXCEPT {
    const shz_alias_uint32_t *vw = (const shz_alias_uint32_t *)v;
    const float inv = shz_invf_fsrra(v[2]);

    const float px = v[0] * s->sx;
    const float py = v[1] * s->sy;

    o->x = ksma_vertex_fmaf(inv, px, s->cx);
    o->y = ksma_vertex_fmaf(py, -inv, s->cy);
    o->z = inv * s->zs;
    o->u = vw[3];
    o->v = vw[4];
    o->argb = argb;
    o->oargb = s->oargb;
}

/* Send one projected vertex with these flags, word by word; a and ring as ksma_strips_put_c. */
SHZ_FORCE_INLINE uintptr_t ksma_strips_fan_put_(uintptr_t a, int ring,
                                                const ksma_strips_vtx_t *v,
                                                uint32_t flags) SHZ_NOEXCEPT {
    ksma_strips_vtx_t *o;

    if (ring)
        a ^= 32u;
    o = (ksma_strips_vtx_t *)a;
    o->flags = flags;
    o->x = v->x;
    o->y = v->y;
    o->z = v->z;
    o->u = v->u;
    o->v = v->v;
    o->argb = v->argb;
    o->oargb = v->oargb;
    if (ring)
        KSMA_STRIPS_SQ_FLUSH_(o);
    else
        a += 32u;
    return a;
}

/** \brief Send a convex polygon from the caller's clipper as a fan: the triangle (0, i, i + 1)
    for each bit i - 1 set in keep, three vertices each, the last with the end-of-strip flag.
    poly: n vertices (3 to KSMA_STRIPS_FAN_MAX; more are not read), each `stride` floats with
    x y z u v at 0..4, in view space. argb: one packed colour per vertex. From s it reads sx,
    sy, cx, cy, zs and oargb (one offset colour for the piece); to send with another depth
    scale, pass a copy of s with that zs. a and ring as ksma_strips_put_c (ring 1: the store
    queues, each vertex in the other half; 0: RAM at a), so a store-queue run carries on from
    the strip walk's address and back. Returns the next address. It does not touch s->budget,
    triangles or strips: the caller takes 3 vertices per kept triangle off the budget, as it
    does after a triangle the walk handed back.
    Each vertex is projected once, in the strip walk's order: inv = FSRRA(z z), px = x sx and
    py = y sy rounded, x = cx + inv px and y = cy - py inv fused, z = inv zs. A vertex that
    the walk and a piece share gets the same eight words from both, so the edge between a
    strip triangle and a clipped piece has no seam. On purpose, this is not the order a
    sender written the plain way as cx + x inv sx gets from sh-elf-gcc with -ffast-math
    (inv sx first): a piece can differ from such a sender by up to 1 ulp in x and y. */
SHZ_INLINE uintptr_t ksma_strips_fan_send(const ksma_strips_t *s, uintptr_t a, int ring,
                                          const float *poly, unsigned stride, unsigned n,
                                          const uint32_t *argb, uint32_t keep) SHZ_NOEXCEPT {
    ksma_strips_vtx_t v[KSMA_STRIPS_FAN_MAX];
    unsigned i;

    if (n > KSMA_STRIPS_FAN_MAX)
        n = KSMA_STRIPS_FAN_MAX;
    for (i = 0u; i < n; i++)
        ksma_strips_fan_project_(s, &v[i], poly + i * stride, argb[i]);
    for (i = 1u; i + 1u < n; i++) {
        if (!((keep >> (i - 1u)) & 1u))
            continue;
        a = ksma_strips_fan_put_(a, ring, &v[0], KSMA_STRIPS_VERTEX);
        a = ksma_strips_fan_put_(a, ring, &v[i], KSMA_STRIPS_VERTEX);
        a = ksma_strips_fan_put_(a, ring, &v[i + 1u], KSMA_STRIPS_VERTEX_EOL);
    }
    return a;
}

/* ---- the near-plane clip ----------------------------------------------------------------- */

#define KSMA_STRIPS_NEAR_STRIDE 5u   /* floats per vertex of a clipped piece: x y z u v */

/* Each 8-bit channel of two packed colours blended by t, rounded to nearest. */
SHZ_FORCE_INLINE uint32_t ksma_strips_argb_lerp_(uint32_t a, uint32_t b,
                                                 float t) SHZ_NOEXCEPT {
    uint32_t r = 0u;
    unsigned sh;

    for (sh = 0u; sh < 32u; sh += 8u) {
        const float ca = (float)((a >> sh) & 0xffu);
        const float cb = (float)((b >> sh) & 0xffu);
        const float c = shz_clampf(shz_lerpf(ca, cb, t), 0.0f, 255.0f);

        r |= (uint32_t)(c + 0.5f) << sh;
    }
    return r;
}

/* The point where the edge from `in` (in front of the plane) to `out` (behind it) crosses
   z = near_z, with x y u v and the colour blended to it. The cut always starts from the vertex
   in front, so two triangles that share the edge get the same point. */
SHZ_FORCE_INLINE uint32_t ksma_strips_near_cut_(float *o, const float *in, uint32_t in_argb,
                                                const float *out, uint32_t out_argb,
                                                float near_z) SHZ_NOEXCEPT {
    const float t = shz_clampf(shz_divf(near_z - in[2], out[2] - in[2]), 0.0f, 1.0f);

    o[0] = shz_lerpf(in[0], out[0], t);
    o[1] = shz_lerpf(in[1], out[1], t);
    o[2] = near_z;
    o[3] = shz_lerpf(in[3], out[3], t);
    o[4] = shz_lerpf(in[4], out[4], t);
    return ksma_strips_argb_lerp_(in_argb, out_argb, t);
}

/** \brief What ksma_strips_near_clip returns when the pieces do not fit the budget: nothing was
    sent, and the triangle is still in s->clipped. */
#define KSMA_STRIPS_NEAR_NO_ROOM 0xffffffffu

/* 1 when `tris` triangles fit the budget: s->budget is above s->reserve before each of them,
   the test the walk makes before each triangle. */
SHZ_FORCE_INLINE int ksma_strips_near_fits_(const ksma_strips_t *s, unsigned tris) SHZ_NOEXCEPT {
    const uint32_t before_last = 3u * (tris - 1u);

    return s->budget > s->reserve && s->budget - s->reserve > before_last;
}

/** \brief Clip the triangle the walk handed back (s->clipped) against the plane z = near_z and
    send what is in front of it, all of it or nothing. Returns the vertices sent, which the
    caller takes off s->budget before it calls the walk again, or KSMA_STRIPS_NEAR_NO_ROOM.

    The pieces: one corner behind gives two triangles (6 vertices), two corners behind give one
    (3), no corner behind gives the triangle as it is (3), and three behind give nothing (0).
    A corner is behind when z < near_z, the test ksma_project.h's near code uses.

    Budget guard, all or nothing: the pieces are sent only when s->budget is above s->reserve
    before each of their triangles, the test the walk makes before each triangle. With reserve
    at least 2 (the walk's own limit) a call never writes more vertices than s->budget. When
    the pieces do not fit, the call sends nothing, leaves `addr` as it was and returns
    KSMA_STRIPS_NEAR_NO_ROOM (never 0, which means "all behind"). It changes nothing in s, so
    the triangle is still in s->clipped and the walk still stands just after it.

    Drawing without holes. When a batch runs out of room:
    1. The clip returns KSMA_STRIPS_NEAR_NO_ROOM: start a new batch, set s->budget to its room,
       and call the clip again on the same triangle. Then call the walk again.
    2. The walk returns 0 with s->budget not above s->reserve: it stopped before the next
       triangle with its run ended. Start a new batch, set s->budget, and call the walk again;
       it carries on from that triangle. (A return of 0 with s->budget still above s->reserve
       means the list is done.)
    Every triangle is then sent once, whole. Do not take KSMA_STRIPS_NEAR_NO_ROOM off the budget.
    A batch needs room for at least s->reserve + 4 vertices, or a triangle with one corner
    behind never fits.

    Inputs: s as the walk left it after a return of 1 (xf, argb, oargb, sx, sy, cx, cy, zs,
    clipped, budget and reserve are read). In xf, words 3 and 4 of each vertex (u and v) must be
    floats, because a cut point blends them. near_z above 0 and finite. Corner z not NaN.
    `addr` is read and written back; ring as ksma_strips_fan_send (1: the store queues, 0: RAM).
    Alignment: as the walk (s, xf, argb on 4); the RAM destination on 4, 32 for whole lines.

    The cut point: z is near_z exactly. x, y, u and v are fma(t, out - in, in) with
    t = (near_z - in.z) / (out.z - in.z) through shz_divf (FSRRA on the SH-4), always taken from
    the corner in front, so two triangles that share the edge get the same point, bit for bit.
    Each 8-bit channel of the colour is blended by the same t and rounded to nearest. The offset
    colour is s->oargb, as for every vertex.
    Error bound: each of x, y, u and v is within 2^-20 |out - in| + 2^-23 |value| of the exact
    point on the edge (FSRRA's 2^-21 relative error, carried by t, and the roundings); each
    colour channel within 1 of the exact blend. The checks hold the clip to these bounds.

    The pieces keep the triangle's winding and go out through ksma_strips_fan_send: projected
    as the strip walk projects, three vertices per triangle, the third with the end-of-strip
    flag. Only the near plane is clipped: the tile accelerator clips the screen's sides. */
SHZ_INLINE uint32_t ksma_strips_near_clip(const ksma_strips_t *s, uintptr_t *addr, int ring,
                                          float near_z) SHZ_NOEXCEPT {
    float poly[4u * KSMA_STRIPS_NEAR_STRIDE];
    uint32_t cols[4];
    unsigned n = 0u;
    unsigned i;

    for (i = 0u; i < 3u; i++) {
        const unsigned j = (i == 2u) ? 0u : i + 1u;
        const uint32_t ia = s->clipped[i];
        const uint32_t ib = s->clipped[j];
        const float *a = s->xf + 8u * ia;
        const float *b = s->xf + 8u * ib;
        const int a_front = !(a[2] < near_z);
        const int b_front = !(b[2] < near_z);
        float *o = poly + n * KSMA_STRIPS_NEAR_STRIDE;

        if (a_front) {
            o[0] = a[0];
            o[1] = a[1];
            o[2] = a[2];
            o[3] = a[3];
            o[4] = a[4];
            cols[n] = s->argb[ia];
            n++;
            o += KSMA_STRIPS_NEAR_STRIDE;
        }
        if (a_front != b_front) {
            const uint32_t i_in = a_front ? ia : ib;
            const uint32_t i_out = a_front ? ib : ia;

            cols[n] = ksma_strips_near_cut_(o, s->xf + 8u * i_in, s->argb[i_in],
                                            s->xf + 8u * i_out, s->argb[i_out], near_z);
            n++;
        }
    }
    if (n < 3u)
        return 0u;
    if (!ksma_strips_near_fits_(s, n - 2u))
        return KSMA_STRIPS_NEAR_NO_ROOM;
    *addr = ksma_strips_fan_send(s, *addr, ring, poly, KSMA_STRIPS_NEAR_STRIDE, n, cols,
                                 (1u << (n - 2u)) - 1u);
    return 3u * (n - 2u);
}

/** \brief ksma_strips_near_clip to the store queues, with the same budget guard and the same
    returns: `sq` as ksma_strips_send (&pvr_dr_addr), read and written back, and left as it was
    on KSMA_STRIPS_NEAR_NO_ROOM. */
SHZ_INLINE uint32_t ksma_strips_near_send(const ksma_strips_t *s, uint32_t *sq,
                                          float near_z) SHZ_NOEXCEPT {
    uintptr_t a = *sq;
    const uint32_t spent = ksma_strips_near_clip(s, &a, 1, near_z);

    *sq = (uint32_t)a;
    return spent;
}

#if KSMA_SH4
/* The SH-4 loop. Its state is the code position: four triangle blocks, for an even or an odd
   triangle and with a run open or not. A run's held-back vertex is always the second corner
   of the next triangle, so it needs no register of its own.
   Registers. r1 r2 r3: the corners a b c, each the index with its code byte in bits 16..23;
   r8: the next index to read (c); r9: the strip's end; r10: (runs << 16) + budget - reserve
   - 1, the low half signed (the walk goes on while it is not negative); r11 xf; r12 codes;
   r13 argb; r14 the destination; r7: reject_mask | clip_mask << 8 | cull << 31; r6: the next
   triangle's parity at a strip's end, and the end-of-strip word; r0 r4 r5 scratch.
   fr8 sx, fr9 -sy, fr10 cx, fr11 cy, fr12 zs, fr13 oargb, fr14 the vertex word, fr15 the
   list's end; fr0..fr7 a vertex or the facing test. The stack holds s and FPSCR. */

/* rd = index | code << 16, from the 16-bit index at src */
#define KSMA_ST_IX_(rd, src) \
    "mov.w   " src ", " rd "\n\t" \
    "extu.w  " rd ", " rd "\n\t" \
    "mov     " rd ", r0\n\t" \
    "mov.b   @(r0, r12), r0\n\t" \
    "extu.b  r0, r0\n\t" \
    "shll16  r0\n\t" \
    "or      r0, " rd "\n\t"

/* rp = the vertex record of corner ri, xf + 32 index; two at a time, interleaved */
#define KSMA_ST_REC2_(ri, rp, rj, rq) \
    "extu.w  " ri ", " rp "\n\t" \
    "extu.w  " rj ", " rq "\n\t" \
    "shll2   " rp "\n\t" \
    "shll2   " rq "\n\t" \
    "shll2   " rp "\n\t" \
    "shll2   " rq "\n\t" \
    "shll    " rp "\n\t" \
    "shll    " rq "\n\t" \
    "add     r11, " rp "\n\t" \
    "add     r11, " rq "\n\t"

/* T = 1 when the triangle (first, second, r3: the corners a b c) faces the eye: n = b x c,
   each component one FMUL, an FNEG and one FMAC, ny first; then the dot from ny a1, + nx a0,
   + nz a2. The record of a is made and read while the cross product runs. */
#define KSMA_ST_FACE_(first, second) \
    KSMA_ST_REC2_(second, "r5", "r3", "r6") \
    "fmov.s  @r5, fr1\n\t"                       /* b0 */ \
    "mov     #8, r0\n\t" \
    "fmov.s  @(r0, r6), fr5\n\t"                 /* c2 */ \
    "fmov.s  @(r0, r5), fr0\n\t"                 /* b2 */ \
    "mov     #4, r0\n\t" \
    "fmov.s  @(r0, r6), fr4\n\t"                 /* c1 */ \
    "fmov    fr1, fr7\n\t" \
    "fmul    fr5, fr7\n\t"                       /* b0 c2 */ \
    "fmov    fr0, fr2\n\t" \
    "fmul    fr4, fr2\n\t"                       /* b2 c1 */ \
    "fmov.s  @(r0, r5), fr6\n\t"                 /* b1 */ \
    "fmov.s  @r6, fr3\n\t"                       /* c0 */ \
    "extu.w  " first ", r4\n\t" \
    "shll2   r4\n\t" \
    "shll2   r4\n\t" \
    "fneg    fr7\n\t" \
    "fmac    fr0, fr3, fr7\n\t"                  /* ny = b2 c0 - b0 c2 */ \
    "fmul    fr6, fr3\n\t"                       /* b1 c0 */ \
    "shll    r4\n\t" \
    "add     r11, r4\n\t" \
    "fneg    fr2\n\t" \
    "fmov    fr6, fr0\n\t" \
    "fmac    fr0, fr5, fr2\n\t"                  /* nx = b1 c2 - b2 c1 */ \
    "fmov.s  @(r0, r4), fr6\n\t"                 /* a1 */ \
    "fneg    fr3\n\t" \
    "fmov    fr1, fr0\n\t" \
    "fmac    fr0, fr4, fr3\n\t"                  /* nz = b0 c1 - b1 c0 */ \
    "fmul    fr7, fr6\n\t"                       /* ny a1 */ \
    "fmov.s  @r4, fr0\n\t"                       /* a0 */ \
    "mov     #8, r0\n\t" \
    "fmac    fr0, fr2, fr6\n\t"                  /* + nx a0 */ \
    "fmov.s  @(r0, r4), fr0\n\t"                 /* a2 */ \
    "fldi0   fr1\n\t" \
    "fmac    fr0, fr3, fr6\n\t"                  /* + nz a2 */ \
    "fcmp/gt fr1, fr6\n\t"

/* The destination: r0 = the top of the vertex's 32 bytes (dest); after the stores r4 is its
   start (fin). The flag word is stored through r4. */
#define KSMA_ST_SQ_DEST_ \
    "mov     r14, r0\n\t" \
    "xor     #32, r0\n\t" \
    "mov     r0, r14\n\t" \
    "add     #32, r0\n\t"
#define KSMA_ST_SQ_FIN_   "pref    @r4\n\t"
#define KSMA_ST_RAM_DEST_ "add     #32, r14\n\tmov     r14, r0\n\t"
#define KSMA_ST_RAM_FIN_  ""
#define KSMA_ST_VTX_      "fmov.s  fr14, @-r4\n\t"
#define KSMA_ST_EOL_      "mov.l   r6, @-r4\n\t"
#define KSMA_ST_EOLWORD_  "mov     #-16, r6\n\tshll16  r6\n\tshll8   r6\n\t"

/* Send corner ri. The colours, u and v are stored down from the top through r0; x and the
   flag down from y's word through r4; z and y, which wait longest for the reciprocal root,
   last. Uses r0 r4 r5, fr0..fr6. */
#define KSMA_ST_SEND_(ri, flag, dest, fin) \
    "extu.w  " ri ", r0\n\t" \
    "shll2   r0\n\t" \
    "mov.l   @(r0, r13), r5\n\t"                 /* argb */ \
    "mov     r0, r4\n\t" \
    "shll2   r4\n\t" \
    "shll    r4\n\t" \
    "add     r11, r4\n\t" \
    "fmov.s  @r4+, fr1\n\t"                      /* x */ \
    "fmov.s  @r4+, fr2\n\t"                      /* y */ \
    "fmov.s  @r4+, fr0\n\t"                      /* z */ \
    "fmul    fr8, fr1\n\t"                       /* x sx */ \
    "fmov.s  @r4+, fr3\n\t"                      /* u */ \
    "fmul    fr9, fr2\n\t"                       /* y (-sy) */ \
    "fmov.s  @r4, fr4\n\t"                       /* v */ \
    "fmul    fr0, fr0\n\t" \
    "fmov    fr10, fr5\n\t" \
    "fsrra   fr0\n\t"                            /* inv */ \
    "fmov    fr11, fr6\n\t" \
    dest \
    "fmov.s  fr13, @-r0\n\t"                     /* oargb */ \
    "mov.l   r5, @-r0\n\t"                       /* argb */ \
    "fmac    fr0, fr1, fr5\n\t"                  /* x = cx + inv x sx */ \
    "fmov.s  fr4, @-r0\n\t"                      /* v */ \
    "mov     r0, r4\n\t" \
    "fmac    fr0, fr2, fr6\n\t"                  /* y = cy - inv y sy */ \
    "fmov.s  fr3, @-r0\n\t"                      /* u */ \
    "add     #-12, r4\n\t"                       /* r4 = y's word */ \
    "fmul    fr12, fr0\n\t"                      /* z = inv zs */ \
    "fmov.s  fr5, @-r4\n\t"                      /* x */ \
    flag \
    "fmov.s  fr0, @-r0\n\t"                      /* z */ \
    "fmov.s  fr6, @-r0\n\t"                      /* y */ \
    fin

/* Go on to the next triangle (next) or to the strip's end (se). */
#define KSMA_ST_ON_(se, next) \
    "cmp/hs  r9, r8\n\t" \
    "bt      " se "\n\t" \
    "exts.w  r10, r0\n\t" \
    "cmp/pz  r0\n\t" \
    "bf      " se "\n\t" \
    "bra     " next "\n\t" \
    "nop\n\t"

/* The start of a triangle block: corner c read, rejected by the codes (to rej), or the
   facing test with first and second as a and b (to rej), then the clip test (to clip).
   The codes of a and b are joined while the index and code of c are read. */
#define KSMA_ST_HEAD_(first, second, nocull, rej, clip) \
    "mov.w   @r8+, r3\n\t" \
    "mov     r1, r4\n\t" \
    "and     r2, r4\n\t" \
    "extu.w  r3, r3\n\t" \
    "mov     r3, r0\n\t" \
    "mov.b   @(r0, r12), r0\n\t" \
    "shlr16  r4\n\t" \
    "extu.b  r0, r0\n\t" \
    "and     r0, r4\n\t" \
    "shll16  r0\n\t" \
    "tst     r7, r4\n\t" \
    "bf/s    " rej "f\n\t" \
    "or      r0, r3\n\t" \
    "cmp/pz  r7\n\t" \
    "bt      " nocull "f\n\t" \
    KSMA_ST_FACE_(first, second) \
    "bf      " rej "f\n" \
    nocull ":\n\t" \
    "mov     r1, r0\n\t" \
    "or      r2, r0\n\t" \
    "or      r3, r0\n\t" \
    "shlr16  r0\n\t" \
    "shll8   r0\n\t" \
    "tst     r7, r0\n\t" \
    "bf      " clip "f\n\t"

#define KSMA_ST_ROT_ "mov     r2, r1\n\tmov     r3, r2\n\t"

/* The triangle handed back, turned round when odd; then the exit with 1. */
#define KSMA_ST_OUT_(first, second, parity) \
    "mov.l   @(4, r15), r4\n\t" \
    "extu.w  " first ", r0\n\t" \
    "mov.l   r0, @(52, r4)\n\t" \
    "extu.w  " second ", r0\n\t" \
    "mov.l   r0, @(56, r4)\n\t" \
    "extu.w  r3, r0\n\t" \
    "mov.l   r0, @(60, r4)\n\t" \
    "bra     51f\n\t" \
    "mov     #" parity ", r6\n\t"

/* A block with no run open: a drawn triangle sends a and b; it starts a run. */
#define KSMA_ST_SHUT_(lbl, first, second, nc, rj, cl, parity, vis_se, vis_next, \
                      rej_se, rej_next, dest, fin) \
    lbl ":\n\t" \
    KSMA_ST_HEAD_(first, second, nc, rj, cl) \
    KSMA_ST_SEND_("r1", KSMA_ST_VTX_, dest, fin) \
    "swap.w  r10, r10\n\t" /* one run more, while the low half is not negative */ \
    "add     #1, r10\n\t" \
    "swap.w  r10, r10\n\t" \
    "add     #-3, r10\n\t" \
    KSMA_ST_SEND_("r2", KSMA_ST_VTX_, dest, fin) \
    KSMA_ST_ROT_ \
    KSMA_ST_ON_(vis_se, vis_next) \
    rj ":\n\t" \
    KSMA_ST_ROT_ \
    KSMA_ST_ON_(rej_se, rej_next) \
    cl ":\n\t" \
    KSMA_ST_OUT_(first, second, parity)

/* The odd block with no run open: a drawn triangle goes out alone as b a c, c with the
   end-of-strip flag, because the tile accelerator reads a run's first triangle as even. No
   run is left open, so a drawn triangle goes on as a rejected one does. */
#define KSMA_ST_ALONE_(lbl, first, second, nc, rj, cl, parity, rej_se, rej_next, dest, fin) \
    lbl ":\n\t" \
    KSMA_ST_HEAD_(first, second, nc, rj, cl) \
    KSMA_ST_SEND_("r2", KSMA_ST_VTX_, dest, fin) \
    "swap.w  r10, r10\n\t" /* one run more, while the low half is not negative */ \
    "add     #1, r10\n\t" \
    "swap.w  r10, r10\n\t" \
    "add     #-3, r10\n\t" \
    KSMA_ST_SEND_("r1", KSMA_ST_VTX_, dest, fin) \
    KSMA_ST_EOLWORD_ \
    KSMA_ST_SEND_("r3", KSMA_ST_EOL_, dest, fin) \
    rj ":\n\t" \
    KSMA_ST_ROT_ \
    KSMA_ST_ON_(rej_se, rej_next) \
    cl ":\n\t" \
    KSMA_ST_OUT_(first, second, parity)

/* A block with a run open (its held-back vertex is b, r2): a drawn triangle sends b; a
   rejected or handed-back one sends b as the run's last. */
#define KSMA_ST_OPEN_(lbl, first, second, nc, rj, cl, parity, vis_se, vis_next, \
                      rej_se, rej_next, dest, fin) \
    lbl ":\n\t" \
    KSMA_ST_HEAD_(first, second, nc, rj, cl) \
    KSMA_ST_SEND_("r2", KSMA_ST_VTX_, dest, fin) \
    "add     #-1, r10\n\t" \
    KSMA_ST_ROT_ \
    KSMA_ST_ON_(vis_se, vis_next) \
    rj ":\n\t" \
    KSMA_ST_EOLWORD_ \
    KSMA_ST_SEND_("r2", KSMA_ST_EOL_, dest, fin) \
    KSMA_ST_ROT_ \
    KSMA_ST_ON_(rej_se, rej_next) \
    cl ":\n\t" \
    KSMA_ST_EOLWORD_ \
    KSMA_ST_SEND_("r2", KSMA_ST_EOL_, dest, fin) \
    KSMA_ST_OUT_(first, second, parity)

/* The whole walk. Labels: 10 11 even triangle, no run / run open; 12 13 odd; 31 32 a strip's
   end with a run open, next parity even / odd; 33 34 the same with none; 40 the next strip;
   50 51 the exits with 0 and 1. */
#define KSMA_ST_WALK_(dest, fin) \
    "mov.l   r4, @-r15\n\t" \
    "sts     fpscr, r0\n\t" \
    "mov.l   r0, @-r15\n\t" \
    "mov     #24, r1\n\t" \
    "shll16  r1\n\t"                             /* PR | SZ */ \
    "not     r1, r1\n\t" \
    "and     r1, r0\n\t" \
    "lds     r0, fpscr\n\t" \
    "mov.l   @r4, r11\n\t" \
    "mov.l   @(4, r4), r12\n\t" \
    "mov.l   @(8, r4), r13\n\t" \
    "mov     r4, r0\n\t" \
    "add     #12, r0\n\t" \
    "fmov.s  @r0+, fr13\n\t" \
    "fmov.s  @r0+, fr8\n\t" \
    "fmov.s  @r0+, fr9\n\t" \
    "fmov.s  @r0+, fr10\n\t" \
    "fmov.s  @r0+, fr11\n\t" \
    "fmov.s  @r0+, fr12\n\t" \
    "fneg    fr9\n\t" \
    "mov.l   @(36, r4), r8\n\t" \
    "mov.l   @(40, r4), r9\n\t" \
    "mov.l   @(44, r4), r1\n\t" \
    "lds     r1, fpul\n\t" \
    "fsts    fpul, fr15\n\t" \
    "mov     #-32, r1\n\t" \
    "shll16  r1\n\t" \
    "shll8   r1\n\t" \
    "lds     r1, fpul\n\t" \
    "fsts    fpul, fr14\n\t" \
    "mov.l   @(48, r4), r6\n\t" \
    "cmp/hs  r9, r8\n\t" \
    "bt      40f\n\t" \
    "exts.w  r10, r0\n\t" \
    "cmp/pz  r0\n\t" \
    "bf      40f\n\t" \
    "mov     r8, r5\n\t"                         /* resume inside a strip: a and b again */ \
    "add     #-4, r5\n\t" \
    KSMA_ST_IX_("r1", "@r5+") \
    KSMA_ST_IX_("r2", "@r5") \
    "tst     r6, r6\n\t" \
    "bt      10f\n\t" \
    "bra     12f\n\t" \
    "nop\n" \
    "40:\n\t" \
    "exts.w  r10, r0\n\t" \
    "cmp/pz  r0\n\t" \
    "bf      50f\n\t" \
    "flds    fr15, fpul\n\t" \
    "sts     fpul, r5\n\t" \
    "cmp/hs  r5, r9\n\t"                         /* the list's end */ \
    "bt      50f\n\t" \
    "mov.w   @r9+, r0\n\t" \
    "extu.w  r0, r0\n\t" \
    "mov     r9, r8\n\t" \
    "add     r0, r0\n\t" \
    "add     r0, r9\n\t" \
    "cmp/hi  r5, r9\n\t"                         /* a count past the end */ \
    "bt      42f\n\t" \
    "mov     r8, r0\n\t" \
    "add     #4, r0\n\t" \
    "cmp/hs  r9, r0\n\t"                         /* fewer than 3 indices */ \
    "bt/s    41f\n\t" \
    "mov     #0, r6\n\t" \
    KSMA_ST_IX_("r1", "@r8+") \
    KSMA_ST_IX_("r2", "@r8+") \
    "bra     10f\n\t" \
    "nop\n" \
    "41:\n\t" \
    "bra     40b\n\t" \
    "mov     r9, r8\n" \
    "42:\n\t" \
    "mov     r5, r8\n\t" \
    "bra     50f\n\t" \
    "mov     r5, r9\n\t" \
    KSMA_ST_SHUT_("10", "r1", "r2", "110", "120", "130", "1", "32f", "13f", "34f", "12f",\
        dest, fin) \
    KSMA_ST_OPEN_("11", "r1", "r2", "111", "121", "131", "1", "32f", "13f", "34f", "12f",\
        dest, fin) \
    KSMA_ST_ALONE_("12", "r2", "r1", "112", "122", "132", "0", "33f", "10b", dest, fin) \
    KSMA_ST_OPEN_("13", "r2", "r1", "113", "123", "133", "0", "31f", "11b", "33f", "10b",\
        dest, fin) \
    "31:\n\t" \
    KSMA_ST_EOLWORD_ \
    KSMA_ST_SEND_("r2", KSMA_ST_EOL_, dest, fin) \
    "bra     40b\n\t" \
    "mov     #0, r6\n" \
    "32:\n\t" \
    KSMA_ST_EOLWORD_ \
    KSMA_ST_SEND_("r2", KSMA_ST_EOL_, dest, fin) \
    "bra     40b\n\t" \
    "mov     #1, r6\n" \
    "33:\n\t" \
    "bra     40b\n\t" \
    "mov     #0, r6\n" \
    "34:\n\t" \
    "bra     40b\n\t" \
    "mov     #1, r6\n" \
    "50:\n\t" \
    "bra     59f\n\t" \
    "mov     #0, r3\n" \
    "51:\n\t" \
    "mov     #1, r3\n" \
    "59:\n\t" \
    "mov.l   @(4, r15), r4\n\t" \
    "mov.l   r8, @(36, r4)\n\t" \
    "mov.l   r9, @(40, r4)\n\t" \
    "mov.l   r6, @(48, r4)\n\t" \
    "mov.l   @r15+, r1\n\t" \
    "lds     r1, fpscr\n\t" \
    "add     #4, r15\n\t" \
    "mov     r3, r0\n"

#define KSMA_ST_CLOBBERS_ \
    "r1", "r2", "r3", "r5", "r6", "r8", "r9", "r11", "r12", "r13", \
    "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7", "fr8", "fr9", "fr10", "fr11", \
    "fr12", "fr13", "fr14", "fr15", "fpul", "t", "memory"

/* The counts back from r10: its low half is budget - reserve - 1, its high half the runs. */
SHZ_FORCE_INLINE void ksma_strips_count_(ksma_strips_t *s, uint32_t budget,
                                         int32_t a) SHZ_NOEXCEPT {
    const int32_t low = (int16_t)(uint16_t)(uint32_t)a;
    const uint32_t runs = (uint32_t)(a - low) >> 16;
    const uint32_t vl = (uint32_t)(low + 1) + s->reserve;

    s->budget = vl;
    s->strips += runs;
    s->triangles += budget - vl - 2u * runs;
}

SHZ_FORCE_INLINE uint32_t ksma_strips_masks_(const ksma_strips_t *s) SHZ_NOEXCEPT {
    return (s->reject_mask & 0xffu) | ((s->clip_mask & 0xffu) << 8) | (s->cull ? 0x80000000u : 0u);
}

/** \brief The SH-4 loop to the store queues. `sq`: the queue address (&pvr_dr_addr). */
SHZ_INLINE int ksma_strips_send_sh4(ksma_strips_t *s, uint32_t *sq) SHZ_NOEXCEPT {
    const uint32_t budget = s->budget;

    if (budget <= s->reserve)
        return 0;
    assert(budget - s->reserve <= 32768u);
    {
        register ksma_strips_t *c asm("r4") = s;
        register uint32_t m asm("r7") = ksma_strips_masks_(s);
        register int32_t a asm("r10") = (int32_t)(budget - s->reserve - 1u);
        register uint32_t d asm("r14") = *sq;
        register int r asm("r0");

        asm volatile(KSMA_ST_WALK_(KSMA_ST_SQ_DEST_, KSMA_ST_SQ_FIN_)
            : "=r" (r), "+r" (c), "+r" (a), "+r" (d)
            : "r" (m)
            : KSMA_ST_CLOBBERS_);
        ksma_strips_count_(c, budget, a);
        *sq = d;
        return r;
    }
}

/** \brief The SH-4 loop to RAM. `dst`: the address of the next vertex, written back. */
SHZ_INLINE int ksma_strips_capture_sh4(ksma_strips_t *s, void **dst) SHZ_NOEXCEPT {
    const uint32_t budget = s->budget;

    if (budget <= s->reserve)
        return 0;
    assert(budget - s->reserve <= 32768u);
    {
        register ksma_strips_t *c asm("r4") = s;
        register uint32_t m asm("r7") = ksma_strips_masks_(s);
        register int32_t a asm("r10") = (int32_t)(budget - s->reserve - 1u);
        register uint32_t d asm("r14") = (uint32_t)(uintptr_t)*dst;
        register int r asm("r0");

        asm volatile(KSMA_ST_WALK_(KSMA_ST_RAM_DEST_, KSMA_ST_RAM_FIN_)
            : "=r" (r), "+r" (c), "+r" (a), "+r" (d)
            : "r" (m)
            : KSMA_ST_CLOBBERS_);
        ksma_strips_count_(c, budget, a);
        *dst = (void *)(uintptr_t)d;
        return r;
    }
}

#undef KSMA_ST_IX_
#undef KSMA_ST_REC2_
#undef KSMA_ST_FACE_
#undef KSMA_ST_SQ_DEST_
#undef KSMA_ST_SQ_FIN_
#undef KSMA_ST_RAM_DEST_
#undef KSMA_ST_RAM_FIN_
#undef KSMA_ST_VTX_
#undef KSMA_ST_EOL_
#undef KSMA_ST_EOLWORD_
#undef KSMA_ST_SEND_
#undef KSMA_ST_ON_
#undef KSMA_ST_HEAD_
#undef KSMA_ST_ROT_
#undef KSMA_ST_OUT_
#undef KSMA_ST_SHUT_
#undef KSMA_ST_ALONE_
#undef KSMA_ST_OPEN_
#undef KSMA_ST_WALK_
#undef KSMA_ST_CLOBBERS_
#endif /* KSMA_SH4 */

/** \brief Walk to the store queues: `sq` is the queue address (&pvr_dr_addr), read and written
    back. Call inside pvr_list_begin()..pvr_list_end() of a direct list, as KallistiOS's
    pvr_dr_target does. Returns 1 with a triangle in s->clipped (clip and send it, take its
    vertices off s->budget, call again), 0 when the walk has stopped. */
/* kosmos:node
   id: ksma.strips.send
   title: Send triangle strips
   call: ksma_strips_send
   stage: step
   arg: s runtime
   arg: sq runtime
   out: return int "Has clipped"
*/
SHZ_INLINE int ksma_strips_send(ksma_strips_t *s, uint32_t *sq) SHZ_NOEXCEPT {
    KSMA_ASSERT_ALIGNED(s->xf, 4);
    KSMA_ASSERT_ALIGNED(s->argb, 4);
    assert(s->reserve >= 2u);
#if KSMA_SH4
    return ksma_strips_send_sh4(s, sq);
#else
    {
        uintptr_t a = *sq;
        const int r = ksma_strips_walk_c(s, &a, 1);
        *sq = (uint32_t)a;
        return r;
    }
#endif
}

/** \brief Walk to RAM: the same words in the same order, one vertex after another from *dst
    (on a multiple of 4), which is written back. Returns as ksma_strips_send. */
SHZ_INLINE int ksma_strips_capture(ksma_strips_t *s, void **dst) SHZ_NOEXCEPT {
    KSMA_ASSERT_ALIGNED(s->xf, 4);
    KSMA_ASSERT_ALIGNED(s->argb, 4);
    KSMA_ASSERT_ALIGNED(*dst, 4);
    assert(s->reserve >= 2u);
#if KSMA_SH4
    return ksma_strips_capture_sh4(s, dst);
#else
    {
        uintptr_t a = (uintptr_t)*dst;
        const int r = ksma_strips_walk_c(s, &a, 0);
        *dst = (void *)a;
        return r;
    }
#endif
}

#ifdef __cplusplus
}
#endif

#endif /* KSMA_STRIPS_H */
