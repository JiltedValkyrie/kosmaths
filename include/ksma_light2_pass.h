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

    THE COLOUR, for a normal n and the light's fields (ksma_mesh_lit2.h), in two passes over
    runs of up to KSMA_LIGHT2_RUN vertices, through a scratch buffer that stays in the cache:
      pass 1, XMTRX = the light matrix, rows (l0, l1, l0, l1):
        FTRV n gives (d0, d1, d0, d1); m0 = d0 + |d0| = 2 max(d0, 0), m1 likewise; store m0, m1
      pass 2, XMTRX = the colour matrix, row k = (c0[k] 255/4, c1[k] 255/4, amb[k] 255/2 -
        255/2, 0) for red, green, blue, and blue again, so FTRV (m0, m1, 1, 0) gives
        q = v / 2 - 255/2 for each channel, v the channel before its clamp:
        channel = 255 + q - |q| = min(v, 255)                     clamp, no branch
        red, green rounded to integers by adding and taking away 1.5 x 2^23
        p = 256 (256 red + green + 255/256) + (q - |q|)_blue      exact: below 2^24
        word = FTRC(p) | alpha                                     one FTRC a vertex
    Every channel is worked out and packed in the FPU; the integer side only ORs the alpha in
    and stores. Each pass works on two vertices at once, their instructions interleaved. The
    colour word is alpha | red << 16 | green << 8 | blue, as ksma_mesh_lit2_argb_c's.

    Inputs: normals, one float[4] (nx, ny, nz, w) for each vertex, on 8 bytes (w is not read);
      the light made by ksma_mesh_light2_make (its colours are >= 0). dst: the first colour
      word, on 4 bytes, and the step in bytes between words (32 for the colour words of
      ksma_mesh_vtx_t records). The prefetches may touch up to 32 bytes past the normals and
      two steps past the last word; a prefetch never faults on RAM. A NaN normal gives a
      meaningless colour in its own word only; nothing else is written.
    Overwrites: count words at dst, dst + stride, ...; nothing else. XMTRX: overwritten when
      count is at least 1. FPSCR: PR, SZ and RM are 0 for the C set-up, the loops run with SZ
      = 1 (paired moves), and the caller's FPSCR is given back. FR is left as the caller had
      it.
    Error bound: each channel within one byte step of ksma_mesh_lit2_argb_c's (FTRV rounds
      differently from shz_vec3_dot2 and shz_fmaf, and red and green round to nearest where the
      C form truncates); alpha exact.
    Bit-identical to ksma_light2_pass_c: NO, for the reason above.
    Cycles: 34.7 a vertex in the interpreter's pipeline model (cache hits; v0.20 gave 54.0).

    Version: v0.30
    The effect: every vertex of a mesh coloured by its two lights before the fast send.
    Use it for: props and figure parts lit per vertex every frame, sent by ksma_mesh_send.
    Recommended: lit props and the nearest characters. Run the pass on the mesh's own records,
      load XMTRX with View x World again, then ksma_mesh_send (see "RECOMMENDED PATH" in
      ksma_mesh.h). Do not copy the mesh first.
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

#define KSMA_LIGHT2_RUN        64u      /**< \brief Vertices a run: the scratch is 512 bytes. */
#define KSMA_LIGHT2_QUARTER    63.75f   /**< \brief 255 / 4: q = v / 2, m = 2 max(d, 0). */
#define KSMA_LIGHT2_HALF       127.5f   /**< \brief 255 / 2. */
#define KSMA_LIGHT2_PACK       256.0f   /**< \brief One channel's step in the packed word. */
#define KSMA_LIGHT2_MAGIC      12582912.0f   /**< \brief 1.5 x 2^23: rounds to an integer. */
#define KSMA_LIGHT2_MAGIC_255  12583167.0f   /**< \brief 1.5 x 2^23 + 255. */
#define KSMA_LIGHT2_BLUE_TOP   0.99609375f   /**< \brief 255 / 256: blue's 255 before the
                                                  last multiply by 256. */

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

/** \brief The light matrix: rows (l0, l1, l0, l1), so FTRV of a normal gives each dot
    twice, and m = d + |d| needs no register copy. */
SHZ_INLINE void ksma_light2_pass_light_matrix_(shz_mat4x4_t *m, const ksma_mesh_light2_t *light)
    SHZ_NOEXCEPT {
    unsigned row;

    shz_mat4x4_init_zero(m);
    for (row = 0u; row < 4u; row += 2u) {
        m->elem2D[0][row] = light->l0.x;
        m->elem2D[1][row] = light->l0.y;
        m->elem2D[2][row] = light->l0.z;
        m->elem2D[0][row + 1u] = light->l1.x;
        m->elem2D[1][row + 1u] = light->l1.y;
        m->elem2D[2][row + 1u] = light->l1.z;
    }
}

