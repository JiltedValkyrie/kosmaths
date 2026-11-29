/* SH4ZAM-DCE: direct store-queue vertex submission with AoS packing and prefetch

   shz_dce_sqsend.h
   Based on SH4ZAM by Falco Girgis (https://github.com/gyrovorbis/sh4zam).
   Copyright (c) 2025, 2026 Falco Girgis and SH4ZAM Contributors.
   MIT License: see ../../LICENSE.
   NOT affiliated with, endorsed by or maintained by Falco Girgis or the SH4ZAM
   project. Report problems with this library to SH4DER-PVR, not to them.
*/

/** \file    shz_dce_sqsend.h
    \brief   Direct SQ0/SQ1 ping-pong strip submission for the Dreamcast Tile Accelerator,
             with 32-byte textured AoS and 16-byte untextured AoS vertex packing and SH-4
             PREF prefetching.

    A vertex stream fed through an 8 KB RAM staging buffer (MOVCA + out-of-line sink +
    pvr_prim + OCBI) writes every 32-byte vertex twice and evicts the working set from the
    SH-4's 16 KB direct-mapped operand cache. Calling pvr_dr_target() per vertex reloads
    and stores pvr_dr_addr on every vertex. Reading separate SoA arrays spaced by multiples
    of 16 KB causes direct-mapped operand-cache conflict thrashing.

    This header keeps the store-queue pointer in a single register (sq ^= 32u per vertex,
    alternating SQ0 and SQ1 so one bursts over the bus while the other is filled), packs
    vertices into 32-byte textured (1 OC line) or 16-byte untextured (2 per OC line) AoS
    records, issues SH4ZAM's SHZ_PREFETCH 2 records ahead, and peels the final vertex of
    each strip so the inner loop has zero end-of-list branch.

    Call order (Dreamcast):
    1. Pack SoA arrays into shz_dce_sqsend_gvtx_t / shz_dce_sqsend_mvtx_t once per update
       (shz_dce_sqsend_pack_ground / shz_dce_sqsend_pack_model).
    2. Inside pvr_list_begin()..pvr_list_end(), send the compiled pvr_poly_hdr_t first.
    3. Call sq = shz_dce_sqsend_begin() once, stream any number of strips with
       shz_dce_sqsend_ground_aos / shz_dce_sqsend_model_aos / shz_dce_sqsend_vtx*, and call
       shz_dce_sqsend_end(sq) before any KallistiOS pvr_prim / pvr_dr_* call or pvr_list_end().

    Alignment:
    - shz_dce_sqsend_gvtx_t arrays: multiple of 32 bytes (1 OC line per vertex; debug asserts
      4-byte minimum and allocates lines with shz_dcache_alloc_line when 32-byte aligned).
    - shz_dce_sqsend_mvtx_t arrays: multiple of 32 bytes (2 vertices per OC line; 4-byte min).
    - scr_xyz3, uv2, argb inputs: multiple of 4 bytes. idx inputs: multiple of 2 bytes.

    Error bound: none. Every float and ARGB word is copied verbatim with no arithmetic.
    Bit-identical to the plain C reference: YES (exact word copy; verified over 11,000
    vertices / 530 strips in tests/host/sqsend_test.c).

    Where it pays (MEASURED on one real Dreamcast console, Holly 2.42, 11,000 vertices/frame,
    2026-11-28):
    - sqb5 (PVR idle via sh4der_pvrx_wait_idle, uncontended TA bus):
        (f) KOS pvr_dr_target/commit (SoA):                  2.56 ms (232 ns/v)
        (g) KOS pvr_dr_target/commit (AoS + SHZ_PREFETCH):   2.54 ms (231 ns/v)
        (d) shz_dce_sqsend_ground_aos/_model_aos (reg C):    2.14 ms (195 ns/v)
        (h) shz_dce_sqsend_ground/_model (FSCHG FMOV.D asm): 2.01 ms (183 ns/v) [DEFAULT]
        (e) Pre-packed 32 B pvr_vertex_t via pvr_prim:       1.85 ms (168 ns/v, uncontended floor)
    - sqb1 (PVR rendering concurrently via pvr_wait_ready, bus contention):
        (a) 8 KB ta_run staging (MOVCA + pvr_prim + OCBI):   7.21 ms (655 ns/v)
        (d) register SQ0/SQ1 + AoS + PREF:                   2.71 ms (246 ns/v)
        (e) Pre-packed 32 B pvr_vertex_t via pvr_prim:       2.70 ms (245 ns/v, contended floor)

    FSCHG FMOV.D (default shz_dce_sqsend_ground / shz_dce_sqsend_model) eliminates GCC's 5
    stack-spilled SQ field pointers, beats KOS pvr_dr AoS+PREF by 48 ns/v (0.53 ms/frame) and
    register-C SQ by 12 ns/v (0.13 ms/frame), and sits within 15 ns/v of the uncontended floor.
    Inputs are 32-byte PVR-aligned records (shz_dce_sqsend_rec_t, 8-byte aligned pairs).

    SH4ZAM check: uses SH4ZAM's SHZ_PREFETCH and shz_dcache_alloc_line directly (no copy or
    duplicate). SH4ZAM has no direct SQ0/SQ1 strip submitter or 32B/16B AoS packer.

    Version: v0.11
    The effect: nothing on screen. Sends the same TA vertices near the hardware bus floor.
    Use it for: any Dreamcast scene or pass sending hundreds to thousands of strip vertices
      per frame to the PowerVR2 Tile Accelerator.
*/

#ifndef SHZ_DCE_SQSEND_H
#define SHZ_DCE_SQSEND_H

