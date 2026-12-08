/* KOSMOS Maths tests: ksma_sqsend.h, the SH-4 side

   sqsend_kernels.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Built by sh-elf-gcc (-ml -m4-single; -O2 and -O3; the strict flags and the -ffast-math flags) and run by sqsend_check.c through
   the interpreter, whose store-queue model logs every 32-byte transfer. KallistiOS is not linked: tests/sh4/dc/ stands in for the
   few names the header takes from it. Every Dreamcast sender of the header is here behind a plain call, and so are the caller
   shapes that can break an asm sender (t_alias_*: GCC deleting a store the asm reads; t_pr1_*, t_conv_*: an asm entered with FPSCR.PR = 1;
   t_stack_rec: a record array on a stack that is a multiple of 4 only).
*/

#define _arch_dreamcast 1
#define KSMA_SQSEND_NO_QACR_CHECK 1   /* QACR is a hardware register: the interpreter has none */

#include <ksma_sqsend.h>

#include "sqsend_jobs.h"

#define P(type, addr) ((type)(uintptr_t)(addr))
#define R(addr)  P(const ksma_sqsend_rec_t *, addr)
#define M(addr)  P(const ksma_sqsend_mvtx_t *, addr)
#define G(addr)  P(const ksma_sqsend_gvtx_t *, addr)
#define I(addr)  P(const uint16_t *, addr)

uint32_t pvr_dr_addr = 0xe0000000u;   /* KallistiOS's (pvr_globals.c); no KallistiOS is linked */

/* the C senders */
void t_ground_aos(job_sq_t *j)  { j->ret = ksma_sqsend_ground_aos(j->sq, G(j->a), G(j->b), j->n0); }
void t_model_aos(job_sq_t *j)   { j->ret = ksma_sqsend_model_aos(j->sq, M(j->a), I(j->b), j->n0); }
void t_ground_rec_c(job_sq_t *j) { j->ret = ksma_sqsend_ground_rec_c(j->sq, R(j->a), R(j->a) + j->n0, j->n0, (int)j->n1); }
void t_batch_rec_c(job_sq_t *j) { j->ret = ksma_sqsend_model_batch_rec_c(j->sq, R(j->a), I(j->b), j->n0, j->n1 & 0xffffu, (int)(j->n1 >> 16)); }

/* Emit n0 textured vertices from recs[] via ksma_sqsend_vtx (oargb forced to 0). */
void t_vtx(job_sq_t *j) {
    const ksma_sqsend_rec_t *v = R(j->a);
    uint32_t sq = j->sq;
    uint32_t i;

    for (i = 0u; i < j->n0; i++) {
        sq = ksma_sqsend_vtx(sq, v[i].flags, v[i].x, v[i].y, v[i].z, v[i].u, v[i].v, v[i].argb);
    }
    j->ret = sq;
}

/* Emit n0 textured vertices from recs[] via ksma_sqsend_vtx_oargb (explicit oargb word). */
void t_vtx_oargb(job_sq_t *j) {
    const ksma_sqsend_rec_t *v = R(j->a);
    uint32_t sq = j->sq;
    uint32_t i;

    for (i = 0u; i < j->n0; i++) {
        sq = ksma_sqsend_vtx_oargb(sq, v[i].flags, v[i].x, v[i].y, v[i].z, v[i].u, v[i].v, v[i].argb, v[i].oargb);
    }
    j->ret = sq;
}

/* Header, strip, header, strip in one run: a = two 32-byte headers, b = the records (strip one's rows, then strip two's), n0 = cols.
   n1 = 0 sends both headers through ksma_sqsend_hdr, n1 = 1 through ksma_sqsend_hdr32 (headers on a multiple of 4 only). The
   strips go through the default ground sender, so the header sits between two asm sends. */
void t_hdr_strip(job_sq_t *j) {
    const uint32_t h0 = j->a, h1 = j->a + 32u;
    const ksma_sqsend_rec_t *r = R(j->b);
    const uint32_t c = j->n0;
    uint32_t sq = j->sq;

    sq = j->n1 ? ksma_sqsend_hdr32(sq, P(const void *, h0)) : ksma_sqsend_hdr(sq, P(const pvr_poly_hdr_t *, h0));
    sq = ksma_sqsend_ground(sq, r, r + c, c);
    sq = j->n1 ? ksma_sqsend_hdr32(sq, P(const void *, h1)) : ksma_sqsend_hdr(sq, P(const pvr_poly_hdr_t *, h1));
    sq = ksma_sqsend_ground(sq, r + 2u * c, r + 3u * c, c);
    j->ret = sq;
}