/** \brief The colour matrix: FTRV of (m0, m1, 1, 0) gives q = v / 2 - 255/2 for red, green,
    blue and blue again (row 3 = row 2: the second copy is the one FABS turns into |q|), v the
    channel before its clamp. */
SHZ_INLINE void ksma_light2_pass_colour_matrix_(shz_mat4x4_t *m,
                                                const ksma_mesh_light2_t *light) SHZ_NOEXCEPT {
    unsigned k;

    shz_mat4x4_init_zero(m);
    for (k = 0u; k < 3u; k++) {
        m->elem2D[0][k] = light->c0[k] * KSMA_LIGHT2_QUARTER;
        m->elem2D[1][k] = light->c1[k] * KSMA_LIGHT2_QUARTER;
        m->elem2D[2][k] = light->amb[k] * KSMA_LIGHT2_HALF - KSMA_LIGHT2_HALF;
    }
    m->elem2D[0][3] = m->elem2D[0][2];
    m->elem2D[1][3] = m->elem2D[1][2];
    m->elem2D[2][3] = m->elem2D[2][2];
}

#if KSMA_SH4
/* Pass 1 on two vertices, A in fv0 and B in fv4: load both normals, FTRV both, then
   m = d + |d| from the doubled dots for both, and both pairs (m0, m1) stored. */
#define KSMA_LIGHT2_P1_TWO_ \
    "fmov    @%[n]+, dr0\n\t" \
    "mov     %[n], %[t]\n\t" \
    "fmov    @%[n]+, dr2\n\t" \
    "add     #64, %[t]\n\t" \
    "fmov    @%[n]+, dr4\n\t" \
    "ftrv    xmtrx, fv0\n\t" \
    "fmov    @%[n]+, dr6\n\t" \
    "pref    @%[t]\n\t" \
    "ftrv    xmtrx, fv4\n\t" \
    "fabs    fr2\n\t" \
    "fabs    fr3\n\t" \
    "fadd    fr2, fr0\n\t" \
    "fabs    fr6\n\t" \
    "fadd    fr3, fr1\n\t" \
    "fabs    fr7\n\t" \
    "fadd    fr6, fr4\n\t" \
    "fadd    fr7, fr5\n\t" \
    "fmov    dr0, @%[s]\n\t" \
    "add     #8, %[s]\n\t" \
    "fmov    dr4, @%[s]\n\t" \
    "add     #8, %[s]\n\t"

/* Pass 1 on the last vertex of an odd count, in fv0. */
#define KSMA_LIGHT2_P1_ONE_ \
    "fmov    @%[n]+, dr0\n\t" \
    "fmov    @%[n]+, dr2\n\t" \
    "ftrv    xmtrx, fv0\n\t" \
    "fabs    fr2\n\t" \
    "fabs    fr3\n\t" \
    "fadd    fr2, fr0\n\t" \
    "fadd    fr3, fr1\n\t" \
    "fmov    dr0, @%[s]\n\t"

/** \brief Pass 1: count pairs (m0, m1) into scratch. XMTRX = the light matrix. count >= 1. */
SHZ_INLINE void ksma_light2_pass_dots_sh4(float *scratch, const float *normals, size_t count)
    SHZ_NOEXCEPT {
    float *s = scratch;
    const float *n = normals;
    size_t pairs = count >> 1;
    const size_t odd = count & 1u;
    uint32_t t;

    __asm__ __volatile__(
        "fschg\n\t"
        "tst     %[pairs], %[pairs]\n\t"
        "bt      2f\n\t"
        "1:\n\t"
        KSMA_LIGHT2_P1_TWO_
        "dt      %[pairs]\n\t"
        "bf      1b\n\t"
        "2:\n\t"
        "tst     %[odd], %[odd]\n\t"
        "bt      3f\n\t"
        KSMA_LIGHT2_P1_ONE_
        "3:\n\t"
        "fschg\n\t"
        : [s] "+r" (s), [n] "+r" (n), [pairs] "+r" (pairs), [t] "=&r" (t)
        : [odd] "r" (odd)
        : "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7", "t", "memory");
}

