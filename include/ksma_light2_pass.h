/* KOSMOS Maths: the colour of each vertex from an ambient colour and two coloured lights, in a pass

   ksma_light2_pass.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM
*/

/** \file    ksma_light2_pass.h
    \brief   ksma_light2_pass: write the colour word of every vertex of a mesh, lit by an
             ambient colour and two coloured directional lights (ksma_mesh_light2_t), into a
             strided array such as the colour words of a mesh's own records. The fast send
             (ksma_mesh_send) then sends the lit records as they are.

    WHY A PASS. ksma_mesh_send_lit2 lights each vertex inside a send written in C. The send in
    ksma_mesh.h is a scheduled SH-4 loop and much cheaper, so lighting the records first and
    sending them with it costs less than lighting inside a C send. This pass is the light step
    of that split, as an SH-4 loop.

    THE COLOUR, for a normal n and the light's fields (ksma_mesh_lit2.h):
        d0 = n . l0, d1 = n . l1                     one FTRV: XMTRX holds l0 and l1 as rows
        m0 = d0 + |d0| = 2 max(d0, 0), m1 likewise   no branch
        channel = FIPR((m0, m1, 1, 0), (c0 255/2, c1 255/2, amb 255, 0))
        byte = min(FTRC(channel), 255)               integer clamp, no branch
    The word written is alpha | red << 16 | green << 8 | blue, as ksma_mesh_lit2_argb_c's.

    Inputs: normals, one float[4] (nx, ny, nz, 0) for each vertex, on 8 bytes; the light made by
      ksma_mesh_light2_make (its colours are >= 0). dst: the first colour word, on 4 bytes, and
      the step in bytes between words (32 for the colour words of ksma_mesh_vtx_t records).
    Overwrites: count words at dst, dst + stride, ...; nothing else. XMTRX: overwritten when
      count is at least 1 (it holds l0 and l1 as its first two rows on return). FPSCR: the SH-4
      loop sets PR, SZ and RM to 0 itself and gives the caller's FPSCR back.
    Error bound: each channel within one byte step of ksma_mesh_lit2_argb_c's (FTRV and FIPR
      round differently from shz_vec3_dot2 and shz_fmaf); alpha exact.
    Bit-identical to ksma_light2_pass_c: NO, for the reason above.
    Cycles: not timed.

    Version: v0.10
    The effect: every vertex of a mesh coloured by its two lights before the fast send.
    Use it for: props and figure parts lit per vertex every frame, sent by ksma_mesh_send.
*/

#ifndef KSMA_LIGHT2_PASS_H
#define KSMA_LIGHT2_PASS_H

#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <sh4zam/shz_sh4zam.h>

#include "ksma_cdefs.h"
#include "ksma_mesh.h"
#include "ksma_mesh_lit2.h"
#include "ksma_scalar.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KSMA_LIGHT2_HALF_BYTE  127.5f   /**< \brief 255 / 2: m = 2 max(d, 0) carries the 2. */

/** \brief The plain C pass: ksma_mesh_lit2_argb_c for each normal, written at dst + k stride.
    The reference the SH-4 loop is checked against. */
SHZ_INLINE void ksma_light2_pass_c(uint32_t *dst, size_t stride, const float (*normals)[4],
                                   const ksma_mesh_light2_t *light, size_t count) SHZ_NOEXCEPT {
    uint8_t *out = (uint8_t *)dst;
    size_t k;

    for (k = 0; k < count; k++) {
        *(shz_alias_uint32_t *)(void *)(out + k * stride) =
            ksma_mesh_lit2_argb_c(normals[k], light);
    }
}

/** \brief The three constant vectors of the colour step, one per channel:
    (c0 255/2, c1 255/2, amb 255, 0). Made once for each light. */
SHZ_INLINE void ksma_light2_pass_consts_(float out[12], const ksma_mesh_light2_t *light)
    SHZ_NOEXCEPT {
    unsigned k;

    for (k = 0u; k < 3u; k++) {
        out[4u * k + 0u] = ksma_mulf(light->c0[k], KSMA_LIGHT2_HALF_BYTE);
        out[4u * k + 1u] = ksma_mulf(light->c1[k], KSMA_LIGHT2_HALF_BYTE);
        out[4u * k + 2u] = ksma_mulf(light->amb[k], KSMA_MESH_LIT2_BYTE);
        out[4u * k + 3u] = 0.0f;
    }
}

/** \brief XMTRX = the matrix whose first two rows are l0 and l1 (the rest 0), so FTRV of a
    normal gives (n . l0, n . l1, 0, 0). */
SHZ_INLINE void ksma_light2_pass_xmtrx_(const ksma_mesh_light2_t *light) SHZ_NOEXCEPT {
    shz_mat4x4_t m __attribute__((aligned(8)));

    shz_mat4x4_init_zero(&m);
    m.elem2D[0][0] = light->l0.x;
    m.elem2D[1][0] = light->l0.y;
    m.elem2D[2][0] = light->l0.z;
    m.elem2D[0][1] = light->l1.x;
    m.elem2D[1][1] = light->l1.y;
    m.elem2D[2][1] = light->l1.z;
    shz_xmtrx_load_4x4(&m);
}

#if KSMA_SH4
/* One channel: FTRC of the FIPR result F into an integer, clamped at 255 with no branch
   (above 255 the mask m is all ones: OR then AND 255 gives 255), left in R. */
#define KSMA_LIGHT2_CHANNEL_(F, R) \
    "ftrc    " F ", fpul\n\t" \
    "sts     fpul, " R "\n\t" \
    "cmp/hi  %[c255], " R "\n\t" \
    "movt    %[m]\n\t" \
    "neg     %[m], %[m]\n\t" \
    "or      %[m], " R "\n\t" \
    "and     %[c255], " R "\n\t"