/* the asm senders by name; row1 follows row0 (b unused for the grounds) */
void t_ground_fmovd(job_sq_t *j) { j->ret = ksma_sqsend_ground_fmovd(j->sq, R(j->a), R(j->a) + j->n0, j->n0); }
void t_model_fmovd(job_sq_t *j)  { j->ret = ksma_sqsend_model_fmovd(j->sq, R(j->a), I(j->b), j->n0); }
void t_ground_swp(job_sq_t *j)   { j->ret = ksma_sqsend_ground_fmovd_swp(j->sq, R(j->a), R(j->a) + j->n0, j->n0); }
void t_ground_swp_stamp(job_sq_t *j) { j->ret = ksma_sqsend_ground_fmovd_swp_stamp(j->sq, R(j->a), R(j->a) + j->n0, j->n0); }
void t_ground_swp_xm(job_sq_t *j) { j->ret = ksma_sqsend_ground_fmovd_swp_xmtrx(j->sq, R(j->a), R(j->a) + j->n0, j->n0); }
void t_batch(job_sq_t *j)        { j->ret = ksma_sqsend_model_batch_fmovd_swp(j->sq, R(j->a), I(j->b), j->n0, j->n1); }
void t_batch_stamp(job_sq_t *j)  { j->ret = ksma_sqsend_model_batch_fmovd_swp_stamp(j->sq, R(j->a), I(j->b), j->n0, j->n1); }
void t_batch16(job_sq_t *j)      { j->ret = ksma_sqsend_model_batch_16b_swp(j->sq, M(j->a), I(j->b), j->n0, j->n1); }
void t_batch16_pf2(job_sq_t *j)  { j->ret = ksma_sqsend_model_batch_16b_swp_pf2(j->sq, M(j->a), I(j->b), j->n0, j->n1); }
void t_ground16(job_sq_t *j)     { j->ret = ksma_sqsend_ground_16b_swp(j->sq, M(j->a), M(j->a) + j->n0, j->n0, j->u0, j->du, j->v0, j->v1); }

/* the defaults (KSMA_SQSEND_STAMP as this build has it: 0 unless the build line sets it) */
void t_def_ground(job_sq_t *j)   { j->ret = ksma_sqsend_ground(j->sq, R(j->a), R(j->a) + j->n0, j->n0); }
void t_def_model(job_sq_t *j)    { j->ret = ksma_sqsend_model(j->sq, R(j->a), I(j->b), j->n0); }
void t_def_batch(job_sq_t *j)    { j->ret = ksma_sqsend_model_batch(j->sq, R(j->a), I(j->b), j->n0, j->n1); }

/* FPSCR.PR = 1 at the sender's entry. GCC does not know these two asm statements change the mode, so it calls the sender with
   PR = 1, as an inlined sender meets it after a double operation. The sender must work and give back PR = 1. */
static inline uint32_t fpscr_get(void) { uint32_t v; __asm__ __volatile__("sts fpscr, %0" : "=r" (v)); return v; }
static inline void fpscr_set(uint32_t v) { __asm__ __volatile__("lds %0, fpscr" : : "r" (v)); }
#define PR1(name, call)                                         \
    void t_pr1_##name(job_sq_t *j) {                            \
        const uint32_t keep = fpscr_get();                      \
        fpscr_set(keep | 0x00080000u);                          \
        call(j);                                                \
        j->fpscr = fpscr_get();                                 \
        fpscr_set(keep);                                        \
    }
PR1(ground_fmovd, t_ground_fmovd)
PR1(model_fmovd, t_model_fmovd)
PR1(ground_swp, t_ground_swp)
PR1(ground_swp_stamp, t_ground_swp_stamp)
PR1(ground_swp_xm, t_ground_swp_xm)
PR1(batch, t_batch)
PR1(batch_stamp, t_batch_stamp)
PR1(ground16, t_ground16)
PR1(vtx_oargb, t_vtx_oargb)

/* A header, a 16-byte ground strip, a header, a 16-byte model strip: a = two headers, b = the 16-byte vertices (row0, row1,
   and the model's), x = the model's indices, n0 = cols, n1 = the model strip's length, u0 .. v1 the ground's coordinates. */