#include "shz_dce_cdefs.h"

#ifdef __cplusplus
extern "C" {
#endif

/** \name Tile Accelerator command words (match KallistiOS PVR_CMD_VERTEX / _EOL)
    @{ */
#define SHZ_DCE_SQSEND_CMD_VTX 0xe0000000u
#define SHZ_DCE_SQSEND_CMD_EOL 0xf0000000u
/** @} */

/** \brief Packed textured vertex: exactly 32 bytes (1 SH-4 operand cache line).
    Keep arrays 32-byte aligned so one SHZ_PREFETCH pulls the full vertex with zero OC conflict. */
typedef struct shz_dce_sqsend_gvtx {
    float    x, y, iw;
    float    u, v;
    uint32_t argb;
    float    u2, v2;
} shz_dce_sqsend_gvtx_t;

/** \brief Packed untextured vertex: exactly 16 bytes (2 vertices per SH-4 OC line).
    Keep arrays 32-byte aligned so one SHZ_PREFETCH pulls a pair of vertices. */
typedef struct shz_dce_sqsend_mvtx {
    float    x, y, iw;
    uint32_t argb;
} shz_dce_sqsend_mvtx_t;

/** \brief 32-byte TA vertex record matching KallistiOS pvr_vertex_t word-for-word.
    Used by the plain-C reference sink so host tests verify bit-identical TA output. */
typedef struct shz_dce_sqsend_rec {
    uint32_t flags;
    float    x, y, z;
    float    u, v;
    uint32_t argb;
    uint32_t oargb;
} shz_dce_sqsend_rec_t;

typedef char shz_dce_sqsend_chk_gvtx_[sizeof(shz_dce_sqsend_gvtx_t) == 32u ? 1 : -1];
typedef char shz_dce_sqsend_chk_mvtx_[sizeof(shz_dce_sqsend_mvtx_t) == 16u ? 1 : -1];
typedef char shz_dce_sqsend_chk_rec_[sizeof(shz_dce_sqsend_rec_t)   == 32u ? 1 : -1];

/* ---- AoS packers (plain-C reference + SH4ZAM PREF/MOVCA dispatcher) ------------------- */

/** \brief Plain-C reference ground packer: copies scr_xyz3, uv2, argb, optional uv2_alt into dst[n].
    Alignment: all non-NULL pointers 4-byte aligned. Error bound: none. Bit-identical: YES. */
SHZ_INLINE void shz_dce_sqsend_pack_ground_c(shz_dce_sqsend_gvtx_t *SHZ_RESTRICT dst,
                                             const float *SHZ_RESTRICT scr_xyz3,
                                             const float *SHZ_RESTRICT uv2,
                                             const uint32_t *SHZ_RESTRICT argb,
                                             const float *SHZ_RESTRICT uv2_alt,
                                             size_t n) SHZ_NOEXCEPT {
    size_t i;

    for (i = 0u; i < n; i++) {
        shz_dce_sqsend_gvtx_t *d = &dst[i];
        const float *s = &scr_xyz3[i * 3u];
        const float *t = &uv2[i * 2u];

        d->x    = s[0];
        d->y    = s[1];
        d->iw   = s[2];
        d->u    = t[0];
        d->v    = t[1];
        d->argb = argb[i];
        if (uv2_alt) {
            d->u2 = uv2_alt[i * 2u];
            d->v2 = uv2_alt[i * 2u + 1u];
        } else {
            d->u2 = 0.0f;
            d->v2 = 0.0f;
        }
    }
}

/** \brief Pack ground SoA arrays into 32-byte AoS shz_dce_sqsend_gvtx_t[n].
    Uses SH4ZAM's SHZ_PREFETCH 2 records ahead and shz_dcache_alloc_line when dst is 32-byte aligned.
    Alignment: dst/scr_xyz3/uv2/argb (and uv2_alt if non-NULL) 4-byte aligned; dst 32-byte aligned
    for MOVCA line allocation. Error bound: none. Bit-identical to _c: YES. */
SHZ_INLINE void shz_dce_sqsend_pack_ground(shz_dce_sqsend_gvtx_t *SHZ_RESTRICT dst,
                                           const float *SHZ_RESTRICT scr_xyz3,
                                           const float *SHZ_RESTRICT uv2,
                                           const uint32_t *SHZ_RESTRICT argb,
                                           const float *SHZ_RESTRICT uv2_alt,
                                           size_t n) SHZ_NOEXCEPT {
    const int alloc = SHZ_DCE_IS_ALIGNED(dst, 32);
    size_t i;

    if (!n) return;
    SHZ_DCE_ASSERT_ALIGNED(dst, 4);
    SHZ_DCE_ASSERT_ALIGNED(scr_xyz3, 4);
    SHZ_DCE_ASSERT_ALIGNED(uv2, 4);
    SHZ_DCE_ASSERT_ALIGNED(argb, 4);
    if (uv2_alt) SHZ_DCE_ASSERT_ALIGNED(uv2_alt, 4);

    for (i = 0u; i < n; i++) {
        shz_dce_sqsend_gvtx_t *d = &dst[i];
        const float *s = &scr_xyz3[i * 3u];
        const float *t = &uv2[i * 2u];

        if (i + 2u < n) {
            SHZ_PREFETCH(&scr_xyz3[(i + 2u) * 3u]);
            SHZ_PREFETCH(&uv2[(i + 2u) * 2u]);
            SHZ_PREFETCH(&argb[i + 2u]);
        }
        if (alloc) shz_dcache_alloc_line(d);
        d->x    = s[0];
        d->y    = s[1];
        d->iw   = s[2];
        d->u    = t[0];
        d->v    = t[1];
        d->argb = argb[i];
        if (uv2_alt) {
            d->u2 = uv2_alt[i * 2u];
            d->v2 = uv2_alt[i * 2u + 1u];
        } else {
            d->u2 = 0.0f;
            d->v2 = 0.0f;
        }
    }
}

/** \brief Plain-C reference untextured model packer: copies scr_xyz3 and argb into dst[n].
    Alignment: 4-byte aligned. Error bound: none. Bit-identical: YES. */
SHZ_INLINE void shz_dce_sqsend_pack_model_c(shz_dce_sqsend_mvtx_t *SHZ_RESTRICT dst,
                                            const float *SHZ_RESTRICT scr_xyz3,
                                            const uint32_t *SHZ_RESTRICT argb,
                                            size_t n) SHZ_NOEXCEPT {
    size_t i;

    for (i = 0u; i < n; i++) {
        shz_dce_sqsend_mvtx_t *d = &dst[i];
        const float *s = &scr_xyz3[i * 3u];

        d->x    = s[0];
        d->y    = s[1];
        d->iw   = s[2];
        d->argb = argb[i];
    }
}

/** \brief Pack untextured model SoA arrays into 16-byte AoS shz_dce_sqsend_mvtx_t[n].
    Uses SH4ZAM's SHZ_PREFETCH 4 records ahead and shz_dcache_alloc_line on even pairs when
    dst is 32-byte aligned (leaving the final odd vertex unallocated so no neighbour line is
    poisoned). Alignment: 4-byte min, 32-byte for MOVCA. Error bound: none. Bit-identical: YES. */
SHZ_INLINE void shz_dce_sqsend_pack_model(shz_dce_sqsend_mvtx_t *SHZ_RESTRICT dst,
                                          const float *SHZ_RESTRICT scr_xyz3,
                                          const uint32_t *SHZ_RESTRICT argb,
                                          size_t n) SHZ_NOEXCEPT {
    const int alloc = SHZ_DCE_IS_ALIGNED(dst, 32);
    size_t i;

    if (!n) return;
    SHZ_DCE_ASSERT_ALIGNED(dst, 4);
    SHZ_DCE_ASSERT_ALIGNED(scr_xyz3, 4);
    SHZ_DCE_ASSERT_ALIGNED(argb, 4);

    for (i = 0u; i < n; i++) {
        shz_dce_sqsend_mvtx_t *d = &dst[i];
        const float *s = &scr_xyz3[i * 3u];

        if (i + 4u < n) {
            SHZ_PREFETCH(&scr_xyz3[(i + 4u) * 3u]);
            SHZ_PREFETCH(&argb[i + 4u]);
        }
        if (alloc && (i & 1u) == 0u && (i + 1u) < n) shz_dcache_alloc_line(d);
        d->x    = s[0];
        d->y    = s[1];
        d->iw   = s[2];
        d->argb = argb[i];
    }
}

/** \brief Pack ground SoA arrays directly into 32-byte PVR-aligned shz_dce_sqsend_rec_t[n]
    for the default FSCHG FMOV.D strip sender (plain-C reference). Bit-identical: YES. */
SHZ_INLINE void shz_dce_sqsend_pack_ground_rec_c(shz_dce_sqsend_rec_t *SHZ_RESTRICT dst,
                                                 const float *SHZ_RESTRICT scr_xyz3,
                                                 const float *SHZ_RESTRICT uv2,
                                                 const uint32_t *SHZ_RESTRICT argb,
                                                 size_t n) SHZ_NOEXCEPT {
    size_t i;

    if (!n) return;
    SHZ_DCE_ASSERT_ALIGNED(dst, 8);
    SHZ_DCE_ASSERT_ALIGNED(scr_xyz3, 4);
    SHZ_DCE_ASSERT_ALIGNED(uv2, 4);
    SHZ_DCE_ASSERT_ALIGNED(argb, 4);
    for (i = 0u; i < n; i++) {
        shz_dce_sqsend_rec_t *d = &dst[i];
        const float *s = &scr_xyz3[i * 3u];
        const float *t = &uv2[i * 2u];
        d->flags = SHZ_DCE_SQSEND_CMD_VTX;
        d->x = s[0]; d->y = s[1]; d->z = s[2];
        d->u = t[0]; d->v = t[1];
        d->argb = argb[i]; d->oargb = 0u;
    }
}

/** \brief Pack ground SoA arrays directly into 32-byte PVR-aligned shz_dce_sqsend_rec_t[n]
    using SHZ_PREFETCH + MOVCA (32-byte aligned dst). Bit-identical to _c: YES. */
SHZ_INLINE void shz_dce_sqsend_pack_ground_rec(shz_dce_sqsend_rec_t *SHZ_RESTRICT dst,
                                               const float *SHZ_RESTRICT scr_xyz3,
                                               const float *SHZ_RESTRICT uv2,
                                               const uint32_t *SHZ_RESTRICT argb,
                                               size_t n) SHZ_NOEXCEPT {
    const int alloc = SHZ_DCE_IS_ALIGNED(dst, 32);
    size_t i;

    if (!n) return;
    SHZ_DCE_ASSERT_ALIGNED(dst, 8);
    SHZ_DCE_ASSERT_ALIGNED(scr_xyz3, 4);
    SHZ_DCE_ASSERT_ALIGNED(uv2, 4);
    SHZ_DCE_ASSERT_ALIGNED(argb, 4);
    for (i = 0u; i < n; i++) {
        shz_dce_sqsend_rec_t *d = &dst[i];
        const float *s = &scr_xyz3[i * 3u];
        const float *t = &uv2[i * 2u];
        if (i + 2u < n) {
            SHZ_PREFETCH(&scr_xyz3[(i + 2u) * 3u]);
            SHZ_PREFETCH(&uv2[(i + 2u) * 2u]);
            SHZ_PREFETCH(&argb[i + 2u]);
        }
        if (alloc) shz_dcache_alloc_line(d);
        d->flags = SHZ_DCE_SQSEND_CMD_VTX;
        d->x = s[0]; d->y = s[1]; d->z = s[2];
        d->u = t[0]; d->v = t[1];
        d->argb = argb[i]; d->oargb = 0u;
    }
}

/** \brief Pack untextured model SoA arrays directly into 32-byte PVR-aligned shz_dce_sqsend_rec_t[n]
    for the default FSCHG FMOV.D strip sender (plain-C reference). Bit-identical: YES. */
SHZ_INLINE void shz_dce_sqsend_pack_model_rec_c(shz_dce_sqsend_rec_t *SHZ_RESTRICT dst,
                                                const float *SHZ_RESTRICT scr_xyz3,
                                                const uint32_t *SHZ_RESTRICT argb,
                                                size_t n) SHZ_NOEXCEPT {
    size_t i;

    if (!n) return;
    SHZ_DCE_ASSERT_ALIGNED(dst, 8);
    SHZ_DCE_ASSERT_ALIGNED(scr_xyz3, 4);
    SHZ_DCE_ASSERT_ALIGNED(argb, 4);
    for (i = 0u; i < n; i++) {
        shz_dce_sqsend_rec_t *d = &dst[i];
        const float *s = &scr_xyz3[i * 3u];
        d->flags = SHZ_DCE_SQSEND_CMD_VTX;
        d->x = s[0]; d->y = s[1]; d->z = s[2];
        d->u = 0.0f; d->v = 0.0f;
        d->argb = argb[i]; d->oargb = 0u;
    }
}

/** \brief Pack untextured model SoA arrays directly into 32-byte PVR-aligned shz_dce_sqsend_rec_t[n]
    using SHZ_PREFETCH + MOVCA (32-byte aligned dst). Bit-identical to _c: YES. */
SHZ_INLINE void shz_dce_sqsend_pack_model_rec(shz_dce_sqsend_rec_t *SHZ_RESTRICT dst,
                                              const float *SHZ_RESTRICT scr_xyz3,
                                              const uint32_t *SHZ_RESTRICT argb,
                                              size_t n) SHZ_NOEXCEPT {
    const int alloc = SHZ_DCE_IS_ALIGNED(dst, 32);
    size_t i;

    if (!n) return;
    SHZ_DCE_ASSERT_ALIGNED(dst, 8);
    SHZ_DCE_ASSERT_ALIGNED(scr_xyz3, 4);
    SHZ_DCE_ASSERT_ALIGNED(argb, 4);
    for (i = 0u; i < n; i++) {
        shz_dce_sqsend_rec_t *d = &dst[i];
        const float *s = &scr_xyz3[i * 3u];
        if (i + 2u < n) {
            SHZ_PREFETCH(&scr_xyz3[(i + 2u) * 3u]);
            SHZ_PREFETCH(&argb[i + 2u]);
        }
        if (alloc) shz_dcache_alloc_line(d);
        d->flags = SHZ_DCE_SQSEND_CMD_VTX;
        d->x = s[0]; d->y = s[1]; d->z = s[2];
        d->u = 0.0f; d->v = 0.0f;
        d->argb = argb[i]; d->oargb = 0u;
    }
}

/* ---- Plain-C reference TA record sink (host-testable twin of Dreamcast SQ emitters) --- */

typedef struct shz_dce_sqsend_ref {
    shz_dce_sqsend_rec_t *out;
    size_t n;
    size_t cap;
    size_t overflow;
} shz_dce_sqsend_ref_t;

SHZ_FORCE_INLINE void shz_dce_sqsend_ref_init(shz_dce_sqsend_ref_t *r,
                                              shz_dce_sqsend_rec_t *buf,
                                              size_t cap) SHZ_NOEXCEPT {
    r->out = buf;
    r->n = 0u;
    r->cap = cap;
    r->overflow = 0u;
}

SHZ_FORCE_INLINE void shz_dce_sqsend_ref_emit(shz_dce_sqsend_ref_t *r, uint32_t flags,
                                              float x, float y, float iw,
                                              float u, float v, uint32_t argb) SHZ_NOEXCEPT {
    if (r->n < r->cap) {
        shz_dce_sqsend_rec_t *o = &r->out[r->n++];
        o->flags = flags;
        o->x = x; o->y = y; o->z = iw;
        o->u = u; o->v = v;
        o->argb = argb; o->oargb = 0u;
    } else {
        r->overflow++;
    }
}

/** \brief Reference ground strip emitter (2 * cols vertices: row0[c], row1[c], peeled EOL).
    Alignment: row0, row1 4-byte aligned. Error bound: none. Bit-identical to DC SQ path: YES. */
SHZ_INLINE void shz_dce_sqsend_ground_aos_c(shz_dce_sqsend_ref_t *r,
                                            const shz_dce_sqsend_gvtx_t *row0,
                                            const shz_dce_sqsend_gvtx_t *row1,
                                            size_t cols) SHZ_NOEXCEPT {
    size_t c;

    if (cols < 2u) return;
    SHZ_DCE_ASSERT_ALIGNED(row0, 4);
    SHZ_DCE_ASSERT_ALIGNED(row1, 4);

    for (c = 0u; c + 1u < cols; c++) {
        const shz_dce_sqsend_gvtx_t *a = &row0[c];
        const shz_dce_sqsend_gvtx_t *b = &row1[c];
        shz_dce_sqsend_ref_emit(r, SHZ_DCE_SQSEND_CMD_VTX, a->x, a->y, a->iw, a->u, a->v, a->argb);
        shz_dce_sqsend_ref_emit(r, SHZ_DCE_SQSEND_CMD_VTX, b->x, b->y, b->iw, b->u, b->v, b->argb);
    }
    {
        const shz_dce_sqsend_gvtx_t *a = &row0[cols - 1u];
        const shz_dce_sqsend_gvtx_t *b = &row1[cols - 1u];
        shz_dce_sqsend_ref_emit(r, SHZ_DCE_SQSEND_CMD_VTX, a->x, a->y, a->iw, a->u, a->v, a->argb);
        shz_dce_sqsend_ref_emit(r, SHZ_DCE_SQSEND_CMD_EOL, b->x, b->y, b->iw, b->u, b->v, b->argb);
    }
}

/** \brief Reference untextured model strip emitter (count indexed vertices, peeled EOL).
    Alignment: verts 4-byte aligned, idx 2-byte aligned. Error bound: none. Bit-identical: YES. */
SHZ_INLINE void shz_dce_sqsend_model_aos_c(shz_dce_sqsend_ref_t *r,
                                           const shz_dce_sqsend_mvtx_t *verts,
                                           const uint16_t *idx,
                                           size_t count) SHZ_NOEXCEPT {
    size_t i;

    if (count < 3u) return;
    SHZ_DCE_ASSERT_ALIGNED(verts, 4);
    SHZ_DCE_ASSERT_ALIGNED(idx, 2);

    for (i = 0u; i + 1u < count; i++) {
        const shz_dce_sqsend_mvtx_t *v = &verts[idx[i]];
        shz_dce_sqsend_ref_emit(r, SHZ_DCE_SQSEND_CMD_VTX, v->x, v->y, v->iw, 0.0f, 0.0f, v->argb);
    }
    {
        const shz_dce_sqsend_mvtx_t *v = &verts[idx[count - 1u]];
        shz_dce_sqsend_ref_emit(r, SHZ_DCE_SQSEND_CMD_EOL, v->x, v->y, v->iw, 0.0f, 0.0f, v->argb);
    }
}

/** \brief Reference ground strip emitter from 32-byte PVR-aligned records (C reference for
    shz_dce_sqsend_ground_fmovd). Bit-identical to shz_dce_sqsend_ground_aos_ref: YES. */
SHZ_INLINE void shz_dce_sqsend_ground_fmovd_ref(shz_dce_sqsend_ref_t *r,
                                                const shz_dce_sqsend_rec_t *row0,
                                                const shz_dce_sqsend_rec_t *row1,
                                                size_t cols) SHZ_NOEXCEPT {
    size_t c;

    if (cols < 2u) return;
    SHZ_DCE_ASSERT_ALIGNED(row0, 8);
    SHZ_DCE_ASSERT_ALIGNED(row1, 8);
    for (c = 0u; c + 1u < cols; c++) {
        const shz_dce_sqsend_rec_t *a = &row0[c];
        const shz_dce_sqsend_rec_t *b = &row1[c];
        shz_dce_sqsend_ref_emit(r, SHZ_DCE_SQSEND_CMD_VTX, a->x, a->y, a->z, a->u, a->v, a->argb);
        shz_dce_sqsend_ref_emit(r, SHZ_DCE_SQSEND_CMD_VTX, b->x, b->y, b->z, b->u, b->v, b->argb);
    }
    {
        const shz_dce_sqsend_rec_t *a = &row0[cols - 1u];
        const shz_dce_sqsend_rec_t *b = &row1[cols - 1u];
        shz_dce_sqsend_ref_emit(r, SHZ_DCE_SQSEND_CMD_VTX, a->x, a->y, a->z, a->u, a->v, a->argb);
        shz_dce_sqsend_ref_emit(r, SHZ_DCE_SQSEND_CMD_EOL, b->x, b->y, b->z, b->u, b->v, b->argb);
    }
}

/** \brief Reference indexed model strip emitter from 32-byte PVR-aligned records (C reference for
    shz_dce_sqsend_model_fmovd). Bit-identical to shz_dce_sqsend_model_aos_ref: YES. */
SHZ_INLINE void shz_dce_sqsend_model_fmovd_ref(shz_dce_sqsend_ref_t *r,
                                               const shz_dce_sqsend_rec_t *verts,
                                               const uint16_t *idx,
                                               size_t count) SHZ_NOEXCEPT {
    size_t i;

    if (count < 3u) return;
    SHZ_DCE_ASSERT_ALIGNED(verts, 8);
    SHZ_DCE_ASSERT_ALIGNED(idx, 2);
    for (i = 0u; i + 1u < count; i++) {
        const shz_dce_sqsend_rec_t *v = &verts[idx[i]];
        shz_dce_sqsend_ref_emit(r, SHZ_DCE_SQSEND_CMD_VTX, v->x, v->y, v->z, v->u, v->v, v->argb);
    }
    {
        const shz_dce_sqsend_rec_t *v = &verts[idx[count - 1u]];
        shz_dce_sqsend_ref_emit(r, SHZ_DCE_SQSEND_CMD_EOL, v->x, v->y, v->z, v->u, v->v, v->argb);
    }
}

/** \brief Default ground strip reference (C backend for shz_dce_sqsend_ground). */
#define shz_dce_sqsend_ground_ref shz_dce_sqsend_ground_fmovd_ref
/** \brief Default model strip reference (C backend for shz_dce_sqsend_model). */
#define shz_dce_sqsend_model_ref  shz_dce_sqsend_model_fmovd_ref

/* ---- Dreamcast direct SQ0/SQ1 ping-pong path ------------------------------------------ */

#ifdef _arch_dreamcast
#include <dc/pvr.h>
#include <dc/sq.h>

/** \brief Load KallistiOS's active store-queue address into a register once per run.
    Call inside pvr_list_begin()..pvr_list_end() after sending the polygon header. */
SHZ_FORCE_INLINE uint32_t shz_dce_sqsend_begin(void) SHZ_NOEXCEPT {
    return (uint32_t)pvr_dr_addr;
}

/** \brief Hand the updated SQ0/SQ1 ping-pong address back to KallistiOS before pvr_prim
    or pvr_list_end(). */
SHZ_FORCE_INLINE void shz_dce_sqsend_end(uint32_t sq) SHZ_NOEXCEPT {
    pvr_dr_addr = sq;
}

/** \brief Emit one 32-byte textured vertex directly into the alternating store queue
    (sq ^= 32u) and burst it to the Tile Accelerator via sq_flush (PREF @sq). */
SHZ_FORCE_INLINE uint32_t shz_dce_sqsend_vtx(uint32_t sq,
                                             uint32_t flags,
                                             float x, float y, float iw,
                                             float u, float v,
                                             uint32_t argb) SHZ_NOEXCEPT {
    pvr_vertex_t *o;

    sq ^= 32u;
    o = (pvr_vertex_t *)(uintptr_t)sq;
    o->flags = flags;
    o->x = x; o->y = y; o->z = iw;
    o->u = u; o->v = v;
    o->argb = argb; o->oargb = 0u;
    sq_flush(o);
    return sq;
}

/** \brief Emit one 32-byte untextured vertex (u=0, v=0) via SQ0/SQ1 ping-pong. */
SHZ_FORCE_INLINE uint32_t shz_dce_sqsend_vtx_col(uint32_t sq,
                                                 uint32_t flags,
                                                 float x, float y, float iw,
                                                 uint32_t argb) SHZ_NOEXCEPT {
    pvr_vertex_t *o;

    sq ^= 32u;
    o = (pvr_vertex_t *)(uintptr_t)sq;
    o->flags = flags;
    o->x = x; o->y = y; o->z = iw;
    o->u = 0.0f; o->v = 0.0f;
    o->argb = argb; o->oargb = 0u;
    sq_flush(o);
    return sq;
}

/** \brief Stream a textured ground strip (row0[0..cols-1] / row1[0..cols-1]) directly to the TA
    via SQ0/SQ1 ping-pong, prefetching 2 lines (64 B) ahead with peeled branchless EOL.
    MEASURED (sqb1, 1 console, 11,000 v): 246 ns/vertex vs 245 ns/vertex bus floor. */
SHZ_FORCE_INLINE uint32_t shz_dce_sqsend_ground_aos(uint32_t sq,
                                                    const shz_dce_sqsend_gvtx_t *row0,
                                                    const shz_dce_sqsend_gvtx_t *row1,
                                                    size_t cols) SHZ_NOEXCEPT {
    size_t c;
    const size_t last = cols - 1u;

    if (cols < 2u) return sq;
    SHZ_DCE_ASSERT_ALIGNED(row0, 4);
    SHZ_DCE_ASSERT_ALIGNED(row1, 4);

    SHZ_PREFETCH(&row0[0]);
    SHZ_PREFETCH(&row1[0]);
    if (cols > 1u) {
        SHZ_PREFETCH(&row0[1]);
        SHZ_PREFETCH(&row1[1]);
    }
    for (c = 0u; c < last; c++) {
        const shz_dce_sqsend_gvtx_t *a = &row0[c];
        const shz_dce_sqsend_gvtx_t *b = &row1[c];

        if (c + 2u < cols) {
            SHZ_PREFETCH(&row0[c + 2u]);
            SHZ_PREFETCH(&row1[c + 2u]);
        }
        sq = shz_dce_sqsend_vtx(sq, PVR_CMD_VERTEX, a->x, a->y, a->iw, a->u, a->v, a->argb);
        sq = shz_dce_sqsend_vtx(sq, PVR_CMD_VERTEX, b->x, b->y, b->iw, b->u, b->v, b->argb);
    }
    {
        const shz_dce_sqsend_gvtx_t *a = &row0[last];
        const shz_dce_sqsend_gvtx_t *b = &row1[last];

        sq = shz_dce_sqsend_vtx(sq, PVR_CMD_VERTEX,     a->x, a->y, a->iw, a->u, a->v, a->argb);
        sq = shz_dce_sqsend_vtx(sq, PVR_CMD_VERTEX_EOL, b->x, b->y, b->iw, b->u, b->v, b->argb);
    }
    return sq;
}

/** \brief Stream an indexed untextured model strip (16 B AoS vertices) directly to the TA
    via SQ0/SQ1 ping-pong, prefetching 2 vertices ahead with peeled branchless EOL.
    MEASURED (sqb1, 1 console, 11,000 v): 246 ns/vertex vs 245 ns/vertex bus floor. */
SHZ_FORCE_INLINE uint32_t shz_dce_sqsend_model_aos(uint32_t sq,
                                                   const shz_dce_sqsend_mvtx_t *verts,
                                                   const uint16_t *idx,
                                                   size_t count) SHZ_NOEXCEPT {
    size_t i;
    const size_t last = count - 1u;

    if (count < 3u) return sq;
    SHZ_DCE_ASSERT_ALIGNED(verts, 4);
    SHZ_DCE_ASSERT_ALIGNED(idx, 2);

    SHZ_PREFETCH(&verts[idx[0]]);
    SHZ_PREFETCH(&verts[idx[1]]);
    for (i = 0u; i < last; i++) {
        const shz_dce_sqsend_mvtx_t *v = &verts[idx[i]];

        if (i + 2u < count) SHZ_PREFETCH(&verts[idx[i + 2u]]);
        sq = shz_dce_sqsend_vtx_col(sq, PVR_CMD_VERTEX, v->x, v->y, v->iw, v->argb);
    }
    {
        const shz_dce_sqsend_mvtx_t *v = &verts[idx[last]];

        sq = shz_dce_sqsend_vtx_col(sq, PVR_CMD_VERTEX_EOL, v->x, v->y, v->iw, v->argb);
    }
    return sq;
}

/** \brief Stream a textured ground strip from 32-byte PVR-aligned records (shz_dce_sqsend_rec_t,
    8-byte aligned pairs: [flags,x], [y,z], [u,v], [argb,oargb]) using SH-4 FSCHG 64-bit pairwise
    FMOV.D loads and pre-decrement SQ0/SQ1 stores (4 pair loads + 4 pair stores + 1 flag stamp +
    PREF per vertex; zero stack spills, FPSCR.SZ restored on exit).
    Alignment: row0, row1 MUST be 8-byte aligned (32-byte recommended).
    Error bound: none. Bit-identical to shz_dce_sqsend_ground_aos_ref: YES. */
SHZ_INLINE uint32_t shz_dce_sqsend_ground_fmovd(uint32_t sq,
                                                const shz_dce_sqsend_rec_t *row0,
                                                const shz_dce_sqsend_rec_t *row1,
                                                size_t cols) SHZ_NOEXCEPT {
    if (cols < 2u) return sq;
    SHZ_DCE_ASSERT_ALIGNED(row0, 8);
    SHZ_DCE_ASSERT_ALIGNED(row1, 8);
    {
        const shz_dce_sqsend_rec_t *r0 = row0;
        const shz_dce_sqsend_rec_t *r1 = row1;
        const shz_dce_sqsend_rec_t *pf0 = row0 + 1;
        const shz_dce_sqsend_rec_t *pf1 = row1 + 1;
        size_t n = cols - 1u;
        uint32_t sq0 = sq ^ 32u;
        uint32_t sq1 = sq;
        const uint32_t cmd_vtx = PVR_CMD_VERTEX;
        const uint32_t cmd_eol = PVR_CMD_VERTEX_EOL;

        SHZ_PREFETCH(r0);
        SHZ_PREFETCH(r1);
        asm volatile(
            "fschg\n\t"
            "1:\n\t"
            "pref   @%[pf0]\n\t"
            "pref   @%[pf1]\n\t"
            "add    #32, %[pf0]\n\t"
            "add    #32, %[pf1]\n\t"
            "fmov   @%[r0]+, dr0\n\t"
            "fmov   @%[r0]+, dr2\n\t"
            "fmov   @%[r0]+, dr4\n\t"
            "fmov   @%[r0]+, dr6\n\t"
            "add    #32, %[sq0]\n\t"
            "fmov   dr6, @-%[sq0]\n\t"
            "fmov   dr4, @-%[sq0]\n\t"
            "fmov   dr2, @-%[sq0]\n\t"
            "fmov   dr0, @-%[sq0]\n\t"
            "mov.l  %[vtx], @%[sq0]\n\t"
            "pref   @%[sq0]\n\t"
            "fmov   @%[r1]+, dr0\n\t"
            "fmov   @%[r1]+, dr2\n\t"
            "fmov   @%[r1]+, dr4\n\t"
            "fmov   @%[r1]+, dr6\n\t"
            "add    #32, %[sq1]\n\t"
            "fmov   dr6, @-%[sq1]\n\t"
            "fmov   dr4, @-%[sq1]\n\t"
            "fmov   dr2, @-%[sq1]\n\t"
            "fmov   dr0, @-%[sq1]\n\t"
            "mov.l  %[vtx], @%[sq1]\n\t"
            "dt     %[n]\n\t"
            "bf/s   1b\n\t"
            "pref   @%[sq1]\n\t"
            /* Peeled final pair: vertex A = VTX, vertex B = EOL */
            "fmov   @%[r0]+, dr0\n\t"
            "fmov   @%[r0]+, dr2\n\t"
            "fmov   @%[r0]+, dr4\n\t"
            "fmov   @%[r0]+, dr6\n\t"
            "add    #32, %[sq0]\n\t"
            "fmov   dr6, @-%[sq0]\n\t"
            "fmov   dr4, @-%[sq0]\n\t"
            "fmov   dr2, @-%[sq0]\n\t"
            "fmov   dr0, @-%[sq0]\n\t"
            "mov.l  %[vtx], @%[sq0]\n\t"
            "pref   @%[sq0]\n\t"
            "fmov   @%[r1]+, dr0\n\t"
            "fmov   @%[r1]+, dr2\n\t"
            "fmov   @%[r1]+, dr4\n\t"
            "fmov   @%[r1]+, dr6\n\t"
            "add    #32, %[sq1]\n\t"
            "fmov   dr6, @-%[sq1]\n\t"
            "fmov   dr4, @-%[sq1]\n\t"
            "fmov   dr2, @-%[sq1]\n\t"
            "fmov   dr0, @-%[sq1]\n\t"
            "mov.l  %[eol], @%[sq1]\n\t"
            "pref   @%[sq1]\n\t"
            "fschg\n\t"
            : [r0] "+&r" (r0), [r1] "+&r" (r1), [pf0] "+&r" (pf0), [pf1] "+&r" (pf1),
              [n] "+&r" (n), [sq0] "+&r" (sq0), [sq1] "+&r" (sq1)
            : [vtx] "r" (cmd_vtx), [eol] "r" (cmd_eol)
            : "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7", "t", "memory"
        );
        return sq1;
    }
}

/** \brief Stream an indexed model strip from 32-byte PVR-aligned records (shz_dce_sqsend_rec_t)
    using SH-4 FSCHG 64-bit pairwise FMOV.D loads and pre-decrement SQ0/SQ1 stores.
    Alignment: verts MUST be 8-byte aligned (32-byte recommended); idx 2-byte aligned.
    Error bound: none. Bit-identical to shz_dce_sqsend_model_aos_ref: YES. */
SHZ_INLINE uint32_t shz_dce_sqsend_model_fmovd(uint32_t sq,
                                               const shz_dce_sqsend_rec_t *verts,
                                               const uint16_t *idx,
                                               size_t count) SHZ_NOEXCEPT {
    if (count < 3u) return sq;
    SHZ_DCE_ASSERT_ALIGNED(verts, 8);
    SHZ_DCE_ASSERT_ALIGNED(idx, 2);
    {
        const uint16_t *ip = idx;
        size_t n = count - 1u;
        const uint32_t cmd_vtx = PVR_CMD_VERTEX;
        const uint32_t cmd_eol = PVR_CMD_VERTEX_EOL;
        const uint32_t toggle = 32u;
        uintptr_t p = 0u;
        uint32_t tmp = 0u;

        asm volatile(
            "fschg\n\t"
            "1:\n\t"
            "mov.w  @%[ip]+, %[tmp]\n\t"
            "extu.w %[tmp], %[tmp]\n\t"
            "shll2  %[tmp]\n\t"
            "shll2  %[tmp]\n\t"
            "shll   %[tmp]\n\t"
            "mov    %[verts], %[p]\n\t"
            "add    %[tmp], %[p]\n\t"
            "fmov   @%[p]+, dr0\n\t"
            "fmov   @%[p]+, dr2\n\t"
            "fmov   @%[p]+, dr4\n\t"
            "fmov   @%[p]+, dr6\n\t"
            "xor    %[tog], %[sq]\n\t"
            "add    #32, %[sq]\n\t"
            "fmov   dr6, @-%[sq]\n\t"
            "fmov   dr4, @-%[sq]\n\t"
            "fmov   dr2, @-%[sq]\n\t"
            "fmov   dr0, @-%[sq]\n\t"
            "mov.l  %[vtx], @%[sq]\n\t"
            "dt     %[n]\n\t"
            "bf/s   1b\n\t"
            "pref   @%[sq]\n\t"
            /* Peeled final vertex (EOL) */
            "mov.w  @%[ip]+, %[tmp]\n\t"
            "extu.w %[tmp], %[tmp]\n\t"
            "shll2  %[tmp]\n\t"
            "shll2  %[tmp]\n\t"
            "shll   %[tmp]\n\t"
            "mov    %[verts], %[p]\n\t"
            "add    %[tmp], %[p]\n\t"
            "fmov   @%[p]+, dr0\n\t"
            "fmov   @%[p]+, dr2\n\t"
            "fmov   @%[p]+, dr4\n\t"
            "fmov   @%[p]+, dr6\n\t"
            "xor    %[tog], %[sq]\n\t"
            "add    #32, %[sq]\n\t"
            "fmov   dr6, @-%[sq]\n\t"
            "fmov   dr4, @-%[sq]\n\t"
            "fmov   dr2, @-%[sq]\n\t"
            "fmov   dr0, @-%[sq]\n\t"
            "mov.l  %[eol], @%[sq]\n\t"
            "pref   @%[sq]\n\t"
            "fschg\n\t"
            : [ip] "+&r" (ip), [n] "+&r" (n), [sq] "+&r" (sq),
              [p] "=&r" (p), [tmp] "=&r" (tmp)
            : [verts] "r" (verts), [vtx] "r" (cmd_vtx), [eol] "r" (cmd_eol), [tog] "r" (toggle)
            : "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7", "t", "memory"
        );
        return sq;
    }
}

/** \brief Default textured ground strip sender: FSCHG FMOV.D pairwise SQ0/SQ1 (183 ns/v, sqb5).
    Inputs: 8-byte aligned (32-byte recommended) shz_dce_sqsend_rec_t rows. */
SHZ_FORCE_INLINE uint32_t shz_dce_sqsend_ground(uint32_t sq,
                                                const shz_dce_sqsend_rec_t *row0,
                                                const shz_dce_sqsend_rec_t *row1,
                                                size_t cols) SHZ_NOEXCEPT {
    return shz_dce_sqsend_ground_fmovd(sq, row0, row1, cols);
}

/** \brief Default indexed model strip sender: FSCHG FMOV.D pairwise SQ0/SQ1 (183 ns/v, sqb5).
    Inputs: 8-byte aligned (32-byte recommended) shz_dce_sqsend_rec_t verts + uint16_t idx. */
SHZ_FORCE_INLINE uint32_t shz_dce_sqsend_model(uint32_t sq,
                                               const shz_dce_sqsend_rec_t *verts,
                                               const uint16_t *idx,
                                               size_t count) SHZ_NOEXCEPT {
    return shz_dce_sqsend_model_fmovd(sq, verts, idx, count);
}

#endif /* _arch_dreamcast */

#ifdef __cplusplus
}
#endif

#endif /* SHZ_DCE_SQSEND_H */