/** \brief The SH-4 loop. consts: the twelve floats of ksma_light2_pass_consts_, on 4 bytes.
    XMTRX holds the light rows (ksma_light2_pass_xmtrx_). count at least 1. */
SHZ_INLINE void ksma_light2_pass_sh4(uint32_t *dst, size_t stride, const float (*normals)[4],
                                     const float *consts, uint32_t alpha, size_t count)
    SHZ_NOEXCEPT {
    uint32_t *d = dst;
    const float *n = normals[0];
    const float *c = consts;
    size_t left = count;
    uint32_t r;
    uint32_t g;
    uint32_t b;
    uint32_t m;
    uint32_t t;
    uint32_t u;
    const uint32_t c255 = 255u;

    __asm__ __volatile__(
        KSMA_MESH_FP_ENTER_("%[t]", "%[u]")
        "fmov.s  @%[c]+, fr4\n\t"
        "fmov.s  @%[c]+, fr5\n\t"
        "fmov.s  @%[c]+, fr6\n\t"
        "fmov.s  @%[c]+, fr7\n\t"
        "fmov.s  @%[c]+, fr8\n\t"
        "fmov.s  @%[c]+, fr9\n\t"
        "fmov.s  @%[c]+, fr10\n\t"
        "fmov.s  @%[c]+, fr11\n\t"
        "fmov.s  @%[c]+, fr12\n\t"
        "fmov.s  @%[c]+, fr13\n\t"
        "fmov.s  @%[c]+, fr14\n\t"
        "fmov.s  @%[c]+, fr15\n\t"
        "1:\n\t"
        "fmov.s  @%[n]+, fr0\n\t"
        "fmov.s  @%[n]+, fr1\n\t"
        "fmov.s  @%[n]+, fr2\n\t"
        "fmov.s  @%[n]+, fr3\n\t"
        "pref    @%[n]\n\t"
        "ftrv    xmtrx, fv0\n\t"
        "fmov    fr0, fr2\n\t"
        "fabs    fr2\n\t"
        "fadd    fr2, fr0\n\t"
        "fmov    fr1, fr3\n\t"
        "fabs    fr3\n\t"
        "fadd    fr3, fr1\n\t"
        "fldi1   fr2\n\t"
        "fldi0   fr3\n\t"
        "fipr    fv0, fv4\n\t"
        "fipr    fv0, fv8\n\t"
        "fipr    fv0, fv12\n\t"
        KSMA_LIGHT2_CHANNEL_("fr7", "%[r]")
        KSMA_LIGHT2_CHANNEL_("fr11", "%[g]")
        KSMA_LIGHT2_CHANNEL_("fr15", "%[b]")
        /* FIPR left its result in each constant vector's last slot: zero it again so a
           NaN normal cannot spoil the vertices after it. */
        "fldi0   fr7\n\t"
        "fldi0   fr11\n\t"
        "fldi0   fr15\n\t"
        "shll16  %[r]\n\t"
        "shll8   %[g]\n\t"
        "or      %[alpha], %[b]\n\t"
        "or      %[r], %[g]\n\t"
        "or      %[g], %[b]\n\t"
        "mov.l   %[b], @%[d]\n\t"
        "dt      %[left]\n\t"
        "bf/s    1b\n\t"
        "add     %[stride], %[d]\n\t"
        KSMA_MESH_FP_LEAVE_
        : [d] "+r" (d), [n] "+r" (n), [c] "+r" (c), [left] "+r" (left),
          [r] "=&r" (r), [g] "=&r" (g), [b] "=&r" (b), [m] "=&r" (m),
          [t] "=&r" (t), [u] "=&r" (u)
        : [stride] "r" (stride), [alpha] "r" (alpha), [c255] "r" (c255)
        : "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7", "fr8", "fr9", "fr10",
          "fr11", "fr12", "fr13", "fr14", "fr15", "fpul", "t", "memory");
}
#undef KSMA_LIGHT2_CHANNEL_
#endif

/** \brief Colour count vertices: word k at (uint8_t *)dst + k stride gets the colour of
    normals[k]. dst on 4, stride a multiple of 4, normals on 8, light on 8. */
SHZ_INLINE void ksma_light2_pass(uint32_t *dst, size_t stride, const float (*normals)[4],
                                 const ksma_mesh_light2_t *light, size_t count) SHZ_NOEXCEPT {
    KSMA_ASSERT_ALIGNED(dst, 4);
    KSMA_ASSERT_ALIGNED(normals, 8);
    KSMA_ASSERT_ALIGNED(light, 8);
    assert(stride % 4u == 0u);
    if (count == 0u) {
        return;
    }
#if KSMA_SH4
    {
        float consts[12] __attribute__((aligned(8)));
        uint32_t caller_fpscr;
        uint32_t plain_fpscr;

        /* The set-up below is compiled float code: run it with PR, SZ and RM at 0 too. */
        __asm__ __volatile__("sts     fpscr, %0" : "=r" (caller_fpscr));
        plain_fpscr = caller_fpscr & ~(uint32_t)0x380003u;
        __asm__ __volatile__("lds     %0, fpscr" : : "r" (plain_fpscr) : "memory");
        ksma_light2_pass_consts_(consts, light);
        ksma_light2_pass_xmtrx_(light);
        ksma_light2_pass_sh4(dst, stride, normals, consts, light->alpha, count);
        __asm__ __volatile__("lds     %0, fpscr" : : "r" (caller_fpscr) : "memory");
    }
#else
    ksma_light2_pass_c(dst, stride, normals, light, count);
#endif
}

#ifdef __cplusplus
}
#endif

#endif /* KSMA_LIGHT2_PASS_H */
