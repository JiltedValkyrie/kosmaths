/* KOSMOS Maths tests: ksma_strips.h, the SH-4 side

   strips_kernels.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Built by sh-elf-gcc (-ml -m4-single; -O2 and -O3; the strict flags and the -ffast-math flags) and
   run by strips_check.c through the interpreter, whose store-queue model logs every 32-byte
   transfer. The routine and its plain C form walk the batch with the stand-in clipper called at
   every triangle they hand back; in the builds that contract a product and a sum into one fused
   step, the loop written the plain way walks it with the clipper called in place. All three must
   send the same words.
*/

#include <ksma_strips.h>

#define STRIPS_PLAIN_LOOP
#include "strips_jobs.h"

#define P(type, addr) ((type)(uintptr_t)(addr))

static void setup(ksma_strips_t *s, const job_strips_t *j) {
    s->xf = P(const float *, j->xf);
    s->codes = P(const uint8_t *, j->codes);
    s->argb = P(const uint32_t *, j->argb);
    s->oargb = j->oargb;
    s->sx = j->sx;
    s->sy = j->sy;
    s->cx = j->cx;
    s->cy = j->cy;
    s->zs = j->zs;
    s->reject_mask = j->reject;
    s->clip_mask = j->clip;
    s->cull = j->cull;
    ksma_strips_begin(s, P(const uint16_t *, j->idx), j->count, j->budget, j->reserve);
}

static void finish(job_strips_t *j, const ksma_strips_t *s, uintptr_t a) {
    j->addr_out = (uint32_t)a;
    j->budget_out = s->budget;
    j->tris = s->triangles;
    j->strips = s->strips;
    j->next = (uint32_t)(uintptr_t)s->next;
    j->strip_end = (uint32_t)(uintptr_t)s->strip_end;
    j->odd = s->odd;
}

/* the routine: to the store queues or to RAM, the clipper between calls */
void t_strips_asm(job_strips_t *j) {
    ksma_strips_t s;
    uintptr_t a = j->ring ? STRIPS_SQ_BASE : j->out;

    setup(&s, j);
    for (;;) {
        int r;

        if (j->ring) {
            uint32_t q = (uint32_t)a;
            r = ksma_strips_send(&s, &q);
            a = q;
        } else {
            void *d = (void *)a;
            r = ksma_strips_capture(&s, &d);
            a = (uintptr_t)d;
        }
        j->calls++;
        if (!r)
            break;
        a = strips_clip_stub(j, a, (int)j->ring, s.clipped[0], s.clipped[1], s.clipped[2],
                             &s.budget);
    }
    finish(j, &s, a);
}

/* the plain C form, the same way */
void t_strips_c(job_strips_t *j) {
    ksma_strips_t s;
    uintptr_t a = j->ring ? STRIPS_SQ_BASE : j->out;

    setup(&s, j);
    for (;;) {
        const int r = ksma_strips_walk_c(&s, &a, (int)j->ring);

        j->calls++;
        if (!r)
            break;
        a = strips_clip_stub(j, a, (int)j->ring, s.clipped[0], s.clipped[1], s.clipped[2],
                             &s.budget);
    }
    finish(j, &s, a);
}

__attribute__((noinline)) static uintptr_t plain_loop(job_strips_t *j, uintptr_t a, int ring) {
    return strips_plain_loop(j, a, ring);
}

/* the loop written the plain way: one call */
void t_strips_plain(job_strips_t *j) {
#if defined(__FAST_MATH__)
    j->plain = 1u;
    j->addr_out = (uint32_t)plain_loop(j, j->ring ? STRIPS_SQ_BASE : j->out, (int)j->ring);
#else
    j->plain = 0u;
    (void)plain_loop;
#endif
}

/* the fan sender, one piece */
void t_fan_send(job_fan_t *j) {
    ksma_strips_t s;
    const uintptr_t a = j->ring ? STRIPS_SQ_BASE : j->out;

    s.sx = j->sx;
    s.sy = j->sy;
    s.cx = j->cx;
    s.cy = j->cy;
    s.zs = j->zs;
    s.oargb = j->oargb;
    j->addr_out = (uint32_t)ksma_strips_fan_send(&s, a, (int)j->ring, P(const float *, j->poly),
                                                 j->stride, j->n, P(const uint32_t *, j->argb),
                                                 j->keep);
}

/* the strip walk (the SH-4 loop) over the same piece: each kept fan triangle (0, i, i + 1) as a
   strip of three, no culling, no codes */
void t_fan_walk(job_fan_t *j) {
    uint16_t idx[4u * (KSMA_STRIPS_FAN_MAX - 2u)];
    ksma_strips_t s;
    uintptr_t a = j->ring ? STRIPS_SQ_BASE : j->out;
    uint32_t count = 0u;
    uint32_t i;

    for (i = 1u; i + 1u < j->n; i++) {
        if (!((j->keep >> (i - 1u)) & 1u))
            continue;
        idx[count++] = 3u;
        idx[count++] = 0u;
        idx[count++] = (uint16_t)i;
        idx[count++] = (uint16_t)(i + 1u);
    }
    s.xf = P(const float *, j->poly);
    s.codes = P(const uint8_t *, j->codes);
    s.argb = P(const uint32_t *, j->argb);
    s.oargb = j->oargb;
    s.sx = j->sx;
    s.sy = j->sy;
    s.cx = j->cx;
    s.cy = j->cy;
    s.zs = j->zs;
    s.reject_mask = 0u;
    s.clip_mask = 0u;
    s.cull = 0u;
    ksma_strips_begin(&s, idx, count, 20000u, 2u);
    if (j->ring) {
        uint32_t q = (uint32_t)a;

        while (ksma_strips_send(&s, &q))
            ;
        a = q;
    } else {
        void *d = (void *)a;

        while (ksma_strips_capture(&s, &d))
            ;
        a = (uintptr_t)d;
    }
    j->addr_out = (uint32_t)a;
}
