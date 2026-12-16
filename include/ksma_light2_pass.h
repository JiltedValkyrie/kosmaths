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
        d0 = FIPR(n, l0), d1 = FIPR(n, l1)           fv8 and fv12 hold l0 and l1, w = 0
        m0 = d0 + |d0| = 2 max(d0, 0), m1 likewise   no branch
        (R, G, B) = FTRV(colour matrix, (m0, m1, 1, 0))
                    each row: (c0 255/2, c1 255/2, amb 255, 0) for its channel
        byte = min(FTRC(channel), 255)               integer clamp, no branch
    The word written is alpha | red << 16 | green << 8 | blue, as ksma_mesh_lit2_argb_c's.

    THE LOOP is pipelined one vertex deep: each pass loads normal k and works out its colour
    with FIPR and FTRV, while the FTRC, clamp, pack and store of vertex k - 1 fill the gaps.
    It prefetches the normals 64 bytes ahead and the colour word two steps ahead.

    Inputs: normals, one float[4] (nx, ny, nz, 0) for each vertex, on 8 bytes (w must be 0);
      the light made by ksma_mesh_light2_make (its colours are >= 0). dst: the first colour
      word, on 4 bytes, and the step in bytes between words (32 for the colour words of
      ksma_mesh_vtx_t records). The prefetches may touch up to 64 bytes past the normals and
      two steps past the last word; a prefetch never faults on RAM.
    Overwrites: count words at dst, dst + stride, ...; nothing else. XMTRX: overwritten when
      count is at least 1 (it holds the colour matrix on return). FPSCR: PR, SZ and RM are set
      to 0 for the whole call, set-up included, and the caller's FPSCR is given back. FR is
      left as the caller had it.
    Error bound: each channel within one byte step of ksma_mesh_lit2_argb_c's (FTRV and FIPR
      round differently from shz_vec3_dot2 and shz_fmaf); alpha exact.
    Bit-identical to ksma_light2_pass_c: NO, for the reason above.
    Cycles: not timed.

    Version: v0.20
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

/** \brief The two light vectors as FIPR reads them: (l0, 0) then (l1, 0). */
SHZ_INLINE void ksma_light2_pass_dirs_(float out[8], const ksma_mesh_light2_t *light)
    SHZ_NOEXCEPT {
    out[0] = light->l0.x;
    out[1] = light->l0.y;
    out[2] = light->l0.z;
    out[3] = 0.0f;
    out[4] = light->l1.x;
    out[5] = light->l1.y;
    out[6] = light->l1.z;
    out[7] = 0.0f;
}

/** \brief XMTRX = the colour matrix: FTRV of (m0, m1, 1, 0) gives the three channels as
    floats before the FTRC. Row k is (c0[k] 255/2, c1[k] 255/2, amb[k] 255, 0); row 3 is 0. */