/* Pass 2 on two vertices, P in fv4 (copies in fr8, fr9) and Q in fv12 (copies in fr10,
   fr11); lane 3 of each holds blue's second copy. fr0 = 256, fr1 = 1.5 x 2^23 + 255,
   fr2 = 1.5 x 2^23, fr3 = 255 / 256. Clamp, round and pack both in the FPU, interleaved,
   then one FTRC each, the alpha ORed in and both words stored. */
#define KSMA_LIGHT2_P2_TWO_ \
    "fmov    @%[s]+, dr4\n\t" \
    "fldi1   fr6\n\t" \
    "fldi0   fr7\n\t" \
    "ftrv    xmtrx, fv4\n\t" \
    "fmov    @%[s]+, dr12\n\t" \
    "fldi1   fr14\n\t" \
    "fldi0   fr15\n\t" \
    "ftrv    xmtrx, fv12\n\t" \
    "mov     %[d], %[t]\n\t" \
    "fmov    dr4, dr8\n\t" \
    "add     %[step2], %[t]\n\t" \
    "fabs    fr8\n\t" \
    "fsub    fr8, fr4\n\t" \
    "fabs    fr9\n\t" \
    "fsub    fr9, fr5\n\t" \
    "fabs    fr7\n\t" \
    "fsub    fr7, fr6\n\t" \
    "fmov    dr12, dr10\n\t" \
    "fadd    fr1, fr4\n\t" \
    "fabs    fr10\n\t" \
    "fadd    fr1, fr5\n\t" \
    "fabs    fr11\n\t" \
    "fsub    fr10, fr12\n\t" \
    "fabs    fr15\n\t" \
    "fsub    fr11, fr13\n\t" \
    "pref    @%[t]\n\t" \
    "fsub    fr15, fr14\n\t" \
    "fsub    fr2, fr4\n\t" \
    "fsub    fr2, fr5\n\t" \
    "fadd    fr1, fr12\n\t" \
    "fadd    fr1, fr13\n\t" \
    "fmac    fr0, fr4, fr5\n\t" \
    "fsub    fr2, fr12\n\t" \
    "fsub    fr2, fr13\n\t" \
    "fadd    fr3, fr5\n\t" \
    "fmac    fr0, fr12, fr13\n\t" \
    "fmac    fr0, fr5, fr6\n\t" \
    "fadd    fr3, fr13\n\t" \
    "ftrc    fr6, fpul\n\t" \
    "fmac    fr0, fr13, fr14\n\t" \
    "sts     fpul, %[w]\n\t" \
    "ftrc    fr14, fpul\n\t" \
    "or      %[alpha], %[w]\n\t" \
    "mov.l   %[w], @%[d]\n\t" \
    "add     %[stride], %[d]\n\t" \
    "sts     fpul, %[w]\n\t" \
    "or      %[alpha], %[w]\n\t" \
    "mov.l   %[w], @%[d]\n\t" \
    "add     %[stride], %[d]\n\t"

/* Pass 2 on the last vertex of an odd count, in fv4. */
#define KSMA_LIGHT2_P2_ONE_ \
    "fmov    @%[s]+, dr4\n\t" \
    "fldi1   fr6\n\t" \
    "fldi0   fr7\n\t" \
    "ftrv    xmtrx, fv4\n\t" \
    "fmov    dr4, dr8\n\t" \
    "fabs    fr8\n\t" \
    "fabs    fr9\n\t" \
    "fabs    fr7\n\t" \
    "fsub    fr8, fr4\n\t" \
    "fsub    fr9, fr5\n\t" \
    "fsub    fr7, fr6\n\t" \
    "fadd    fr1, fr4\n\t" \
    "fadd    fr1, fr5\n\t" \
    "fsub    fr2, fr4\n\t" \
    "fsub    fr2, fr5\n\t" \
    "fmac    fr0, fr4, fr5\n\t" \
    "fadd    fr3, fr5\n\t" \
    "fmac    fr0, fr5, fr6\n\t" \
    "ftrc    fr6, fpul\n\t" \
    "sts     fpul, %[w]\n\t" \
    "or      %[alpha], %[w]\n\t" \
    "mov.l   %[w], @%[d]\n\t"

/** \brief Pass 2: count colour words from scratch. XMTRX = the colour matrix. consts: 256,
    1.5 x 2^23 + 255, 1.5 x 2^23, 255 / 256, on 8 bytes. count >= 1. */
