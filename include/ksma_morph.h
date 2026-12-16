/* KOSMOS Maths: move the listed vertices of a mesh by a weight times their deltas

   ksma_morph.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM
*/

/** \file    ksma_morph.h
    \brief   ksma_morph_c and ksma_morph: a sparse morph. Each listed vertex is moved from its
             base position by a weight times its delta, and the rest of the vertices are left
             alone.

    THE OPERATION. For k = 0 .. count-1, with v = idx[k]:
        out[v].xyz = base[v].xyz + w * delta[k].xyz
    The first three floats of each vertex record are the position. Vertex v is found at byte
    offset v * vtx_stride from the start of out and base. Delta k is found at byte offset
    k * delta_stride from the start of delta, so the deltas are packed in the order of idx.
    Vertices that are not listed are not touched. Their positions in out are whatever they
    were before the call.

    The inner step is one FMAC per component, shz_fmaf (w, delta, base), which the SH-4 compiles
    to FMAC. The routine prefetches the record of the next listed vertex, so the cache line is
    in place when the loop reaches it.

    WHEN TO USE WHICH. ksma_morph_c is the plain reference: the same arithmetic with no prefetch.
    ksma_morph is the routine to call. Both give the same bytes on the same input.

    CALL ORDER. Set out and base to the same buffer to morph in place, or to two buffers. Do not
    give a vertex index twice in idx: a second write would read the first one's result. Every
    index must be below the number of vertices in the buffers. The caller makes count and the
    indices match the delta buffer.

    ALIGNMENT. out, base, delta and idx each on 4 bytes. vtx_stride and delta_stride are
    multiples of 4 bytes, and each stride is at least 12 bytes (three floats), so every vertex
    position is a whole float. A mesh whose records are 32 bytes (ksma_mesh_vtx_t) has
    vtx_stride 32. The alignment is checked with assert on the SH-4 and on the host.

    ERROR BOUND. Each component is base + w * delta with two roundings (the product, then the
    sum), or one when the compiler fuses them. Against the sum worked in double, the error is
    within 2^-22 times (|base| + |w * delta|). Bit-identical: ksma_morph equals ksma_morph_c bit
    for bit, since both run the same expression. Neither equals a double calculation bit for
    bit.

    CYCLES. Not timed. The loop is a load, a load, an FMAC and a store for each component, so it
    is bound by the load and store slots, and the prefetch only helps when the records are not
    in the cache. The cycle count of the sparse row against the dense row is the thing to measure
    on the console (the bench row for this header), and it is not measured in this file.

    Version: v0.10
    The effect: the few vertices a pose or a blend shape changes are moved, and the rest of the
      mesh keeps its positions.
    Use it for: blend shapes and facial poses where only a small set of vertices moves each
      frame.
*/

#ifndef KSMA_MORPH_H
#define KSMA_MORPH_H

#include <assert.h>
#include <stdint.h>
#include <sh4zam/shz_sh4zam.h>

#include "ksma_cdefs.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KSMA_MORPH_COMPONENTS  3u   /**< \brief Floats moved for each vertex: x, y, z. */
#define KSMA_MORPH_XYZ_BYTES   12u  /**< \brief Bytes of one vertex position. */

/** \brief Move one vertex: o.xyz = b.xyz + w * d.xyz, one FMAC each component. The three
    pointers are float[3] positions; o may equal b. */
SHZ_FORCE_INLINE void ksma_morph_xyz_(float *o, const float *b, const float *d, float w)
    SHZ_NOEXCEPT {
    o[0] = shz_fmaf(w, d[0], b[0]);
    o[1] = shz_fmaf(w, d[1], b[1]);
    o[2] = shz_fmaf(w, d[2], b[2]);
}

/** \brief Plain C reference. For k = 0 .. count-1: vertex idx[k] of out gets base's position
    of that vertex plus w times delta k. out, base and delta are byte buffers; the strides are
    in bytes. No prefetch. Overwrites only the positions of the listed vertices. */
SHZ_INLINE void ksma_morph_c(void *out, const void *base, const void *delta,
                             const uint32_t *idx, uint32_t count, float w,
                             uint32_t vtx_stride, uint32_t delta_stride) SHZ_NOEXCEPT {
    uint32_t k;

    for (k = 0u; k < count; k++) {
        const uint32_t v = idx[k];
        float *o = (float *)((uint8_t *)out + v * vtx_stride);
        const float *b = (const float *)((const uint8_t *)base + v * vtx_stride);
        const float *d = (const float *)((const uint8_t *)delta + k * delta_stride);

        ksma_morph_xyz_(o, b, d, w);
    }
}

/** \brief The sparse morph, as ksma_morph_c with the record of the next listed vertex
    prefetched into the cache (SHZ_PREFETCH) while the current one is worked on.
    Alignment: out, base, delta and idx on 4 bytes; both strides multiples of 4 and at least
    12 (asserted). Overwrites only the listed positions of out. Bit-identical to ksma_morph_c. */
SHZ_INLINE void ksma_morph(void *out, const void *base, const void *delta, const uint32_t *idx,
                           uint32_t count, float w, uint32_t vtx_stride, uint32_t delta_stride)
    SHZ_NOEXCEPT {
    uint32_t k;

    KSMA_ASSERT_ALIGNED(out, 4);
    KSMA_ASSERT_ALIGNED(base, 4);
    KSMA_ASSERT_ALIGNED(delta, 4);
    KSMA_ASSERT_ALIGNED(idx, 4);
    assert((vtx_stride & 3u) == 0u && vtx_stride >= KSMA_MORPH_XYZ_BYTES);
    assert((delta_stride & 3u) == 0u && delta_stride >= KSMA_MORPH_XYZ_BYTES);
    for (k = 0u; k < count; k++) {
        const uint32_t v = idx[k];
        float *o = (float *)((uint8_t *)out + v * vtx_stride);
        const float *b = (const float *)((const uint8_t *)base + v * vtx_stride);
        const float *d = (const float *)((const uint8_t *)delta + k * delta_stride);

        if (k + 1u < count) {
            const uint32_t next = idx[k + 1u];

            SHZ_PREFETCH((const uint8_t *)base + next * vtx_stride);
            SHZ_PREFETCH((uint8_t *)out + next * vtx_stride);
        }
        ksma_morph_xyz_(o, b, d, w);
    }
}

#ifdef __cplusplus
}
#endif

#endif /* KSMA_MORPH_H */