SHZ_INLINE void ksma_light2_pass_xmtrx_(const ksma_mesh_light2_t *light) SHZ_NOEXCEPT {
    shz_mat4x4_t m __attribute__((aligned(8)));
    unsigned k;

    shz_mat4x4_init_zero(&m);
    for (k = 0u; k < 3u; k++) {
        m.elem2D[0][k] = light->c0[k] * KSMA_LIGHT2_HALF_BYTE;
        m.elem2D[1][k] = light->c1[k] * KSMA_LIGHT2_HALF_BYTE;
        m.elem2D[2][k] = light->amb[k] * KSMA_MESH_LIT2_BYTE;
    }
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

/* Loads the next normal into fv0 and prefetches the normals 64 bytes ahead. */
#define KSMA_LIGHT2_LOAD_ \
    "fmov.s  @%[n]+, fr0\n\t" \
    "fmov.s  @%[n]+, fr1\n\t" \
    "fmov.s  @%[n]+, fr2\n\t" \
    "fmov.s  @%[n]+, fr3\n\t" \
    "mov     %[n], %[t]\n\t" \
    "add     #64, %[t]\n\t" \
    "pref    @%[t]\n\t"

/* The two dots: d0 into fr7, d1 into fr3. The second FIPR reads fr3 = d0 as w, times 0. */
#define KSMA_LIGHT2_DOTS_ \
    "fipr    fv8, fv0\n\t" \
    "fmov    fr3, fr7\n\t" \
    "fipr    fv12, fv0\n\t"

/* m0 and m1 from the dots, then FTRV through the colour matrix: the channels in fr4 to fr6. */
#define KSMA_LIGHT2_COLOUR_ \
    "fmov    fr7, fr4\n\t" \
    "fmov    fr3, fr5\n\t" \
    "fmov    fr4, fr0\n\t" \
    "fabs    fr0\n\t" \
    "fadd    fr0, fr4\n\t" \
    "fmov    fr5, fr1\n\t" \
    "fabs    fr1\n\t" \
    "fadd    fr1, fr5\n\t" \
    "fldi1   fr6\n\t" \
    "fldi0   fr7\n\t" \
    "ftrv    xmtrx, fv4\n\t"

/* The colour word of the vertex whose channels are in fr4 to fr6: clamped, packed with
   alpha and stored at d. d steps on, and the word two steps on is prefetched. */
#define KSMA_LIGHT2_STORE_ \
    KSMA_LIGHT2_CHANNEL_("fr4", "%[r]") \
    KSMA_LIGHT2_CHANNEL_("fr5", "%[g]") \
    KSMA_LIGHT2_CHANNEL_("fr6", "%[b]") \
    "shll16  %[r]\n\t" \
    "shll8   %[g]\n\t" \
    "or      %[alpha], %[b]\n\t" \
    "or      %[r], %[g]\n\t" \
    "or      %[g], %[b]\n\t" \
    "mov.l   %[b], @%[d]\n\t" \
    "add     %[stride], %[d]\n\t" \
    "mov     %[d], %[t]\n\t" \
    "add     %[stride], %[t]\n\t" \
    "pref    @%[t]\n\t"

/** \brief The SH-4 loop. dirs: the eight floats of ksma_light2_pass_dirs_, on 8 bytes.
    XMTRX holds the colour matrix (ksma_light2_pass_xmtrx_). count at least 1. Runs with PR,
    SZ and RM at 0, which ksma_light2_pass sets. Each pass of label 1 loads and colours
    vertex k while it stores vertex k - 1; the store after label 2 is the last vertex's. */
SHZ_INLINE void ksma_light2_pass_sh4(uint32_t *dst, size_t stride, const float (*normals)[4],
                                     const float *dirs, uint32_t alpha, size_t count)
    SHZ_NOEXCEPT {
    uint32_t *d = dst;
    const float *n = normals[0];
    const float *c = dirs;
    size_t left = count;
    uint32_t r;
    uint32_t g;
    uint32_t b;
    uint32_t m;
    uint32_t t;
    const uint32_t c255 = 255u;

    __asm__ __volatile__(
        "fmov.s  @%[c]+, fr8\n\t"
        "fmov.s  @%[c]+, fr9\n\t"
        "fmov.s  @%[c]+, fr10\n\t"
        "fmov.s  @%[c]+, fr11\n\t"
        "fmov.s  @%[c]+, fr12\n\t"
        "fmov.s  @%[c]+, fr13\n\t"
        "fmov.s  @%[c]+, fr14\n\t"
        "fmov.s  @%[c]+, fr15\n\t"
        KSMA_LIGHT2_LOAD_
        KSMA_LIGHT2_DOTS_
        KSMA_LIGHT2_COLOUR_
        "dt      %[left]\n\t"
        "bt      2f\n\t"
        "1:\n\t"
        KSMA_LIGHT2_LOAD_
        KSMA_LIGHT2_DOTS_
        KSMA_LIGHT2_STORE_
        KSMA_LIGHT2_COLOUR_
        "dt      %[left]\n\t"
        "bf      1b\n\t"
        "2:\n\t"
        KSMA_LIGHT2_STORE_
        : [d] "+r" (d), [n] "+r" (n), [c] "+r" (c), [left] "+r" (left),
          [r] "=&r" (r), [g] "=&r" (g), [b] "=&r" (b), [m] "=&r" (m), [t] "=&r" (t)
        : [stride] "r" (stride), [alpha] "r" (alpha), [c255] "r" (c255)
        : "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7", "fr8", "fr9", "fr10",
          "fr11", "fr12", "fr13", "fr14", "fr15", "fpul", "t", "memory");
}
#undef KSMA_LIGHT2_LOAD_
#undef KSMA_LIGHT2_DOTS_
#undef KSMA_LIGHT2_COLOUR_
#undef KSMA_LIGHT2_STORE_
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
        float dirs[8] __attribute__((aligned(8)));
        uint32_t caller_fpscr;
        uint32_t plain_fpscr;

        /* The set-up below is compiled float code: run it with PR, SZ and RM at 0 too. */
        __asm__ __volatile__("sts     fpscr, %0" : "=r" (caller_fpscr));
        plain_fpscr = caller_fpscr & ~(uint32_t)0x180003u;
        __asm__ __volatile__("lds     %0, fpscr" : : "r" (plain_fpscr) : "memory");
        ksma_light2_pass_dirs_(dirs, light);
        ksma_light2_pass_xmtrx_(light);
        ksma_light2_pass_sh4(dst, stride, normals, dirs, light->alpha, count);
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
