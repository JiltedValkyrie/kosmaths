/* KOSMOS Maths: two-bone vertex skinning

   ksma_skin.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM
*/

/** \file    ksma_skin.h
    \brief   Skin a stream of vertices by two bones each: the first bone's image by FTRV, the second's by
             three FIPRs, blended by the vertex's weight.

    A skinned model on a renderer without a vertex shader does this for every vertex, every frame: each
    vertex names a first bone, a second bone and the first bone's weight, and its position is the
    weighted sum of its images under the two bones' matrices. Most vertices sit on one bone (their
    weight is all on the first, or the two bones are the same), and a mesh stored by first bone reuses
    one matrix over a long run. So the first bone's matrix lives in XMTRX and is loaded only when the
    first bone changes; the second bone's image, when it is needed, is three FIPRs against that bone's
    rows.

    The vertex in: a record at in + k in_stride. in and in_stride are multiples of 4, in_stride at
    least 12. Floats x, y, z at bytes 0..11, and the skin word, a 32-bit word at byte word_at (a
    multiple of 4, word_at + 4 at most in_stride; it may be one of x, y, z, whose value is then the
    word read as a float: q sets its sign and exponent, and a q of 32640 or more makes it infinite
    or NaN):
        bits 0..7    a, the first bone's index
        bits 8..15   b, the second bone's index
        bits 16..31  q, the first bone's weight in 1 / 32767 (32767 = 1). q above 32767 is out of
                     contract: the C form and the SH-4 form may then give different positions.
    An index at or past bone_count is read as 0 for a, and as a for b. bone_count is at least 1.
    A bone: three rows of a 3 x 4 matrix (ksma_skin_bone_t, 48 bytes; on the SH-4 on a multiple of
    4, elsewhere on its type's alignment, 16 on a GCC host where shz_vec4_t is a vector type); a point's
    image is (row0 . (x, y, z, 1), row1 . (x, y, z, 1), row2 . (x, y, z, 1)).
    The position out: floats x', y', z' at out + k out_stride (out and out_stride multiples of 4,
    out_stride at least 12; in and out must not overlap):
        q >= KSMA_SKIN_SOLO or b == a:   x' = A (x, y, z, 1)
        otherwise:                       x' = w A (x, y, z, 1) + (1 - w) B (x, y, z, 1),  w = q x (1 / 32767)
    Nothing else of the output record is written.

    The cut at 0.999. KSMA_SKIN_SOLO (32735) is the first q whose w is at least 0.999: a weight that
    close to 1 skips the second bone, which is the speed (a one-bone vertex costs about a quarter of a
    blended one). Its error, against the exact blend w A v + (1 - w) B v, is (1 - w) |B v - A v| on each
    component: at most 32 / 32767 (under 0.001) of the distance between the vertex's two images.

    XMTRX: OVERWRITTEN when count is at least 1. On return it holds the matrix of the last vertex's
    first bone after the index rule (bone 0 when that vertex's a is at or past bone_count), a 3 x 4 with
    (0, 0, 0, 1) as its last row. count 0 loads nothing and leaves XMTRX as it was. Whatever XMTRX
    held before is not read.

    FPSCR: the state GCC's -m4-single code keeps, which the SH-4 loop needs and does not change:
    PR = 0 (FTRV and FIPR are single-precision instructions), SZ = 0 (each FMOV moves 4 bytes) and
    FR = 0 (the loop names the bank-0 registers, and swaps banks only to load XMTRX). A debug build
    asserts it.

    Bit-identical to the plain loop (ksma_skin_blend2_c, which is the loop written with SH4ZAM's calls):
    - a vertex on one bone: YES. The same matrix in XMTRX (loaded from the same rows), the same FTRV.
    - a blended vertex: NO. The plain loop takes the second image by fmul and fmac (shz_vec4_dot) and
      the SH-4 loop by FIPR. The bound below holds for both.

    Error bound, RA, RB being an image's component and PA, PB the largest of its four products (FTRV
    and FIPR are each within (P + |R|) x 2^-21):
    - a vertex on one bone, against the exact A v: (PA + |RA|) x 2^-21.
    - a blended vertex, against the exact w A v + (1 - w) B v with the same float w:
      (w (PA + |RA|) + (1 - w) (PB + |RB|)) x 2^-20 + |x'| x 2^-22.
    - a vertex cut at 0.999 (q >= KSMA_SKIN_SOLO, b != a), against that exact blend:
      (PA + |RA|) x 2^-21 + (1 - w) |RB - RA|.

    Cycles E a vertex (the model of the SH-4 pipeline, every access a cache hit, -O2; the first bone
    changing every 16 vertices unless said), plain loop -> SH-4 loop: one bone 36.9 -> 17.0, blended
    87.9 -> 66.5, every third vertex blended 53.7 -> 33.3, a new first bone every vertex 66.0 -> 39.5.
    At -O3 the SH-4 loop is the same and the plain loop 38.1, 85.1, 53.5 and 69.0. It pays most where
    runs of vertices share their first bone: a one-bone vertex on the first bone of the vertex before
    is about 28.5 instructions, two a cycle at most; the XMTRX load every 16 vertices brings the
    average to 30 instructions and 17 cycles.
    Not timed on a console.

    Version: v0.10
    The effect: nothing on screen. The same skinned positions, to the bounds above (identical for
    one-bone vertices), in fewer SH-4 cycles.
    Use it for: skinned meshes with up to two bones a vertex, stored so that runs of vertices share
    their first bone.
*/

