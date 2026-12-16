/* KOSMOS Maths: a seam blend for a run of vertices that share the same two bones

   ksma_seam_pair.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM
*/

/** \file    ksma_seam_pair.h
    \brief   Skin a run of seam vertices that all share the same two bones, A and B: each
             position and normal goes through both bones and the two images are blended by the
             vertex's own weight. Same result as ksma_seam_blend for those vertices, but as two
             SH-4 FTRV passes with one XMTRX load per bone for the whole run.

    WHY. ksma_seam_blend is compiled C and loads XMTRX for each vertex. A figure's seam
    vertices fall into a few bone pairs (an elbow, a knee), so the bake sorts them by pair and
    this routine skins each run with two matrix loads in all:
        pass 1, XMTRX = A:  out_pos = A p,  out_nrm = A3 n
        pass 2, XMTRX = B:  out_pos = B p + w (out_pos - B p),  the same for the normal
    so out = w A p + (1 - w) B p, one FMAC a component.

    Inputs: pos, one float[4] (x, y, z, 1) for each vertex; nrm, one float[4] (nx, ny, nz, 0);
      weight, one float w in [0, 1] for each vertex, bone A's share. pos, nrm, out_pos and
      out_nrm on 8 bytes, weight on 4. The bones as ksma_skin_bone_t (three rows, the
      translation in each row's fourth float).
    Out: out_pos, one float[4] (x', y', z', 1) and out_nrm, one float[4] (nx', ny', nz', 0) for
      each vertex. The normal is not renormalised. out may not overlap the inputs.
    Overwrites: count float[4] at out_pos and at out_nrm. XMTRX: overwritten when count is at
      least 1 (it holds B on return). FPSCR: PR, SZ and RM are 0 for the call; the caller's
      FPSCR is given back. FR is left as the caller had it.
    Error bound, against w A p + (1 - w) B p in double with the same float w: for each
      component, about 2^-21 (SA + SB), where SA and SB are the sums of the absolute values of
      the terms of A p and B p (FTRV rounding, then one FSUB and one FMAC).
    Bit-identical to ksma_seam_pair_c: NO (FTRV against the compiler's sums).
    Cycles: not timed.

    Version: v0.10
    The effect: nothing on screen by itself; a bent joint's seam skinned for less time.
    Use it for: the blended seam vertices of a skinned figure, sorted by bone pair at bake.
    Recommended: skinned characters. Bake each bone's own triangles as a mesh sent with that
      bone's matrix, and skin only the seam vertices with this routine ("RECOMMENDED PATH" in
      ksma_mesh.h).
*/

#ifndef KSMA_SEAM_PAIR_H
#define KSMA_SEAM_PAIR_H

#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <sh4zam/shz_sh4zam.h>

#include "ksma_cdefs.h"
#include "ksma_skin.h"

