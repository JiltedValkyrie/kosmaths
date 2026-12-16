/* KOSMOS Maths: a seam blend, positions and normals skinned by two bones

   ksma_seam.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM
*/

/** \file    ksma_seam.h
    \brief   Skin a stream of vertices by two bones each, positions and normals together. The
             position is ksma_skin_blend2's; the normal is turned by the same two bones and
             blended by the same weight, and its translation part is left out.

    A vertex sits on a seam when two bones share it: a bent elbow or a knee, where part of the
    skin follows one bone and part follows the next. Its position is the weighted sum of its two
    images, and its normal has to turn the same way, or the lighting along the seam is wrong. The
    vertex record and the skin word are the same as ksma_skin.h's: see that file for the layout
    of the record, the bone index rules and the weight cut.

    The vertex in: a record at in + k in_stride. in and in_stride are multiples of 4, in_stride at
    least 12. The floats x, y, z at bytes 0..11, and the skin word at byte word_at (a multiple of
    4, word_at + 4 at most in_stride). The skin word is bits 0..7 a (the first bone), bits 8..15 b
    (the second bone), bits 16..31 q (the first bone's weight in 1 / 32767). An index at or past
    bone_count is read as 0 for a, and as a for b. bone_count is at least 1.

    The normal in: nrm_in + 4 k, four floats (nx, ny, nz, 0) for each vertex, on 8 bytes. Its
    fourth float is not read. A normal is not renormalised.

    The position out: three floats (x', y', z') for each vertex, packed: out_pos + 3 k. Only
    these 12 bytes of each vertex are written. out_pos on a multiple of 4.

    The normal out: four floats (nx', ny', nz', 0) for each vertex, packed: out_nrm + 4 k, on 8
    bytes. The fourth float is written as 0, so the record can go to ksma_mesh_send_lit2 as it
    is. It is written for every vertex.

    The position, as ksma_skin_blend2 (see ksma_skin.h for the arithmetic):
        q >= KSMA_SKIN_SOLO or b == a:   x' = A (x, y, z, 1)
        otherwise:                       x' = w A (x, y, z, 1) + (1 - w) B (x, y, z, 1)
                                         with w = q / 32767

    The normal, with the same w and the same cut. Only the 3 x 3 part of each bone is used: the
    fourth column of its rows is the translation, and a direction has no translation:
        q >= KSMA_SKIN_SOLO or b == a:   n' = A3 n
        otherwise:                       n' = w (A3 n) + (1 - w) (B3 n)
    A normal that comes out short or long is left that way. The blend does not renormalise, so
    the caller normalises where its lighting needs unit length.

    XMTRX: OVERWRITTEN when count is at least 1, as ksma_skin_blend2 does: it holds the matrix
    of the last vertex's first bone after the index rule. count 0 leaves XMTRX as it was.

    FPSCR: not changed. The routine is compiled C, so it keeps the mode GCC's -m4-single code
    runs in (PR = 0, SZ = 0, FR = 0).

    Inputs: the bones are finite. A finite w in [0, 1] is all the weight math needs; q above
    32767 is out of contract, as it is for ksma_skin_blend2. A NaN or infinite normal or
    position gives the same NaN or infinite in the output.

    Alignment: in on 4, in_stride on 4, nrm_in on 8, out_pos on 4, out_nrm on 8, bones on 4 on
    the SH-4 (on the type's alignment elsewhere). A debug build asserts it.

    Error bound, against the exact value worked in double with the same float w: for each
    component, (w SA + (1 - w) SB) x 2^-20 for the position, where SA and SB are the sums of
    the absolute values of the terms of A and B on that component; for the normal the same with
    the 3 x 3 terms only. With one bone or the cut, the blend term is A alone.

    Bit-identical to the plain loop (ksma_seam_blend_c, which is the loop written with SH4ZAM's
    calls): NO for a blended vertex, because a blend is a fused sum on the compiler's terms, not
    a single FIPR. YES for a vertex on one bone, where the position is the same FTRV of the same
    rows, and the normal is the same three dot products of the same rows.

    Cycles: not timed. This is compiled C, and no SH-4 kernel exists for it yet.

    Version: v0.10
    The effect: nothing on screen by itself. A skinned figure with a bent joint keeps its
    normals turned with its skin along the seam, so the light on the joint follows the bend.
    Use it for: skinned meshes with up to two bones a vertex, where the lit normals must follow
    the same two bones as the positions, sent by ksma_mesh_send_lit2.
*/

#ifndef KSMA_SEAM_H
#define KSMA_SEAM_H

#include "ksma_cdefs.h"
#include "ksma_skin.h"