#ifndef KSMA_SKIN_H
#define KSMA_SKIN_H

#include "ksma_cdefs.h"

#ifdef __cplusplus
extern "C" {
#endif

/** \brief One bone: the three rows of a 3 x 4 matrix (x' = row[0] . (x, y, z, 1), ...). 48 bytes. */
typedef struct ksma_skin_bone {
    shz_vec4_t row[3];
} ksma_skin_bone_t;

#define KSMA_SKIN_ONE  32767u   /**< \brief q of a whole weight (w = 1). */
#define KSMA_SKIN_SOLO 32735u   /**< \brief The first q that takes the first bone alone: q x (1 / 32767) >= 0.999 from here up. */

/** \brief The first bone's index of a skin word. */
SHZ_FORCE_INLINE unsigned ksma_skin_a(uint32_t word, unsigned bone_count) SHZ_NOEXCEPT {
    const unsigned a = word & 0xffu;
    return a < bone_count ? a : 0u;
}

/** \brief The second bone's index of a skin word (the first's when it is out of range). */
SHZ_FORCE_INLINE unsigned ksma_skin_b(uint32_t word, unsigned bone_count) SHZ_NOEXCEPT {
    const unsigned b = (word >> 8) & 0xffu;
    return b < bone_count ? b : ksma_skin_a(word, bone_count);
}

/** \brief ksma_skin_blend2() in plain C on SH4ZAM's calls: the software back end, and the loop the SH-4 form is tested against.
    The first bone by shz_xmtrx_transform_point3, the second by three shz_vec4_dot, the blend by shz_vec3_scale and shz_vec3_add. */
SHZ_INLINE void ksma_skin_blend2_c(float *out, size_t out_stride, const void *in, size_t in_stride, size_t word_at,
                                   const ksma_skin_bone_t *SHZ_RESTRICT bones, unsigned bone_count, size_t count) SHZ_NOEXCEPT {
    unsigned loaded = 0xffffffffu;
    size_t k;

    for (k = 0; k < count; k++) {
        const uint8_t *rec = (const uint8_t *)in + k * in_stride;
        const float *s = (const float *)rec;
        const uint32_t word = *(const shz_alias_uint32_t *)(rec + word_at);
        const unsigned a = ksma_skin_a(word, bone_count), b = ksma_skin_b(word, bone_count), q = word >> 16;
        float *o = (float *)((uint8_t *)out + k * out_stride);
        shz_vec3_t p;

        if (a != loaded) {
            shz_xmtrx_load_rows_3x4(&bones[a].row[0], &bones[a].row[1], &bones[a].row[2]);
            loaded = a;
        }
        p = shz_xmtrx_transform_point3(shz_vec3_init(s[0], s[1], s[2]));
        if (q < KSMA_SKIN_SOLO && b != a) {
            const shz_vec4_t v = shz_vec4_init(s[0], s[1], s[2], 1.0f);
            const shz_vec4_t *r = bones[b].row;
            const shz_vec3_t pb = shz_vec3_init(shz_vec4_dot(r[0], v), shz_vec4_dot(r[1], v), shz_vec4_dot(r[2], v));
            const float w = (float)q * (1.0f / 32767.0f);
            p = shz_vec3_add(shz_vec3_scale(p, w), shz_vec3_scale(pb, 1.0f - w));
        }
        o[0] = p.x; o[1] = p.y; o[2] = p.z;
    }
}

#if KSMA_SH4
/* The SH-4 loop. One vertex a step, and the next vertex's loads issued while the step's FTRV runs, so its seven cycles are spent
   on work: the step for the vertex in bank X (fv4 or fv8) loads the next vertex into the other bank Y, and the two step copies
   alternate. The common path (one bone, the same first bone as the vertex before) is straight-line code; a new first bone (load
   XMTRX from its rows, behind FRCHG), a blended vertex and the last vertex branch out of line.
   Registers for the whole loop: r0 word_at (the skin word is read by mov.l @(r0, s)), r1 s (the next record's start), r2 in_stride - 8
   (s is advanced by two post-increments and this), r3 the end of the output position (three pre-decrement stores, then
   out_stride + 12 in r4), r5 the vertices left, r6 bones, r7 bone_count, r8 the first bone now in XMTRX (-1 at the start), r9 a,
   r10 b (the blend reuses it as scratch once b's rows are loaded), r11 scratch, r12 the current vertex's skin word, r13 33 << 16 (the weight test: q < 32735 exactly when the word plus this
   has its top bit clear, q being at most 32767). */
/* The next vertex into bank Y (its word into r12, its two indices into r9 and r10) while bank X's FTRV runs, then bank X out. The
   index work is integer work and pairs with the loads and stores, which take one slot a cycle. */
#define KSMA_SKIN_NEXT_(Y0, Y1, Y2, Y3, X0, X1, X2) \
    "mov.l   @(r0, r1), r12\n\t" \
    "fmov.s  @r1+, " Y0 "\n\t" \
    "fmov.s  @r1+, " Y1 "\n\t" \
    "mov     r12, r9\n\t" \
    "fmov.s  @r1, " Y2 "\n\t" \
    "extu.b  r9, r9\n\t" \
    "fldi1   " Y3 "\n\t" \
    "mov     r12, r10\n\t" \
    "fmov.s  " X2 ", @-r3\n\t" \
    "shlr8   r10\n\t" \
    "fmov.s  " X1 ", @-r3\n\t" \
    "extu.b  r10, r10\n\t" \
    "fmov.s  " X0 ", @-r3\n\t" \
    "add     r2, r1\n\t"
/* One step. Labels, the step's digit D first: D0 the step, D1 a new first bone (D2 back), D3 a weight under KSMA_SKIN_SOLO (a blend
   unless b is a; D9 back), D4 the last vertex, D5 a past the end (D6 back), D7 b past the end (D8 back). Every branch of the common
   vertex (one bone, the first bone already in XMTRX, both indices in range) falls through: a taken branch costs two cycles. A
   conditional branch reaches 256 bytes, and the assembler turns one out of reach round into a branch the common vertex takes, so the
   first step's out-of-line blocks sit just before it and the second's just after it: T is the direction from a step to its blocks,
   F the direction back. */
#define KSMA_SKIN_STEP_(D, T, FVX, X0, X1, X2, Y0, Y1, Y2, Y3) \
    D "0:\n\t" \
    "cmp/hs  r7, r9\n\t" \
    "bt      " D "5" T "\n" \
    D "6:\n\t" \
    "cmp/hs  r7, r10\n\t" \
    "bt      " D "7" T "\n" \
    D "8:\n\t" \
    "cmp/eq  r8, r9\n\t" \
    "bf      " D "1" T "\n" \
    D "2:\n\t" \
    "mov     r12, r11\n\t" \
    "add     r13, r11\n\t" \
    "cmp/pz  r11\n\t" \
    "bt      " D "3" T "\n" \
    D "9:\n\t" \
    "ftrv    xmtrx, " FVX "\n\t" \
    "dt      r5\n\t" \
    "bt      " D "4" T "\n\t" \
    KSMA_SKIN_NEXT_(Y0, Y1, Y2, Y3, X0, X1, X2)
/* The two indices past the end: a becomes 0, b becomes a. */
#define KSMA_SKIN_CLAMP_(D, F) \
    D "5:\n\t" \
    "bra     " D "6" F "\n\t" \
    "mov     #0, r9\n" \
    D "7:\n\t" \
    "bra     " D "8" F "\n\t" \
    "mov     r9, r10\n"
/* A new first bone: its rows into XMTRX (row i of the 3 x 4 is XMTRX's row i: XF i, XF 4 + i, XF 8 + i, XF 12 + i; the last row
   0 0 0 1), then back to the step. */
#define KSMA_SKIN_RELOAD_(D, F) \
    D "1:\n\t" \
    "mov     r9, r11\n\t" \
    "shll    r11\n\t" \
    "add     r9, r11\n\t" \
    "shll2   r11\n\t" \
    "shll2   r11\n\t" \
    "add     r6, r11\n\t" \
    "frchg\n\t" \
    "fmov.s  @r11+, fr0\n\t" \
    "fmov.s  @r11+, fr4\n\t" \
    "fmov.s  @r11+, fr8\n\t" \
    "fmov.s  @r11+, fr12\n\t" \
    "fmov.s  @r11+, fr1\n\t" \
    "fmov.s  @r11+, fr5\n\t" \
    "fmov.s  @r11+, fr9\n\t" \
    "fmov.s  @r11+, fr13\n\t" \
    "fmov.s  @r11+, fr2\n\t" \
    "fmov.s  @r11+, fr6\n\t" \
    "fmov.s  @r11+, fr10\n\t" \
    "fmov.s  @r11+, fr14\n\t" \
    "fldi0   fr3\n\t" \
    "fldi0   fr7\n\t" \
    "fldi0   fr11\n\t" \
    "fldi1   fr15\n\t" \
    "frchg\n\t" \
    "bra     " D "2" F "\n\t" \
    "mov     r9, r8\n"
/* A blended vertex: the second bone's three rows against (x, y, z, 1) by FIPR (fv12, fv0, fv12 in turn; the first two results parked
   in bank Y, which is free until the next vertex is loaded), then the first bone's FTRV, then x' = w A + (1 - w) B: fr1 = w =
   q x (1 / 32767) (the constant 0x38000100 is made in r11, with r10 as scratch), fr0 = 1 - w, one fmul and one fmac a component. Then the step's tail;
   NL is the next step's label with its direction, L the direction to the last-vertex block. A weight under KSMA_SKIN_SOLO with b
   equal to a goes back to the step's FTRV. */
#define KSMA_SKIN_BLEND_(D, F, L, NL, FVX, X0, X1, X2, Y0, Y1, Y2, Y3) \
    D "3:\n\t" \
    "cmp/eq  r9, r10\n\t" \
    "bt      " D "9" F "\n\t" \
    "mov     r10, r11\n\t" \
    "shll    r11\n\t" \
    "add     r10, r11\n\t" \
    "shll2   r11\n\t" \
    "shll2   r11\n\t" \
    "add     r6, r11\n\t" \
    "fmov.s  @r11+, fr12\n\t" \
    "fmov.s  @r11+, fr13\n\t" \
    "fmov.s  @r11+, fr14\n\t" \
    "fmov.s  @r11+, fr15\n\t" \
    "fipr    " FVX ", fv12\n\t" \
    "fmov.s  @r11+, fr0\n\t" \
    "fmov.s  @r11+, fr1\n\t" \
    "fmov.s  @r11+, fr2\n\t" \
    "fmov.s  @r11+, fr3\n\t" \
    "fipr    " FVX ", fv0\n\t" \
    "fmov    fr15, " Y0 "\n\t" \
    "fmov.s  @r11+, fr12\n\t" \
    "fmov.s  @r11+, fr13\n\t" \
    "fmov.s  @r11+, fr14\n\t" \
    "fmov.s  @r11+, fr15\n\t" \
    "fipr    " FVX ", fv12\n\t" \
    "fmov    fr3, " Y1 "\n\t" \
    "ftrv    xmtrx, " FVX "\n\t" \
    "mov     r12, r11\n\t" \
    "shlr16  r11\n\t" \
    "lds     r11, fpul\n\t" \
    "float   fpul, fr1\n\t" \
    "mov     #56, r11\n\t" \
    "shll16  r11\n\t" \
    "shll8   r11\n\t" \
    "mov     #1, r10\n\t" \
    "shll8   r10\n\t" \
    "add     r10, r11\n\t" \
    "lds     r11, fpul\n\t" \
    "fsts    fpul, fr2\n\t" \
    "fmul    fr2, fr1\n\t" \
    "fldi1   fr0\n\t" \
    "fsub    fr1, fr0\n\t" \
    "fmul    fr1, " X0 "\n\t" \
    "fmac    fr0, " Y0 ", " X0 "\n\t" \
    "fmul    fr1, " X1 "\n\t" \
    "fmac    fr0, " Y1 ", " X1 "\n\t" \
    "fmul    fr1, " X2 "\n\t" \
    "fmac    fr0, fr15, " X2 "\n\t" \
    "dt      r5\n\t" \
    "bt      " D "4" L "\n\t" \
    KSMA_SKIN_NEXT_(Y0, Y1, Y2, Y3, X0, X1, X2) \
    "bra     " NL "\n\t" \
    "add     r4, r3\n"
/* The last vertex: its three floats out, then the end. */
#define KSMA_SKIN_LAST_(D, X0, X1, X2) \
    D "4:\n\t" \
    "fmov.s  " X2 ", @-r3\n\t" \
    "fmov.s  " X1 ", @-r3\n\t" \
    "bra     99f\n\t" \
    "fmov.s  " X0 ", @-r3\n"

/** \brief ksma_skin_blend2() on the SH-4 (see the comment above the macros). count >= 1, bone_count >= 1. */
SHZ_INLINE void ksma_skin_blend2_sh4(float *out, size_t out_stride, const void *in, size_t in_stride, size_t word_at,
                                     const ksma_skin_bone_t *SHZ_RESTRICT bones, unsigned bone_count, size_t count) SHZ_NOEXCEPT {
    uint32_t blk[8];
    register uint32_t *p asm("r4") = blk;

    blk[0] = (uint32_t)(uintptr_t)in;
    blk[1] = (uint32_t)in_stride - 8u;
    blk[2] = (uint32_t)word_at;
    blk[3] = (uint32_t)(uintptr_t)out + 12u;
    blk[4] = (uint32_t)out_stride + 12u;
    blk[5] = (uint32_t)count;
    blk[6] = (uint32_t)(uintptr_t)bones;
    blk[7] = bone_count;
    asm volatile(
        "mov.l   @(0, r4), r1\n\t"
        "mov.l   @(4, r4), r2\n\t"
        "mov.l   @(8, r4), r0\n\t"
        "mov.l   @(12, r4), r3\n\t"
        "mov.l   @(20, r4), r5\n\t"
        "mov.l   @(24, r4), r6\n\t"
        "mov.l   @(28, r4), r7\n\t"
        "mov.l   @(16, r4), r4\n\t"
        "mov     #-1, r8\n\t"
        "mov     #33, r13\n\t"
        "shll16  r13\n\t"
        "mov.l   @(r0, r1), r12\n\t"
        "fmov.s  @r1+, fr4\n\t"
        "fmov.s  @r1+, fr5\n\t"
        "fmov.s  @r1, fr6\n\t"
        "fldi1   fr7\n\t"
        "mov     r12, r9\n\t"
        "extu.b  r9, r9\n\t"
        "mov     r12, r10\n\t"
        "shlr8   r10\n\t"
        "extu.b  r10, r10\n\t"
        "bra     10f\n\t"
        "add     r2, r1\n"
        KSMA_SKIN_RELOAD_("1", "f")
        KSMA_SKIN_CLAMP_("1", "f")
        KSMA_SKIN_LAST_("1", "fr4", "fr5", "fr6")
        KSMA_SKIN_BLEND_("1", "f", "b", "20f", "fv4", "fr4", "fr5", "fr6", "fr8", "fr9", "fr10", "fr11")
        KSMA_SKIN_STEP_("1", "b", "fv4", "fr4", "fr5", "fr6", "fr8", "fr9", "fr10", "fr11")
        "add     r4, r3\n"
        KSMA_SKIN_STEP_("2", "f", "fv8", "fr8", "fr9", "fr10", "fr4", "fr5", "fr6", "fr7")
        "bra     10b\n\t"
        "add     r4, r3\n"
        KSMA_SKIN_BLEND_("2", "b", "f", "10b", "fv8", "fr8", "fr9", "fr10", "fr4", "fr5", "fr6", "fr7")
        KSMA_SKIN_LAST_("2", "fr8", "fr9", "fr10")
        KSMA_SKIN_CLAMP_("2", "b")
        KSMA_SKIN_RELOAD_("2", "b")
    "99:\n"
        : "+r" (p)
        :
        : "r0", "r1", "r2", "r3", "r5", "r6", "r7", "r8", "r9", "r10", "r11", "r12", "r13", "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6",
          "fr7", "fr8", "fr9", "fr10", "fr11", "fr12", "fr13", "fr14", "fr15", "fpul", "t", "memory");
}

#undef KSMA_SKIN_CLAMP_
#undef KSMA_SKIN_NEXT_
#undef KSMA_SKIN_STEP_
#undef KSMA_SKIN_RELOAD_
#undef KSMA_SKIN_BLEND_
#undef KSMA_SKIN_LAST_
#endif

/** \brief Skin count vertices by two bones each (see the file comment for the records and the arithmetic).
    out: positions at out + k out_stride; out and out_stride multiples of 4, out_stride at least 12; only the 12 bytes of a
    position are written. in: records at in + k in_stride; in and in_stride multiples of 4, in_stride at least 12; the skin word at
    byte word_at, a multiple of 4 with word_at + 4 at most in_stride; q above 32767 is out of contract. bones: bone_count bones on
    a multiple of 4 on the SH-4 (on the type's alignment elsewhere), bone_count at least 1. in and out must not overlap.
    FPSCR: PR = 0, SZ = 0, FR = 0 (GCC's -m4-single state), not changed. XMTRX: count 0 leaves it; otherwise it holds the last
    vertex's first bone, after the index rule.
    Error bound: one bone (PA + |RA|) x 2^-21; blended (w (PA + |RA|) + (1 - w) (PB + |RB|)) x 2^-20 + |x'| x 2^-22; cut at 0.999
    (q >= KSMA_SKIN_SOLO, b != a) (PA + |RA|) x 2^-21 + (1 - w) |RB - RA| against the exact blend.
    Bit-identical to ksma_skin_blend2_c: a vertex on one bone YES, a blended vertex NO (FIPR against fmul and fmac).
    Cycles E a vertex, the model of the SH-4 pipeline at -O2 (C form -> SH-4 loop): one bone 36.9 -> 17.0, blended 87.9 -> 66.5,
    every third vertex blended 53.7 -> 33.3, a new first bone every vertex 66.0 -> 39.5. Not timed on a console. */
/* kosmos:node
   id: ksma.skin.blend2
   title: Two-bone skin batch
   call: ksma_skin_blend2
   stage: step
   arg: out runtime
   arg: out_stride int "Out stride" default=12
   arg: in runtime
   arg: in_stride int "In stride" default=16
   arg: word_at int "Skin word offset" default=12
   arg: bones runtime
   arg: bone_count int "Bone count" default=1
   arg: count int "Vertex count" default=0
*/
SHZ_INLINE void ksma_skin_blend2(float *out, size_t out_stride, const void *in, size_t in_stride, size_t word_at,
                                 const ksma_skin_bone_t *SHZ_RESTRICT bones, unsigned bone_count, size_t count) SHZ_NOEXCEPT {
    KSMA_ASSERT_ALIGNED(out, 4);
    KSMA_ASSERT_ALIGNED(in, 4);
#if KSMA_SH4
    KSMA_ASSERT_ALIGNED(bones, 4);
#else
    KSMA_ASSERT_ALIGNED(bones, __alignof__(ksma_skin_bone_t));
#endif
    assert(bone_count >= 1u);
#if KSMA_SH4 && !defined(NDEBUG)
    {
        uint32_t fpscr;
        __asm__ __volatile__("sts     fpscr, %0" : "=r" (fpscr));
        assert((fpscr & 0x380000u) == 0u);   /* PR, SZ, FR */
    }
#endif
#if KSMA_SH4
    if (count) {
        ksma_skin_blend2_sh4(out, out_stride, in, in_stride, word_at, bones, bone_count, count);
        return;
    }
#endif
    ksma_skin_blend2_c(out, out_stride, in, in_stride, word_at, bones, bone_count, count);
}

#ifdef __cplusplus
}
#endif

#endif /* KSMA_SKIN_H */