#ifdef __cplusplus
extern "C" {
#endif

/** \brief The 3 x 4 bone applied to (x, y, z, h): h = 1 for a position, 0 for a normal. */
SHZ_INLINE void ksma_seam_pair_apply_c_(float out[4], const ksma_skin_bone_t *bone,
                                        const float in[4], float h) SHZ_NOEXCEPT {
    const shz_vec4_t v = shz_vec4_init(in[0], in[1], in[2], h);

    out[0] = shz_vec4_dot(bone->row[0], v);
    out[1] = shz_vec4_dot(bone->row[1], v);
    out[2] = shz_vec4_dot(bone->row[2], v);
    out[3] = h;
}

/** \brief The plain C form: the reference the SH-4 loop is checked against. */
SHZ_INLINE void ksma_seam_pair_c(float (*out_pos)[4], float (*out_nrm)[4],
                                 const float (*pos)[4], const float (*nrm)[4],
                                 const float *weight, const ksma_skin_bone_t *a,
                                 const ksma_skin_bone_t *b, size_t count) SHZ_NOEXCEPT {
    size_t k;
    unsigned c;

    for (k = 0u; k < count; k++) {
        float ap[4];
        float bp[4];
        float an[4];
        float bn[4];

        ksma_seam_pair_apply_c_(ap, a, pos[k], 1.0f);
        ksma_seam_pair_apply_c_(bp, b, pos[k], 1.0f);
        ksma_seam_pair_apply_c_(an, a, nrm[k], 0.0f);
        ksma_seam_pair_apply_c_(bn, b, nrm[k], 0.0f);
        for (c = 0u; c < 4u; c++) {
            out_pos[k][c] = shz_fmaf(weight[k], ap[c] - bp[c], bp[c]);
            out_nrm[k][c] = shz_fmaf(weight[k], an[c] - bn[c], bn[c]);
        }
    }
}

#if KSMA_SH4
/* Loads one float[4] at R (post-increment) into the vector whose first register is F. */
#define KSMA_SEAM_PAIR_LOAD4_(R, F0, F1, F2, F3) \
    "fmov.s  @" R "+, " F0 "\n\t" \
    "fmov.s  @" R "+, " F1 "\n\t" \
    "fmov.s  @" R "+, " F2 "\n\t" \
    "fmov.s  @" R "+, " F3 "\n\t"

/* Stores four floats back over the float[4] just before R (pre-decrement), leaving R at its
   start; the caller then steps R on by 16. */
#define KSMA_SEAM_PAIR_STORE4_(R, F0, F1, F2, F3) \
    "fmov.s  " F3 ", @-" R "\n\t" \
    "fmov.s  " F2 ", @-" R "\n\t" \
    "fmov.s  " F1 ", @-" R "\n\t" \
    "fmov.s  " F0 ", @-" R "\n\t"

/** \brief Pass 1, XMTRX = A: out_pos = A p and out_nrm = A3 n for count vertices. */
SHZ_INLINE void ksma_seam_pair_pass_a_sh4(float *op, float *on, const float *p, const float *n,
                                          size_t count) SHZ_NOEXCEPT {
    __asm__ __volatile__(
        "1:\n\t"
        KSMA_SEAM_PAIR_LOAD4_("%[p]", "fr0", "fr1", "fr2", "fr3")
        KSMA_SEAM_PAIR_LOAD4_("%[n]", "fr4", "fr5", "fr6", "fr7")
        "ftrv    xmtrx, fv0\n\t"
        "add     #16, %[op]\n\t"
        "ftrv    xmtrx, fv4\n\t"
        "add     #16, %[on]\n\t"
        "pref    @%[p]\n\t"
        KSMA_SEAM_PAIR_STORE4_("%[op]", "fr0", "fr1", "fr2", "fr3")
        "pref    @%[n]\n\t"
        KSMA_SEAM_PAIR_STORE4_("%[on]", "fr4", "fr5", "fr6", "fr7")
        "add     #16, %[op]\n\t"
        "dt      %[left]\n\t"
        "bf/s    1b\n\t"
        "add     #16, %[on]\n\t"
        : [op] "+r" (op), [on] "+r" (on), [p] "+r" (p), [n] "+r" (n), [left] "+r" (count)
        :
        : "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7", "t", "memory");
}

/* One float[4] blend: fv4 holds B's image, fv8 is loaded with A's image from R, and
   fv4 + w (fv8 - fv4) is stored back over it. fr0 holds w. */
#define KSMA_SEAM_PAIR_BLEND_(R) \
    KSMA_SEAM_PAIR_LOAD4_(R, "fr8", "fr9", "fr10", "fr11") \
    "fsub    fr4, fr8\n\t" \
    "fsub    fr5, fr9\n\t" \
    "fsub    fr6, fr10\n\t" \
    "fsub    fr7, fr11\n\t" \
    "fmac    fr0, fr8, fr4\n\t" \
    "fmac    fr0, fr9, fr5\n\t" \
    "fmac    fr0, fr10, fr6\n\t" \
    "fmac    fr0, fr11, fr7\n\t" \
    KSMA_SEAM_PAIR_STORE4_(R, "fr4", "fr5", "fr6", "fr7")

/** \brief Pass 2, XMTRX = B: each output becomes B's image + w (A's image - B's image). */
SHZ_INLINE void ksma_seam_pair_pass_b_sh4(float *op, float *on, const float *p, const float *n,
                                          const float *weight, size_t count) SHZ_NOEXCEPT {
    __asm__ __volatile__(
        "1:\n\t"
        KSMA_SEAM_PAIR_LOAD4_("%[p]", "fr4", "fr5", "fr6", "fr7")
        KSMA_SEAM_PAIR_LOAD4_("%[n]", "fr12", "fr13", "fr14", "fr15")
        "ftrv    xmtrx, fv4\n\t"
        "fmov.s  @%[w]+, fr0\n\t"
        "ftrv    xmtrx, fv12\n\t"
        "pref    @%[p]\n\t"
        KSMA_SEAM_PAIR_BLEND_("%[op]")
        "fmov    fr12, fr4\n\t"
        "fmov    fr13, fr5\n\t"
        "fmov    fr14, fr6\n\t"
        "fmov    fr15, fr7\n\t"
        "pref    @%[n]\n\t"
        KSMA_SEAM_PAIR_BLEND_("%[on]")
        "add     #16, %[op]\n\t"
        "dt      %[left]\n\t"
        "bf/s    1b\n\t"
        "add     #16, %[on]\n\t"
        : [op] "+r" (op), [on] "+r" (on), [p] "+r" (p), [n] "+r" (n), [w] "+r" (weight),
          [left] "+r" (count)
        :
        : "fr0", "fr4", "fr5", "fr6", "fr7", "fr8", "fr9", "fr10", "fr11", "fr12", "fr13",
          "fr14", "fr15", "t", "memory");
}
#undef KSMA_SEAM_PAIR_BLEND_
#undef KSMA_SEAM_PAIR_STORE4_
#undef KSMA_SEAM_PAIR_LOAD4_

/* FPSCR with PR, SZ and RM cleared; FR is kept. */
#define KSMA_SEAM_PAIR_FPSCR_CLEAR 0x00180003u

SHZ_FORCE_INLINE uint32_t ksma_seam_pair_fpscr_(void) SHZ_NOEXCEPT {
    uint32_t fpscr;

    __asm__ __volatile__("sts     fpscr, %0" : "=r" (fpscr));
    return fpscr;
}

SHZ_FORCE_INLINE void ksma_seam_pair_fpscr_set_(uint32_t fpscr) SHZ_NOEXCEPT {
    __asm__ __volatile__("lds     %0, fpscr" : : "r" (fpscr) : "memory");
}
#endif

/** \brief Skin count seam vertices on bones a and b: out = w A p + (1 - w) B p for each
    position, and the same with the 3 x 3 parts for each normal. See the file comment. */
SHZ_INLINE void ksma_seam_pair(float (*out_pos)[4], float (*out_nrm)[4],
                               const float (*pos)[4], const float (*nrm)[4],
                               const float *weight, const ksma_skin_bone_t *a,
                               const ksma_skin_bone_t *b, size_t count) SHZ_NOEXCEPT {
    KSMA_ASSERT_ALIGNED(out_pos, 8);
    KSMA_ASSERT_ALIGNED(out_nrm, 8);
    KSMA_ASSERT_ALIGNED(pos, 8);
    KSMA_ASSERT_ALIGNED(nrm, 8);
    KSMA_ASSERT_ALIGNED(weight, 4);
    if (count == 0u) {
        return;
    }
#if KSMA_SH4
    {
        const uint32_t caller_fpscr = ksma_seam_pair_fpscr_();

        ksma_seam_pair_fpscr_set_(caller_fpscr & ~KSMA_SEAM_PAIR_FPSCR_CLEAR);
        shz_xmtrx_load_rows_3x4(&a->row[0], &a->row[1], &a->row[2]);
        ksma_seam_pair_pass_a_sh4(out_pos[0], out_nrm[0], pos[0], nrm[0], count);
        shz_xmtrx_load_rows_3x4(&b->row[0], &b->row[1], &b->row[2]);
        ksma_seam_pair_pass_b_sh4(out_pos[0], out_nrm[0], pos[0], nrm[0], weight, count);
        ksma_seam_pair_fpscr_set_(caller_fpscr);
    }
#else
    ksma_seam_pair_c(out_pos, out_nrm, pos, nrm, weight, a, b, count);
#endif
}

#ifdef __cplusplus
}
#endif

#endif /* KSMA_SEAM_PAIR_H */