#ifdef __cplusplus
extern "C" {
#endif

/** \brief The 3 x 3 part of a bone applied to a direction: row i . n, for the three rows. The
    translation column is not read. */
SHZ_FORCE_INLINE shz_vec3_t ksma_seam_turn_(const ksma_skin_bone_t *bone, shz_vec3_t n)
    SHZ_NOEXCEPT {
    const shz_vec3_t r0 = shz_vec3_init(bone->row[0].x, bone->row[0].y, bone->row[0].z);
    const shz_vec3_t r1 = shz_vec3_init(bone->row[1].x, bone->row[1].y, bone->row[1].z);
    const shz_vec3_t r2 = shz_vec3_init(bone->row[2].x, bone->row[2].y, bone->row[2].z);

    return shz_vec3_init(shz_vec3_dot(r0, n), shz_vec3_dot(r1, n), shz_vec3_dot(r2, n));
}

/** \brief ksma_seam_blend() in plain C on SH4ZAM's calls: the software back end, and the
    reference the tests compare against. The position as ksma_skin_blend2_c, the normal by
    ksma_seam_turn_ and shz_vec3_scale / shz_vec3_add. Overwrites XMTRX when count is at least 1. */
SHZ_INLINE void ksma_seam_blend_c(float *out_pos, float *out_nrm, const void *in, size_t in_stride,
                                  size_t word_at, const float *nrm_in,
                                  const ksma_skin_bone_t *SHZ_RESTRICT bones, unsigned bone_count,
                                  size_t count) SHZ_NOEXCEPT {
    unsigned loaded = 0xffffffffu;
    size_t k;

    for (k = 0; k < count; k++) {
        const uint8_t *rec = (const uint8_t *)in + k * in_stride;
        const float *s = (const float *)rec;
        const uint32_t word = *(const shz_alias_uint32_t *)(rec + word_at);
        const unsigned a = ksma_skin_a(word, bone_count);
        const unsigned b = ksma_skin_b(word, bone_count);
        const uint32_t q = word >> 16;
        const float *n = nrm_in + 4 * k;
        float *op = out_pos + 3 * k;
        float *on = out_nrm + 4 * k;
        const shz_vec3_t dir = shz_vec3_init(n[0], n[1], n[2]);
        shz_vec3_t p;
        shz_vec3_t nout;

        if (a != loaded) {
            shz_xmtrx_load_rows_3x4(&bones[a].row[0], &bones[a].row[1], &bones[a].row[2]);
            loaded = a;
        }
        p = shz_xmtrx_transform_point3(shz_vec3_init(s[0], s[1], s[2]));
        nout = ksma_seam_turn_(&bones[a], dir);
        if (q < KSMA_SKIN_SOLO && b != a) {
            const shz_vec4_t v = shz_vec4_init(s[0], s[1], s[2], 1.0f);
            const shz_vec4_t *r = bones[b].row;
            const shz_vec3_t pb = shz_vec3_init(shz_vec4_dot(r[0], v), shz_vec4_dot(r[1], v),
                                                shz_vec4_dot(r[2], v));
            const shz_vec3_t nb = ksma_seam_turn_(&bones[b], dir);
            const float w = (float)q * (1.0f / 32767.0f);

            p = shz_vec3_add(shz_vec3_scale(p, w), shz_vec3_scale(pb, 1.0f - w));
            nout = shz_vec3_add(shz_vec3_scale(nout, w), shz_vec3_scale(nb, 1.0f - w));
        }
        op[0] = p.x;
        op[1] = p.y;
        op[2] = p.z;
        on[0] = nout.x;
        on[1] = nout.y;
        on[2] = nout.z;
        on[3] = 0.0f;
    }
}

/** \brief Skin count vertices by two bones each, positions and normals (see the file comment
    for the records, the arithmetic and the alignment). out_pos: 3 floats a vertex; out_nrm: 4
    floats a vertex, on 8 bytes; in and in_stride as ksma_skin_blend2; nrm_in: 4 floats a
    vertex, on 8 bytes; bones: bone_count bones, bone_count at least 1. The output and the
    input must not overlap. Overwrites XMTRX when count is at least 1 (see the file comment). */
SHZ_INLINE void ksma_seam_blend(float *out_pos, float *out_nrm, const void *in, size_t in_stride,
                                size_t word_at, const float *nrm_in,
                                const ksma_skin_bone_t *SHZ_RESTRICT bones, unsigned bone_count,
                                size_t count) SHZ_NOEXCEPT {
    KSMA_ASSERT_ALIGNED(out_pos, 4);
    KSMA_ASSERT_ALIGNED(out_nrm, 8);
    KSMA_ASSERT_ALIGNED(in, 4);
    KSMA_ASSERT_ALIGNED(nrm_in, 8);
#if KSMA_SH4
    KSMA_ASSERT_ALIGNED(bones, 4);
#else
    KSMA_ASSERT_ALIGNED(bones, __alignof__(ksma_skin_bone_t));
#endif
    assert(bone_count >= 1u);
    ksma_seam_blend_c(out_pos, out_nrm, in, in_stride, word_at, nrm_in, bones, bone_count, count);
}

#ifdef __cplusplus
}
#endif

#endif /* KSMA_SEAM_H */