SHZ_INLINE void ksma_light2_pass_colour_sh4(uint32_t *dst, size_t stride, const float *scratch,
                                            const float *consts, uint32_t alpha, size_t count)
    SHZ_NOEXCEPT {
    uint32_t *d = dst;
    const float *s = scratch;
    const float *c = consts;
    size_t pairs = count >> 1;
    const size_t odd = count & 1u;
    const size_t step2 = 4u * stride;
    uint32_t t;
    uint32_t w;

    __asm__ __volatile__(
        "fschg\n\t"
        "fmov    @%[c]+, dr0\n\t"
        "fmov    @%[c]+, dr2\n\t"
        "tst     %[pairs], %[pairs]\n\t"
        "bt      2f\n\t"
        "1:\n\t"
        KSMA_LIGHT2_P2_TWO_
        "dt      %[pairs]\n\t"
        "bf      1b\n\t"
        "2:\n\t"
        "tst     %[odd], %[odd]\n\t"
        "bt      3f\n\t"
        KSMA_LIGHT2_P2_ONE_
        "3:\n\t"
        "fschg\n\t"
        : [d] "+r" (d), [s] "+r" (s), [c] "+r" (c), [pairs] "+r" (pairs), [t] "=&r" (t),
          [w] "=&r" (w)
        : [stride] "r" (stride), [step2] "r" (step2), [alpha] "r" (alpha), [odd] "r" (odd)
        : "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7", "fr8", "fr9", "fr10",
          "fr11", "fr12", "fr13", "fr14", "fr15", "fpul", "t", "memory");
}
#undef KSMA_LIGHT2_P1_TWO_
#undef KSMA_LIGHT2_P1_ONE_
#undef KSMA_LIGHT2_P2_TWO_
#undef KSMA_LIGHT2_P2_ONE_

/** \brief The SH-4 form: runs of up to KSMA_LIGHT2_RUN vertices, each through pass 1 and
    pass 2. Runs with PR, SZ and RM at 0 outside the loops (ksma_light2_pass sets them). */
SHZ_INLINE void ksma_light2_pass_sh4(uint32_t *dst, size_t stride, const float (*normals)[4],
                                     const ksma_mesh_light2_t *light, size_t count)
    SHZ_NOEXCEPT {
    shz_mat4x4_t light_m __attribute__((aligned(8)));
    shz_mat4x4_t colour_m __attribute__((aligned(8)));
    float scratch[KSMA_LIGHT2_RUN * 2u] __attribute__((aligned(8)));
    float consts[4] __attribute__((aligned(8)));
    uint8_t *out = (uint8_t *)dst;
    size_t done = 0u;

    consts[0] = KSMA_LIGHT2_PACK;
    consts[1] = KSMA_LIGHT2_MAGIC_255;
    consts[2] = KSMA_LIGHT2_MAGIC;
    consts[3] = KSMA_LIGHT2_BLUE_TOP;
    ksma_light2_pass_light_matrix_(&light_m, light);
    ksma_light2_pass_colour_matrix_(&colour_m, light);
    while (done < count) {
        const size_t left = count - done;
        const size_t run = left < KSMA_LIGHT2_RUN ? left : KSMA_LIGHT2_RUN;

        shz_xmtrx_load_4x4(&light_m);
        ksma_light2_pass_dots_sh4(scratch, normals[done], run);
        shz_xmtrx_load_4x4(&colour_m);
        ksma_light2_pass_colour_sh4((uint32_t *)(void *)(out + done * stride), stride, scratch,
                                    consts, light->alpha, run);
        done += run;
    }
}
#endif

/** \brief Colour count vertices: word k at (uint8_t *)dst + k stride gets the colour of
    normals[k]. dst on 4, stride a multiple of 4, normals on 8, light on 8. */
/* kosmos:node
   id: ksma.light2.pass
   title: Two-light vertex pass
   call: ksma_light2_pass
   stage: step
   arg: dst runtime
   arg: stride int "Stride" default=32
   arg: normals runtime
   arg: light runtime
   arg: count int "Vertex count" default=0
*/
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
        const uint32_t caller_fpscr = ksma_fpscr_get();

        /* The set-up below is compiled float code: run it with PR, SZ and RM at 0 too. */
        ksma_fpscr_set(caller_fpscr & ~KSMA_FPSCR_PR_SZ_RM);
        ksma_light2_pass_sh4(dst, stride, normals, light, count);
        ksma_fpscr_set(caller_fpscr);
    }
#else
    ksma_light2_pass_c(dst, stride, normals, light, count);
#endif
}

#ifdef __cplusplus
}
#endif

#endif /* KSMA_LIGHT2_PASS_H */