void t_hdr_16b(job_sq_t *j) {
    const ksma_sqsend_mvtx_t *v = M(j->b);
    uint32_t sq = j->sq;

    sq = ksma_sqsend_hdr(sq, P(const pvr_poly_hdr_t *, j->a));
    sq = ksma_sqsend_ground_16b_swp(sq, v, v + j->n0, j->n0, j->u0, j->du, j->v0, j->v1);
    sq = ksma_sqsend_hdr(sq, P(const pvr_poly_hdr_t *, j->a + 32u));
    sq = ksma_sqsend_model_batch_16b_swp(sq, v, I(j->x), 1u, j->n1);
    j->ret = sq;
}

/* One header sent with FPSCR.PR = 1 (a caller in the middle of double work): FPSCR after it, in j->fpscr. */
void t_hdr_fpscr(job_sq_t *j) {
    const uint32_t keep = fpscr_get();

    fpscr_set(keep | 0x00080000u);
    j->ret = ksma_sqsend_hdr32(j->sq, P(const void *, j->a));
    j->fpscr = fpscr_get();
    fpscr_set(keep);
}

/* The same as a client meets it: a uint32_t -> float conversion (through double on the SH-4) just before an inlined default. */
void t_conv_ground(job_sq_t *j) {
    *P(float *, j->x) = (float)j->qa;
    j->ret = ksma_sqsend_ground(j->sq, R(j->a), R(j->a) + j->n0, j->n0);
}
void t_conv_ground16(job_sq_t *j) {
    *P(float *, j->x) = (float)j->qa;
    j->ret = ksma_sqsend_ground_16b_swp(j->sq, M(j->a), M(j->a) + j->n0, j->n0, j->u0, j->du, j->v0, j->v1);
}

/* A buffer filled through uint64_t, sent, filled again, sent again. The two bodies are called through a volatile pointer so that
   GCC compiles them as standalone functions. If a sender's asm took the records as a narrow operand typed as the record or as
   uint16_t (uint64_t aliases neither), GCC could remove the first fill, and the first send would read what the buffer held
   before. */
uint32_t t_alias_stage_(uint32_t sq, uint64_t *st, const uint64_t *qa, const uint64_t *qb) {
    unsigned i;
    for (i = 0; i < 16; i++) st[i] = qa[i];
    sq = ksma_sqsend_ground(sq, (const ksma_sqsend_rec_t *)st, (const ksma_sqsend_rec_t *)st + 2, 2);
    for (i = 0; i < 16; i++) st[i] = qb[i];
    return ksma_sqsend_ground(sq, (const ksma_sqsend_rec_t *)st, (const ksma_sqsend_rec_t *)st + 2, 2);
}
uint32_t t_alias_idx_(uint32_t sq, const ksma_sqsend_rec_t *verts, uint64_t *ix, uint64_t a, uint64_t b) {
    ix[0] = a;
    sq = ksma_sqsend_model_batch(sq, verts, (const uint16_t *)ix, 1, 4);
    ix[0] = b;
    return ksma_sqsend_model_batch(sq, verts, (const uint16_t *)ix, 1, 4);
}
uint32_t (*volatile t_alias_stage_p)(uint32_t, uint64_t *, const uint64_t *, const uint64_t *) = t_alias_stage_;
uint32_t (*volatile t_alias_idx_p)(uint32_t, const ksma_sqsend_rec_t *, uint64_t *, uint64_t, uint64_t) = t_alias_idx_;
void t_alias_stage(job_sq_t *j) { j->ret = t_alias_stage_p(j->sq, P(uint64_t *, j->x), P(const uint64_t *, j->qa), P(const uint64_t *, j->qb)); }
void t_alias_idx(job_sq_t *j) {
    const uint64_t *q = P(const uint64_t *, j->qa);
    j->ret = t_alias_idx_p(j->sq, R(j->a), P(uint64_t *, j->x), q[0], q[1]);
}

/* A record array on the stack (the interpreter's stack is a multiple of 8 only every other call): the type's alignment must hold. */
void t_stack_rec(job_sq_t *j) {
    ksma_sqsend_rec_t local[4];
    unsigned i;
    for (i = 0; i < 4u; i++) local[i] = R(j->a)[i];
    j->x = (uint32_t)(uintptr_t)local;
    j->ret = ksma_sqsend_model(j->sq, local, I(j->b), 4u);
}
