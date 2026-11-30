/* SH4ZAM-DCE: direct store-queue vertex submission with AoS packing and prefetch

   shz_dce_sqsend.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM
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
    1. Pack SoA arrays into shz_dce_sqsend_gvtx_t / shz_dce_sqsend_mvtx_t, or into 32-byte
       records shz_dce_sqsend_rec_t, once per update (shz_dce_sqsend_pack_ground / _model /
       _ground_rec / _model_rec).
    2. Inside pvr_list_begin()..pvr_list_end() of a list that is NOT a vertex-DMA list, send the
       compiled pvr_poly_hdr_t first. KallistiOS points the store queues at the TA (QACR0 = QACR1
       = 0x10) for a direct list only; in a DMA list they name whatever the last store-queue user
       set, a texture upload's video memory for one. A debug build checks both in
       shz_dce_sqsend_begin.
    3. Call sq = shz_dce_sqsend_begin() once, stream any number of strips, and call
       shz_dce_sqsend_end(sq) before any KallistiOS pvr_prim / pvr_dr_* call or pvr_list_end().

    What a sender asks of its caller:
    - FPSCR: none. Every asm sender saves the caller's FPSCR, clears PR and SZ, and gives the
      word back at its end, so a double or a uint32_t -> float conversion just before an inlined
      sender is safe (FSCHG with PR = 1 is undefined on the SH-4).
    - The flags word of a record: SHZ_DCE_SQSEND_STAMP 0 (the default) sends it as it is, so every
      record but a strip's last must hold PVR_CMD_VERTEX. 0, a zeroed or bss buffer's word, is the
      TA's end-of-list command and ends the whole list. A debug build checks it in the defaults;
      SHZ_DCE_SQSEND_STAMP 1 writes the command itself and needs nothing.
    - oargb: sent as the record holds it (the offset colour of a header with specular on).
    - The 16-byte senders write five of the eight words of a vertex after each queue's first, and
      leave the other three as the queue holds them (the SH7750 keeps a queue's contents after a
      transfer): _model_batch_16b_swp and _pf2 write the command, x, y, z and argb (u, v, oargb
      kept); _ground_16b_swp writes x, y, z, u and argb (the command, v and oargb kept; each queue
      carries one row, so its v stands), the strip's last its command too. Interpreter, each
      transfer's written longwords (tests/sh4/sqsend_check.c). Each call writes all eight in its
      first vertex into each queue, so only another store-queue user inside a call (an interrupt
      handler) could leave its own words there.
    - A batch sender walks the queue address on, 32 bytes a vertex: at most 262,144 vertices a
      call (the TA's 8 MB window).

    Alignment:
    - shz_dce_sqsend_rec_t is aligned to 32 by its type, as KallistiOS's pvr_vertex_t
      is: an array, a static or a stack variable of the type lands on a multiple of 32. A pointer
      cast from another type or from malloc may not: the defaults test it in every build and send
      records off a multiple of 8 through plain C (slower than the asm: ESTIMATE,
      tests/sh4/sqsend_bench.c; figures: wiki/methods/sq-vertex-submit.md).
    - shz_dce_sqsend_gvtx_t arrays: multiple of 32 bytes (1 OC line per vertex; debug asserts
      4-byte minimum and allocates lines with shz_dcache_alloc_line when 32-byte aligned).
    - shz_dce_sqsend_mvtx_t arrays: multiple of 32 bytes (2 vertices per OC line; 4-byte min).
    - scr_xyz3, uv2, argb inputs: multiple of 4 bytes. idx inputs: multiple of 2 bytes.

    Error bound: none. Every word is copied verbatim with no arithmetic (the 16-byte ground's u,
    a float sum, excepted). The SH-4 code gives its C reference's words, all 32 bytes of every
    store-queue transfer, in the queue order: run in the interpreter, which models the store
    queues (tests/sh4/sqsend_check.c, and sqsendnd_check.c for the NDEBUG build; four flag sets
    each). On a console no sender's bytes have been read back: the byte check (the TA's vertex
    buffer of each sender's frame against its C reference's, and the stamp A/B) is NOT RUN.
    tests/host/sqsend_test.c checks the C references against each other.

    Console runs: one console, four runs, all of v0.12 code; the v0.13
    senders (FPSCR entry, "memory" clobber, flags check, fallback) are NOT RUN on a console. The
    ns a vertex of every kernel, cold and warm, are in wiki/methods/sq-vertex-submit.md. The
    default ground kernel has no console figure of its own: a run used the back-bank _swp_xmtrx.

    SH4ZAM check: uses SH4ZAM's SHZ_PREFETCH and shz_dcache_alloc_line directly (no copy or
    duplicate). SH4ZAM has no live 2-row strip interleaver, indexed strip-batch gather, or 16 B->32 B
    SQ emitter. All kernels here stay in sh4zam-dce.

    Version: v0.13
    The effect: nothing on screen. Sends the same TA vertices with fewer SH-4 cycles.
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

/** \brief 32-byte TA vertex record matching KallistiOS pvr_vertex_t word-for-word, and like
    pvr_vertex_t aligned to 32 by its type: an array, a static, a stack variable or a
    struct member of this type lands on a multiple of 32, so the senders' 8-byte FMOV.D loads
    cannot meet a record on 4 mod 8 (an address error: the console stops). A pointer cast from
    another type or from malloc carries no such promise: the default senders check it at run
    time, in every build, and send such records through the plain C path (see shz_dce_sqsend_ground).
    Used by the plain-C reference sink so host tests verify bit-identical TA output. */
typedef struct shz_dce_sqsend_rec {
    uint32_t flags;
    float    x, y, z;
    float    u, v;
    uint32_t argb;
    uint32_t oargb;
} __attribute__((aligned(32))) shz_dce_sqsend_rec_t;

typedef char shz_dce_sqsend_chk_gvtx_[sizeof(shz_dce_sqsend_gvtx_t) == 32u ? 1 : -1];
typedef char shz_dce_sqsend_chk_mvtx_[sizeof(shz_dce_sqsend_mvtx_t) == 16u ? 1 : -1];
typedef char shz_dce_sqsend_chk_rec_[sizeof(shz_dce_sqsend_rec_t)   == 32u ? 1 : -1];
typedef char shz_dce_sqsend_chk_rec_align_[__alignof__(shz_dce_sqsend_rec_t) == 32u ? 1 : -1];

/** \brief 1: the default senders write the TA command word themselves on every vertex
    (PVR_CMD_VERTEX, PVR_CMD_VERTEX_EOL on a strip's last), so a record's own flags word is
    never sent. 0 (the default until the console A/B says the stamp is free): they
    send the record's flags word as it is, so a word that is not PVR_CMD_VERTEX is what the TA
    gets: PVR_CMD_VERTEX_EOL ends the strip early, and 0 (a zeroed or bss buffer) is the TA's
    end-of-list command, which ends the whole list there. A debug build checks every record's
    word before such a send (shz_dce_sqsend_rec_flags_bad). */
#ifndef SHZ_DCE_SQSEND_STAMP
#define SHZ_DCE_SQSEND_STAMP 0
#endif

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

/** \brief Reference sink for a whole 32-byte record: its own seven data words (x, y, z, u, v,
    argb, oargb, verbatim, any bit pattern) under the command word `flags`. The record senders
    copy words; they do not rebuild a vertex from floats. */
SHZ_FORCE_INLINE void shz_dce_sqsend_ref_emit_rec(shz_dce_sqsend_ref_t *r, uint32_t flags,
                                                  const shz_dce_sqsend_rec_t *src) SHZ_NOEXCEPT {
    if (r->n < r->cap) {
        shz_dce_sqsend_rec_t *o = &r->out[r->n++];
        *o = *src;
        o->flags = flags;
    } else {
        r->overflow++;
    }
}

/** \brief Records whose command word is not PVR_CMD_VERTEX: the debug check before a send that
    passes the word through (SHZ_DCE_SQSEND_STAMP 0). 0: all good. Plain C, any build. Give it the
    records the sender passes through: a strip's last is sent as PVR_CMD_VERTEX_EOL whatever it
    holds, so a ground strip checks row0[0 .. cols-1] and row1[0 .. cols-2]. */
SHZ_INLINE size_t shz_dce_sqsend_rec_flags_bad(const shz_dce_sqsend_rec_t *v, size_t n) SHZ_NOEXCEPT {
    size_t i, bad = 0u;

    for (i = 0u; i < n; i++) bad += v[i].flags != SHZ_DCE_SQSEND_CMD_VTX;
    return bad;
}

/** \brief The same over the records a model batch names (nstrips strips of slen indices), each
    strip's last left out (sent as PVR_CMD_VERTEX_EOL). */
SHZ_INLINE size_t shz_dce_sqsend_rec_flags_bad_idx(const shz_dce_sqsend_rec_t *v, const uint16_t *idx,
                                                   size_t nstrips, size_t slen) SHZ_NOEXCEPT {
    size_t s, i, bad = 0u;

    if (slen < 1u) return 0u;
    for (s = 0u; s < nstrips; s++, idx += slen)
        for (i = 0u; i + 1u < slen; i++) bad += v[idx[i]].flags != SHZ_DCE_SQSEND_CMD_VTX;
    return bad;
}

/** \brief Reference ground strip from 32-byte records, the command word STAMPED (C reference for
    shz_dce_sqsend_ground_fmovd and shz_dce_sqsend_ground_fmovd_swp_stamp): row0[c], row1[c] per
    column, PVR_CMD_VERTEX on every vertex but the last (PVR_CMD_VERTEX_EOL), the other seven words
    of each record verbatim (oargb included). Equal to shz_dce_sqsend_ground_aos_c on records
    made by shz_dce_sqsend_pack_ground_rec (oargb 0). Bit-identical to the SH-4 senders: YES, by
    execution in the interpreter (tests/sh4/sqsend_check.c), console NOT RUN. */
SHZ_INLINE void shz_dce_sqsend_ground_fmovd_ref(shz_dce_sqsend_ref_t *r,
                                                const shz_dce_sqsend_rec_t *row0,
                                                const shz_dce_sqsend_rec_t *row1,
                                                size_t cols) SHZ_NOEXCEPT {
    size_t c;

    if (cols < 2u) return;
    SHZ_DCE_ASSERT_ALIGNED(row0, 4);
    SHZ_DCE_ASSERT_ALIGNED(row1, 4);
    for (c = 0u; c + 1u < cols; c++) {
        shz_dce_sqsend_ref_emit_rec(r, SHZ_DCE_SQSEND_CMD_VTX, &row0[c]);
        shz_dce_sqsend_ref_emit_rec(r, SHZ_DCE_SQSEND_CMD_VTX, &row1[c]);
    }
    shz_dce_sqsend_ref_emit_rec(r, SHZ_DCE_SQSEND_CMD_VTX, &row0[cols - 1u]);
    shz_dce_sqsend_ref_emit_rec(r, SHZ_DCE_SQSEND_CMD_EOL, &row1[cols - 1u]);
}

/** \brief Reference ground strip from 32-byte records, the command word PASSED THROUGH (C
    reference for shz_dce_sqsend_ground_fmovd_swp and _swp_xmtrx): every record sent as it is,
    its own flags word included, except PVR_CMD_VERTEX_EOL on the strip's last vertex. Equal to
    shz_dce_sqsend_ground_fmovd_ref only when every record's flags word is PVR_CMD_VERTEX.
    Bit-identical to the SH-4 senders: YES, by execution in the interpreter, console NOT RUN. */
SHZ_INLINE void shz_dce_sqsend_ground_pass_ref(shz_dce_sqsend_ref_t *r,
                                               const shz_dce_sqsend_rec_t *row0,
                                               const shz_dce_sqsend_rec_t *row1,
                                               size_t cols) SHZ_NOEXCEPT {
    size_t c;

    if (cols < 2u) return;
    SHZ_DCE_ASSERT_ALIGNED(row0, 4);
    SHZ_DCE_ASSERT_ALIGNED(row1, 4);
    for (c = 0u; c < cols; c++) {
        shz_dce_sqsend_ref_emit_rec(r, row0[c].flags, &row0[c]);
        shz_dce_sqsend_ref_emit_rec(r, c + 1u < cols ? row1[c].flags : SHZ_DCE_SQSEND_CMD_EOL, &row1[c]);
    }
}

/** \brief Reference indexed model strip from 32-byte records, the command word STAMPED (C
    reference for shz_dce_sqsend_model_fmovd): count records by index, PVR_CMD_VERTEX on each but
    the last (PVR_CMD_VERTEX_EOL), the other seven words verbatim (oargb included).
    Bit-identical to the SH-4 senders: YES, by execution in the interpreter, console NOT RUN. */
SHZ_INLINE void shz_dce_sqsend_model_fmovd_ref(shz_dce_sqsend_ref_t *r,
                                               const shz_dce_sqsend_rec_t *verts,
                                               const uint16_t *idx,
                                               size_t count) SHZ_NOEXCEPT {
    size_t i;

    if (count < 3u) return;
    SHZ_DCE_ASSERT_ALIGNED(verts, 4);
    SHZ_DCE_ASSERT_ALIGNED(idx, 2);
    for (i = 0u; i + 1u < count; i++) shz_dce_sqsend_ref_emit_rec(r, SHZ_DCE_SQSEND_CMD_VTX, &verts[idx[i]]);
    shz_dce_sqsend_ref_emit_rec(r, SHZ_DCE_SQSEND_CMD_EOL, &verts[idx[count - 1u]]);
}

/** \brief Reference indexed model strip from 32-byte records, the command word PASSED THROUGH
    (one strip of shz_dce_sqsend_model_batch_fmovd_swp): each record as it is, PVR_CMD_VERTEX_EOL
    on the last. */
SHZ_INLINE void shz_dce_sqsend_model_pass_ref(shz_dce_sqsend_ref_t *r,
                                              const shz_dce_sqsend_rec_t *verts,
                                              const uint16_t *idx,
                                              size_t count) SHZ_NOEXCEPT {
    size_t i;

    if (count < 3u) return;
    SHZ_DCE_ASSERT_ALIGNED(verts, 4);
    SHZ_DCE_ASSERT_ALIGNED(idx, 2);
    for (i = 0u; i + 1u < count; i++) shz_dce_sqsend_ref_emit_rec(r, verts[idx[i]].flags, &verts[idx[i]]);
    shz_dce_sqsend_ref_emit_rec(r, SHZ_DCE_SQSEND_CMD_EOL, &verts[idx[count - 1u]]);
}

/** \brief Reference indexed model strip batch, the command word STAMPED (C reference for
    shz_dce_sqsend_model_batch_fmovd_swp_stamp): nstrips strips of slen indices each. */
SHZ_INLINE void shz_dce_sqsend_model_batch_fmovd_ref(shz_dce_sqsend_ref_t *r,
                                                     const shz_dce_sqsend_rec_t *verts,
                                                     const uint16_t *idx,
                                                     size_t nstrips,
                                                     size_t slen) SHZ_NOEXCEPT {
    size_t s;

    if (!nstrips || slen < 3u) return;
    for (s = 0u; s < nstrips; s++) shz_dce_sqsend_model_fmovd_ref(r, verts, &idx[s * slen], slen);
}

/** \brief Reference indexed model strip batch, the command word PASSED THROUGH (C reference for
    shz_dce_sqsend_model_batch_fmovd_swp). */
SHZ_INLINE void shz_dce_sqsend_model_batch_pass_ref(shz_dce_sqsend_ref_t *r,
                                                    const shz_dce_sqsend_rec_t *verts,
                                                    const uint16_t *idx,
                                                    size_t nstrips,
                                                    size_t slen) SHZ_NOEXCEPT {
    size_t s;

    if (!nstrips || slen < 3u) return;
    for (s = 0u; s < nstrips; s++) shz_dce_sqsend_model_pass_ref(r, verts, &idx[s * slen], slen);
}

/** \brief Reference indexed model strip-batch emitter from 16-byte shz_dce_sqsend_mvtx_t
    (C reference for shz_dce_sqsend_model_batch_16b_swp). Bit-identical: YES. */
SHZ_INLINE void shz_dce_sqsend_model_batch_16b_ref(shz_dce_sqsend_ref_t *r,
                                                   const shz_dce_sqsend_mvtx_t *verts,
                                                   const uint16_t *idx,
                                                   size_t nstrips,
                                                   size_t slen) SHZ_NOEXCEPT {
    size_t s;

    if (!nstrips || slen < 3u) return;
    SHZ_DCE_ASSERT_ALIGNED(verts, 4);
    SHZ_DCE_ASSERT_ALIGNED(idx, 2);
    for (s = 0u; s < nstrips; s++) {
        shz_dce_sqsend_model_aos_c(r, verts, &idx[s * slen], slen);
    }
}

/** \brief Reference 16-byte regular-grid ground strip emitter (C reference for
    shz_dce_sqsend_ground_16b_swp). Accumulates u += du per column; v0 on row0, v1 on row1. */
SHZ_INLINE void shz_dce_sqsend_ground_16b_ref(shz_dce_sqsend_ref_t *r,
                                              const shz_dce_sqsend_mvtx_t *row0,
                                              const shz_dce_sqsend_mvtx_t *row1,
                                              size_t cols,
                                              float u0, float du,
                                              float v0, float v1) SHZ_NOEXCEPT {
    size_t c;
    float u = u0;

    if (cols < 2u) return;
    SHZ_DCE_ASSERT_ALIGNED(row0, 4);
    SHZ_DCE_ASSERT_ALIGNED(row1, 4);
    for (c = 0u; c + 1u < cols; c++) {
        const shz_dce_sqsend_mvtx_t *a = &row0[c];
        const shz_dce_sqsend_mvtx_t *b = &row1[c];
        shz_dce_sqsend_ref_emit(r, SHZ_DCE_SQSEND_CMD_VTX, a->x, a->y, a->iw, u, v0, a->argb);
        shz_dce_sqsend_ref_emit(r, SHZ_DCE_SQSEND_CMD_VTX, b->x, b->y, b->iw, u, v1, b->argb);
        u += du;
    }
    {
        const shz_dce_sqsend_mvtx_t *a = &row0[cols - 1u];
        const shz_dce_sqsend_mvtx_t *b = &row1[cols - 1u];
        shz_dce_sqsend_ref_emit(r, SHZ_DCE_SQSEND_CMD_VTX, a->x, a->y, a->iw, u, v0, a->argb);
        shz_dce_sqsend_ref_emit(r, SHZ_DCE_SQSEND_CMD_EOL, b->x, b->y, b->iw, u, v1, b->argb);
    }
}

/** \brief The references of the defaults (shz_dce_sqsend_ground, _model, _model_batch): the
    words those send, for SHZ_DCE_SQSEND_STAMP as this build sets it. */
#if SHZ_DCE_SQSEND_STAMP
#define shz_dce_sqsend_ground_ref      shz_dce_sqsend_ground_fmovd_ref
#define shz_dce_sqsend_model_ref       shz_dce_sqsend_model_fmovd_ref
#define shz_dce_sqsend_model_batch_ref shz_dce_sqsend_model_batch_fmovd_ref
#else
#define shz_dce_sqsend_ground_ref      shz_dce_sqsend_ground_pass_ref
#define shz_dce_sqsend_model_ref       shz_dce_sqsend_model_pass_ref
#define shz_dce_sqsend_model_batch_ref shz_dce_sqsend_model_batch_pass_ref
#endif

/* ---- Dreamcast direct SQ0/SQ1 ping-pong path ------------------------------------------ */

#ifdef _arch_dreamcast
#include <dc/pvr.h>
#include <dc/sq.h>

/* ---- What every asm sender shares ----------------------------------------------------------

   FPSCR. GCC gives an asm statement no FPU mode (sh_mode_needed: FP_MODE_NONE), so an inlined
   sender can begin with FPSCR.PR = 1 when the last FPU instruction before it was a double one: a
   double in the caller, or a uint32_t -> float conversion, which goes through double on the SH-4.
   FSCHG with PR = 1 is undefined (SH-4 software manual, FSCHG) and FADD becomes a double add.
   Every sender with an FPU instruction therefore saves the caller's FPSCR on the stack, clears PR
   and SZ, and loads the saved word back at its end (the FMOV.D senders set SZ with FSCHG after
   that). Cost: 7 instructions in, 1 out, against the 2 FSCHG they replace
   (ESTIMATE, the interpreter's pipeline model, tests/sh4/sqsend_bench.c; figures: wiki/methods/sq-vertex-submit.md),
   once a call, not a vertex. T and U name two scratch registers of the asm.

   Memory. Every sender's asm has a "memory" clobber: it reads the caller's records and indices
   and writes the store queues, which are not operands. Narrow "m" operands typed as the record
   would let GCC delete a store into the same buffer through another type (a uint64_t copy, say)
   made before the call (tests/sh4/sqsend_kernels.c, t_alias_*).

   Alignment directives. GCC's SH back end counts an asm template at 2 bytes a line, and a
   '.align 5' can emit 30, so the literal pool placer could put a constant out of reach ("pcrel
   too far"). Each ';' is a line to GCC and nothing to the assembler: '.align 5' with 15 of them
   is counted at 32 bytes and assembles to the same bytes. */
#define SHZ_DCE_SQSEND_FP_ENTER_(T, U) \
    "sts.l  fpscr, @-r15\n\t"         \
    "sts    fpscr, " T "\n\t"         \
    "mov    #24, " U "\n\t"           \
    "shll16 " U "\n\t"                \
    "or     " U ", " T "\n\t"         \
    "xor    " U ", " T "\n\t"         \
    "lds    " T ", fpscr\n\t"
#define SHZ_DCE_SQSEND_FP_LEAVE_ "lds.l  @r15+, fpscr\n\t"
#define SHZ_DCE_SQSEND_ALIGN32_  ".align 5;;;;;;;;;;;;;;;\n\t"
#define SHZ_DCE_SQSEND_ALIGN4_   ".align 2;\n\t"

/** \brief Load KallistiOS's active store-queue address into a register once per run.
    Call inside pvr_list_begin()..pvr_list_end() after sending the polygon header, in a list that
    is NOT a vertex-DMA list: KallistiOS points the store queues at the tile accelerator (QACR0 =
    QACR1 = 0x10, sq_lock(PVR_TA_INPUT), pvr_scene.c) only for a direct list. In a DMA list the
    queues still name whatever the last store-queue user set (a texture upload: video memory), and
    the senders' vertices go there. A debug build checks both registers here (define
    SHZ_DCE_SQSEND_NO_QACR_CHECK where they cannot be read: the interpreter tests). */
SHZ_FORCE_INLINE uint32_t shz_dce_sqsend_begin(void) SHZ_NOEXCEPT {
#if !defined(NDEBUG) && !defined(SHZ_DCE_SQSEND_NO_QACR_CHECK)
    assert((*(volatile uint32_t *)(uintptr_t)0xff000038u & 0x1cu) == 0x10u);
    assert((*(volatile uint32_t *)(uintptr_t)0xff00003cu & 0x1cu) == 0x10u);
#endif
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
    Console: one console, one run each of three tests; figures: wiki/methods/sq-vertex-submit.md. */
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
    Console: one console, one run each of three tests; figures: wiki/methods/sq-vertex-submit.md. */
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
    PREF per vertex; zero stack spills). FPSCR: any mode on entry, the caller's on exit.
    Alignment: row0, row1 MUST be 8-byte aligned.
    Error bound: none. Bit-identical to shz_dce_sqsend_ground_fmovd_ref (command word stamped,
    oargb as the record holds it): YES by execution in the interpreter; console NOT RUN. */
SHZ_FORCE_INLINE uint32_t shz_dce_sqsend_ground_fmovd(uint32_t sq,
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
        uint32_t t = 0u, u = 0u;

        SHZ_PREFETCH(r0);
        SHZ_PREFETCH(r1);
        asm volatile(
            SHZ_DCE_SQSEND_FP_ENTER_("%[t]", "%[u]")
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
            SHZ_DCE_SQSEND_FP_LEAVE_
            : [r0] "+&r" (r0), [r1] "+&r" (r1), [pf0] "+&r" (pf0), [pf1] "+&r" (pf1),
              [n] "+&r" (n), [sq0] "+&r" (sq0), [sq1] "+&r" (sq1), [t] "=&r" (t), [u] "=&r" (u)
            : [vtx] "r" (cmd_vtx), [eol] "r" (cmd_eol)
            : "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7", "t", "memory"
        );
        return sq1;
    }
}

/** \brief Stream an indexed model strip from 32-byte PVR-aligned records (shz_dce_sqsend_rec_t)
    using SH-4 FSCHG 64-bit pairwise FMOV.D loads and pre-decrement SQ0/SQ1 stores, the command
    word stamped. FPSCR: any mode on entry, the caller's on exit.
    Alignment: verts MUST be 8-byte aligned; idx 2-byte aligned.
    Error bound: none. Bit-identical to shz_dce_sqsend_model_fmovd_ref: YES by execution in the
    interpreter; console NOT RUN. */
SHZ_FORCE_INLINE uint32_t shz_dce_sqsend_model_fmovd(uint32_t sq,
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
            SHZ_DCE_SQSEND_FP_ENTER_("%[tmp]", "%[p]")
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
            SHZ_DCE_SQSEND_FP_LEAVE_
            : [ip] "+&r" (ip), [n] "+&r" (n), [sq] "+&r" (sq),
              [p] "=&r" (p), [tmp] "=&r" (tmp)
            : [verts] "r" (verts), [vtx] "r" (cmd_vtx), [eol] "r" (cmd_eol), [tog] "r" (toggle)
            : "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7", "t", "memory"
        );
        return sq;
    }
}

/* The ground _swp template: SA and SB are the stamp stores of vertex A (row0) and B (row1), ""
   for the pass-through form. */
#define SHZ_DCE_SQSEND_GROUND_SWP_ASM_(SA, SB)                                   \
            SHZ_DCE_SQSEND_FP_ENTER_("%[t]", "%[u]")                             \
            "fschg\n\t"                                                          \
            /* Prologue: prime A0 into dr0..dr6 */                               \
            "fmov   @%[r0]+, dr0\n\t"                                            \
            "fmov   @%[r0]+, dr2\n\t"                                            \
            "fmov   @%[r0]+, dr4\n\t"                                            \
            "fmov   @%[r0]+, dr6\n\t"                                            \
            SHZ_DCE_SQSEND_ALIGN32_                                              \
            "1:\n\t"                                                             \
            /* Load B[c] into dr8..dr14 while advancing both SQ pointers */      \
            "fmov   @%[r1]+, dr8\n\t"                                            \
            "add    #32, %[sq0]\n\t"                                             \
            "fmov   @%[r1]+, dr10\n\t"                                           \
            "add    #32, %[sq1]\n\t"                                             \
            "fmov   @%[r1]+, dr12\n\t"                                           \
            "fmov   @%[r1]+, dr14\n\t"                                           \
            /* Store A[c] -> SQ0 & fire SQ0 */                                   \
            "fmov   dr6, @-%[sq0]\n\t"                                           \
            "fmov   dr4, @-%[sq0]\n\t"                                           \
            "fmov   dr2, @-%[sq0]\n\t"                                           \
            "fmov   dr0, @-%[sq0]\n\t"                                           \
            SA                                                                   \
            "pref   @%[sq0]\n\t"                                                 \
            /* Prefetch row0[c+2] & load A[c+1] into dr0..dr6 */                 \
            "pref   @%[pf0]\n\t"                                                 \
            "fmov   @%[r0]+, dr0\n\t"                                            \
            "add    #32, %[pf0]\n\t"                                             \
            "fmov   @%[r0]+, dr2\n\t"                                            \
            "fmov   @%[r0]+, dr4\n\t"                                            \
            "fmov   @%[r0]+, dr6\n\t"                                            \
            /* Store B[c] -> SQ1, prefetch row1[c+2], fire SQ1 in the delay slot */ \
            "fmov   dr14, @-%[sq1]\n\t"                                          \
            "fmov   dr12, @-%[sq1]\n\t"                                          \
            "pref   @%[pf1]\n\t"                                                 \
            "dt     %[n]\n\t"                                                    \
            "fmov   dr10, @-%[sq1]\n\t"                                          \
            "add    #32, %[pf1]\n\t"                                             \
            "fmov   dr8, @-%[sq1]\n\t"                                           \
            SB                                                                   \
            "bf/s   1b\n\t"                                                      \
            "pref   @%[sq1]\n\t"                                                 \
            /* Epilogue: A[last] is in dr0..dr6; load B[last], flush both, EOL */ \
            "fmov   @%[r1]+, dr8\n\t"                                            \
            "add    #32, %[sq0]\n\t"                                             \
            "fmov   @%[r1]+, dr10\n\t"                                           \
            "add    #32, %[sq1]\n\t"                                             \
            "fmov   @%[r1]+, dr12\n\t"                                           \
            "fmov   @%[r1]+, dr14\n\t"                                           \
            "fmov   dr6, @-%[sq0]\n\t"                                           \
            "fmov   dr4, @-%[sq0]\n\t"                                           \
            "fmov   dr2, @-%[sq0]\n\t"                                           \
            "fmov   dr0, @-%[sq0]\n\t"                                           \
            SA                                                                   \
            "pref   @%[sq0]\n\t"                                                 \
            "fmov   dr14, @-%[sq1]\n\t"                                          \
            "fmov   dr12, @-%[sq1]\n\t"                                          \
            "fmov   dr10, @-%[sq1]\n\t"                                          \
            "fmov   dr8, @-%[sq1]\n\t"                                           \
            "mov.l  %[eol], @%[sq1]\n\t"                                         \
            "pref   @%[sq1]\n\t"                                                 \
            SHZ_DCE_SQSEND_FP_LEAVE_

/** \brief Software-pipelined FSCHG FMOV.D ground strip sender (v2, the default when
    SHZ_DCE_SQSEND_STAMP is 0): two vertices in flight (dr0..dr6 = vertex A, dr8..dr14 = vertex B).
    - 10 LS slots a vertex (4 loads, 4 stores, a source PREF, a queue PREF): an issue count, not
      a time (ESTIMATE from a hand schedule from the SH7750 tables, which the interpreter
      agrees with; figures: wiki/methods/sh4zam-rule.md, section 5). The console's time a vertex in every store-queue run measured
      so far is set by the tile accelerator's intake, not by this loop.
    - The two queues are flushed a few cycles apart (ESTIMATE); every register stored was
      loaded well before.
    - Inputs: the records' own flags words are SENT (pass-through); only the strip's last vertex
      gets PVR_CMD_VERTEX_EOL. A record whose word is not PVR_CMD_VERTEX is wrong output, and 0 ends
      the TA's list (see SHZ_DCE_SQSEND_STAMP). oargb is sent as the record holds it.
    - FPSCR: any mode on entry; the caller's mode on exit. XMTRX is not touched; fr0..fr15
      are clobbered (GCC saves fr12..fr15 round it).
    Alignment: row0, row1 MUST be 8-byte aligned (the record type is 32-aligned).
    Error bound: none. Bit-identical to shz_dce_sqsend_ground_pass_ref: YES by execution in the
    interpreter (tests/sh4/sqsend_check.c, four builds); console byte check NOT RUN. */
SHZ_FORCE_INLINE uint32_t shz_dce_sqsend_ground_fmovd_swp(uint32_t sq,
                                                          const shz_dce_sqsend_rec_t *row0,
                                                          const shz_dce_sqsend_rec_t *row1,
                                                          size_t cols) SHZ_NOEXCEPT {
    if (cols < 2u) return sq;
    SHZ_DCE_ASSERT_ALIGNED(row0, 8);
    SHZ_DCE_ASSERT_ALIGNED(row1, 8);
    {
        const shz_dce_sqsend_rec_t *r0 = row0;
        const shz_dce_sqsend_rec_t *r1 = row1;
        const shz_dce_sqsend_rec_t *pf0 = row0 + 2;
        const shz_dce_sqsend_rec_t *pf1 = row1 + 2;
        size_t n = cols - 1u;
        uint32_t sq0 = sq ^ 32u;
        uint32_t sq1 = sq;
        const uint32_t cmd_eol = PVR_CMD_VERTEX_EOL;

        uint32_t t = 0u, u = 0u;

        SHZ_PREFETCH(r0);
        SHZ_PREFETCH(r1);
        SHZ_PREFETCH(r0 + 1);
        SHZ_PREFETCH(r1 + 1);
        asm volatile(
            SHZ_DCE_SQSEND_GROUND_SWP_ASM_("", "")
            : [r0] "+&r" (r0), [r1] "+&r" (r1), [pf0] "+&r" (pf0), [pf1] "+&r" (pf1),
              [n] "+&r" (n), [sq0] "+&r" (sq0), [sq1] "+&r" (sq1), [t] "=&r" (t), [u] "=&r" (u)
            : [eol] "r" (cmd_eol)
            : "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7",
              "fr8", "fr9", "fr10", "fr11", "fr12", "fr13", "fr14", "fr15", "t", "memory"
        );
        return sq1;
    }
}

/** \brief shz_dce_sqsend_ground_fmovd_swp with the command word STAMPED: one more store a
    vertex (mov.l PVR_CMD_VERTEX over the record's flags word, before its flush), so the records'
    own flags words are never sent and a zeroed one cannot end the list. Same loads, same flushes;
    11 LS slots a vertex against 10 (ESTIMATE). C reference: shz_dce_sqsend_ground_fmovd_ref.
    Its cost against the pass-through form is what the console A/B measures (NOT RUN). */
SHZ_FORCE_INLINE uint32_t shz_dce_sqsend_ground_fmovd_swp_stamp(uint32_t sq,
                                                                const shz_dce_sqsend_rec_t *row0,
                                                                const shz_dce_sqsend_rec_t *row1,
                                                                size_t cols) SHZ_NOEXCEPT {
    if (cols < 2u) return sq;
    SHZ_DCE_ASSERT_ALIGNED(row0, 8);
    SHZ_DCE_ASSERT_ALIGNED(row1, 8);
    {
        const shz_dce_sqsend_rec_t *r0 = row0;
        const shz_dce_sqsend_rec_t *r1 = row1;
        const shz_dce_sqsend_rec_t *pf0 = row0 + 2;
        const shz_dce_sqsend_rec_t *pf1 = row1 + 2;
        size_t n = cols - 1u;
        uint32_t sq0 = sq ^ 32u;
        uint32_t sq1 = sq;
        const uint32_t cmd_vtx = PVR_CMD_VERTEX;
        const uint32_t cmd_eol = PVR_CMD_VERTEX_EOL;
        uint32_t t = 0u, u = 0u;

        SHZ_PREFETCH(r0);
        SHZ_PREFETCH(r1);
        SHZ_PREFETCH(r0 + 1);
        SHZ_PREFETCH(r1 + 1);
        asm volatile(
            SHZ_DCE_SQSEND_GROUND_SWP_ASM_("mov.l  %[vtx], @%[sq0]\n\t", "mov.l  %[vtx], @%[sq1]\n\t")
            : [r0] "+&r" (r0), [r1] "+&r" (r1), [pf0] "+&r" (pf0), [pf1] "+&r" (pf1),
              [n] "+&r" (n), [sq0] "+&r" (sq0), [sq1] "+&r" (sq1), [t] "=&r" (t), [u] "=&r" (u)
            : [vtx] "r" (cmd_vtx), [eol] "r" (cmd_eol)
            : "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7",
              "fr8", "fr9", "fr10", "fr11", "fr12", "fr13", "fr14", "fr15", "t", "memory"
        );
        return sq1;
    }
}

/** \brief The ground _swp schedule on the SH-4's back FP bank (xd0..xd14): the same 10 LS slots a
    vertex (ESTIMATE) as shz_dce_sqsend_ground_fmovd_swp, no front FP register clobbered (no
    fr12..fr15 saves in the caller). The ground kernel of the console runs' "FMOV.D v2 SWP"
    rows (wiki/methods/sq-vertex-submit.md), which is not the default.
    WARNING: CLOBBERS XMTRX (back FP bank xf0..xf15), which GCC is not told. Reload XMTRX before
    any later ftrv. Flags pass-through as in _swp. FPSCR: any mode on entry, the caller's on exit.
    Alignment: row0, row1 MUST be 8-byte aligned.
    Error bound: none. Bit-identical to shz_dce_sqsend_ground_pass_ref: YES by execution in the
    interpreter; console byte check NOT RUN. */
SHZ_FORCE_INLINE uint32_t shz_dce_sqsend_ground_fmovd_swp_xmtrx(uint32_t sq,
                                                                const shz_dce_sqsend_rec_t *row0,
                                                                const shz_dce_sqsend_rec_t *row1,
                                                                size_t cols) SHZ_NOEXCEPT {
    if (cols < 2u) return sq;
    SHZ_DCE_ASSERT_ALIGNED(row0, 8);
    SHZ_DCE_ASSERT_ALIGNED(row1, 8);
    {
        const shz_dce_sqsend_rec_t *r0 = row0;
        const shz_dce_sqsend_rec_t *r1 = row1;
        const shz_dce_sqsend_rec_t *pf0 = row0 + 2;
        const shz_dce_sqsend_rec_t *pf1 = row1 + 2;
        size_t n = cols - 1u;
        uint32_t sq0 = sq ^ 32u;
        uint32_t sq1 = sq;
        const uint32_t cmd_eol = PVR_CMD_VERTEX_EOL;
        uint32_t t = 0u, u = 0u;

        SHZ_PREFETCH(r0);
        SHZ_PREFETCH(r1);
        SHZ_PREFETCH(r0 + 1);
        SHZ_PREFETCH(r1 + 1);
        asm volatile(
            SHZ_DCE_SQSEND_FP_ENTER_("%[t]", "%[u]")
            "fschg\n\t"
            "fmov   @%[r0]+, xd0\n\t"
            "fmov   @%[r0]+, xd2\n\t"
            "fmov   @%[r0]+, xd4\n\t"
            "fmov   @%[r0]+, xd6\n\t"
            SHZ_DCE_SQSEND_ALIGN32_
            "1:\n\t"
            "fmov   @%[r1]+, xd8\n\t"
            "add    #32, %[sq0]\n\t"
            "fmov   @%[r1]+, xd10\n\t"
            "add    #32, %[sq1]\n\t"
            "fmov   @%[r1]+, xd12\n\t"
            "fmov   @%[r1]+, xd14\n\t"
            "fmov   xd6, @-%[sq0]\n\t"
            "fmov   xd4, @-%[sq0]\n\t"
            "fmov   xd2, @-%[sq0]\n\t"
            "fmov   xd0, @-%[sq0]\n\t"
            "pref   @%[sq0]\n\t"
            "pref   @%[pf0]\n\t"
            "fmov   @%[r0]+, xd0\n\t"
            "add    #32, %[pf0]\n\t"
            "fmov   @%[r0]+, xd2\n\t"
            "fmov   @%[r0]+, xd4\n\t"
            "fmov   @%[r0]+, xd6\n\t"
            "fmov   xd14, @-%[sq1]\n\t"
            "fmov   xd12, @-%[sq1]\n\t"
            "pref   @%[pf1]\n\t"
            "dt     %[n]\n\t"
            "fmov   xd10, @-%[sq1]\n\t"
            "add    #32, %[pf1]\n\t"
            "fmov   xd8, @-%[sq1]\n\t"
            "bf/s   1b\n\t"
            "pref   @%[sq1]\n\t"
            "fmov   @%[r1]+, xd8\n\t"
            "add    #32, %[sq0]\n\t"
            "fmov   @%[r1]+, xd10\n\t"
            "add    #32, %[sq1]\n\t"
            "fmov   @%[r1]+, xd12\n\t"
            "fmov   @%[r1]+, xd14\n\t"
            "fmov   xd6, @-%[sq0]\n\t"
            "fmov   xd4, @-%[sq0]\n\t"
            "fmov   xd2, @-%[sq0]\n\t"
            "fmov   xd0, @-%[sq0]\n\t"
            "pref   @%[sq0]\n\t"
            "fmov   xd14, @-%[sq1]\n\t"
            "fmov   xd12, @-%[sq1]\n\t"
            "fmov   xd10, @-%[sq1]\n\t"
            "fmov   xd8, @-%[sq1]\n\t"
            "mov.l  %[eol], @%[sq1]\n\t"
            "pref   @%[sq1]\n\t"
            SHZ_DCE_SQSEND_FP_LEAVE_
            : [r0] "+&r" (r0), [r1] "+&r" (r1), [pf0] "+&r" (pf0), [pf1] "+&r" (pf1),
              [n] "+&r" (n), [sq0] "+&r" (sq0), [sq1] "+&r" (sq1), [t] "=&r" (t), [u] "=&r" (u)
            : [eol] "r" (cmd_eol)
            : "t", "memory"
        );
        return sq1;
    }
}

/* The model batch template: SB is the stamp store of each vertex but a strip's last, "" for the
   pass-through form. */
#define SHZ_DCE_SQSEND_MODEL_BATCH_ASM_(SB)                                      \
            SHZ_DCE_SQSEND_FP_ENTER_("%[tmp]", "%[pnxt]")                        \
            "fschg\n\t"                                                          \
            SHZ_DCE_SQSEND_ALIGN32_                                              \
            "2:\n\t"                                                             \
            /* Prime first vertex pointer pcur = verts + (idx[0] << 5) */        \
            "mov.w  @%[ip]+, %[tmp]\n\t"                                         \
            "mov    %[verts], %[pcur]\n\t"                                       \
            "mov    %[inner], %[n]\n\t"                                          \
            "extu.w %[tmp], %[tmp]\n\t"                                          \
            "shll2  %[tmp]\n\t"                                                  \
            "shll2  %[tmp]\n\t"                                                  \
            "shll   %[tmp]\n\t"                                                  \
            "add    %[tmp], %[pcur]\n\t"                                         \
            "pref   @%[pcur]\n\t"                                                \
            SHZ_DCE_SQSEND_ALIGN4_                                               \
            "1:\n\t"                                                             \
            /* add #64 then four pre-decrement pairs: +32 net, the other queue */ \
            "mov.w  @%[ip]+, %[tmp]\n\t"                                         \
            "add    #64, %[sq]\n\t"                                              \
            "fmov   @%[pcur]+, dr0\n\t"                                          \
            "fmov   @%[pcur]+, dr2\n\t"                                          \
            "extu.w %[tmp], %[tmp]\n\t"                                          \
            "fmov   @%[pcur]+, dr4\n\t"                                          \
            "shll2  %[tmp]\n\t"                                                  \
            "fmov   @%[pcur]+, dr6\n\t"                                          \
            "shll2  %[tmp]\n\t"                                                  \
            "shll   %[tmp]\n\t"                                                  \
            "mov    %[verts], %[pnxt]\n\t"                                       \
            "fmov   dr6, @-%[sq]\n\t"                                            \
            "add    %[tmp], %[pnxt]\n\t"                                         \
            "pref   @%[pnxt]\n\t"                                                \
            "mov    %[pnxt], %[pcur]\n\t"                                        \
            "fmov   dr4, @-%[sq]\n\t"                                            \
            "fmov   dr2, @-%[sq]\n\t"                                            \
            "dt     %[n]\n\t"                                                    \
            "fmov   dr0, @-%[sq]\n\t"                                            \
            SB                                                                   \
            "bf/s   1b\n\t"                                                      \
            "pref   @%[sq]\n\t"                                                  \
            /* Peeled final vertex (already prefetched in pcur): EOL */          \
            "fmov   @%[pcur]+, dr0\n\t"                                          \
            "add    #64, %[sq]\n\t"                                              \
            "fmov   @%[pcur]+, dr2\n\t"                                          \
            "fmov   @%[pcur]+, dr4\n\t"                                          \
            "fmov   @%[pcur]+, dr6\n\t"                                          \
            "dt     %[s]\n\t"                                                    \
            "fmov   dr6, @-%[sq]\n\t"                                            \
            "fmov   dr4, @-%[sq]\n\t"                                            \
            "fmov   dr2, @-%[sq]\n\t"                                            \
            "fmov   dr0, @-%[sq]\n\t"                                            \
            "mov.l  %[eol], @%[sq]\n\t"                                          \
            "bf/s   2b\n\t"                                                      \
            "pref   @%[sq]\n\t"                                                  \
            SHZ_DCE_SQSEND_FP_LEAVE_

/** \brief Software-pipelined FSCHG FMOV.D indexed model strip-batch sender (v2, the default
    behind shz_dce_sqsend_model and shz_dce_sqsend_model_batch when SHZ_DCE_SQSEND_STAMP is 0):
    - one FPSCR set-up for all nstrips strips; the next vertex's index decode and prefetch in the
      EX / MT slots of this vertex's stores: 11 LS slots a vertex (ESTIMATE; an issue
      count, not a time: see shz_dce_sqsend_ground_fmovd_swp; figures: wiki/methods/sh4zam-rule.md, section 5).
    - Inputs: each record's own flags word is SENT (pass-through); a strip's last vertex gets
      PVR_CMD_VERTEX_EOL. oargb as the record holds it.
    - The queue address marches 32 bytes a vertex within a call (the return value is folded back
      to H'E0000000 or H'E0000020): keep a call under 262,144 vertices, or the address leaves the
      tile accelerator's 8 MB input window.
    - FPSCR: any mode on entry, the caller's on exit. Clobbers fr0..fr7.
    Alignment: verts 8-byte aligned; idx 2-byte aligned; slen >= 3.
    Error bound: none. Bit-identical to shz_dce_sqsend_model_batch_pass_ref: YES by execution in the
    interpreter; console byte check NOT RUN. */
SHZ_FORCE_INLINE uint32_t shz_dce_sqsend_model_batch_fmovd_swp(uint32_t sq,
                                                               const shz_dce_sqsend_rec_t *verts,
                                                               const uint16_t *idx,
                                                               size_t nstrips,
                                                               size_t slen) SHZ_NOEXCEPT {
    if (!nstrips || slen < 3u) return sq;
    SHZ_DCE_ASSERT_ALIGNED(verts, 8);
    SHZ_DCE_ASSERT_ALIGNED(idx, 2);
    {
        const uint16_t *ip = idx;
        size_t s = nstrips;
        const size_t inner = slen - 1u;
        const uint32_t cmd_eol = PVR_CMD_VERTEX_EOL;
        uint32_t sq_run = sq;
        uintptr_t pcur = 0u, pnxt = 0u;
        uint32_t tmp = 0u;
        size_t n = 0u;

        asm volatile(
            SHZ_DCE_SQSEND_MODEL_BATCH_ASM_("")
            : [ip] "+&r" (ip), [s] "+&r" (s), [sq] "+&r" (sq_run),
              [pcur] "=&r" (pcur), [pnxt] "=&r" (pnxt), [tmp] "=&r" (tmp), [n] "=&r" (n)
            : [verts] "r" (verts), [inner] "r" (inner), [eol] "r" (cmd_eol)
            : "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7", "t", "memory"
        );
        return (uint32_t)(0xe0000000u | (sq_run & 32u));
    }
}

/** \brief shz_dce_sqsend_model_batch_fmovd_swp with the command word STAMPED: one more
    store a vertex (mov.l PVR_CMD_VERTEX before the flush), so no record's flags word is sent.
    12 LS slots a vertex against 11 (ESTIMATE). C reference: shz_dce_sqsend_model_batch_fmovd_ref.
    The console A/B against the pass-through form is NOT RUN. */
SHZ_FORCE_INLINE uint32_t shz_dce_sqsend_model_batch_fmovd_swp_stamp(uint32_t sq,
                                                                     const shz_dce_sqsend_rec_t *verts,
                                                                     const uint16_t *idx,
                                                                     size_t nstrips,
                                                                     size_t slen) SHZ_NOEXCEPT {
    if (!nstrips || slen < 3u) return sq;
    SHZ_DCE_ASSERT_ALIGNED(verts, 8);
    SHZ_DCE_ASSERT_ALIGNED(idx, 2);
    {
        const uint16_t *ip = idx;
        size_t s = nstrips;
        const size_t inner = slen - 1u;
        const uint32_t cmd_vtx = PVR_CMD_VERTEX;
        const uint32_t cmd_eol = PVR_CMD_VERTEX_EOL;
        uint32_t sq_run = sq;
        uintptr_t pcur = 0u, pnxt = 0u;
        uint32_t tmp = 0u;
        size_t n = 0u;

        asm volatile(
            SHZ_DCE_SQSEND_MODEL_BATCH_ASM_("mov.l  %[vtx], @%[sq]\n\t")
            : [ip] "+&r" (ip), [s] "+&r" (s), [sq] "+&r" (sq_run),
              [pcur] "=&r" (pcur), [pnxt] "=&r" (pnxt), [tmp] "=&r" (tmp), [n] "=&r" (n)
            : [verts] "r" (verts), [inner] "r" (inner), [vtx] "r" (cmd_vtx), [eol] "r" (cmd_eol)
            : "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7", "t", "memory"
        );
        return (uint32_t)(0xe0000000u | (sq_run & 32u));
    }
}

/** \brief Zen 16-byte -> 32-byte indexed untextured model strip-batch SQ sender:
    - Reads 16-byte shz_dce_sqsend_mvtx_t ({x, y, iw, argb}): HALF the cold DRAM read
      bandwidth and HALF the OC footprint vs 32-byte PVR records (2 vertices per 32 B cache line).
    - Pure integer GP pipeline: ZERO fschg, ZERO FP/XMTRX clobbers, a "memory" clobber.
    - A hand count of cycles a vertex (12 LS slots, EX/MT/BR dual-issued, 0 load-use stalls,
      a gap between pref @sq and next SQ write): ESTIMATE, not a measurement (figures: wiki/methods/sh4zam-rule.md, section 5).
    - Pre-zeroes unused u/v/oargb (+16/+20/+28) in SQ0 & SQ1 once per batch; stamps flags, x, y,
      iw, argb on every vertex (EOL on the peeled final vertex of each strip).
    Alignment: verts 4-byte aligned (16-byte recommended); idx 2-byte aligned; slen >= 3.
    Error bound: none. Bit-identical to shz_dce_sqsend_model_batch_16b_ref: YES by execution in the
    interpreter (store queues that keep their contents, as the SH7750's do); console byte check NOT
    RUN. */
SHZ_FORCE_INLINE uint32_t shz_dce_sqsend_model_batch_16b_swp(uint32_t sq,
                                                             const shz_dce_sqsend_mvtx_t *verts,
                                                             const uint16_t *idx,
                                                             size_t nstrips,
                                                             size_t slen) SHZ_NOEXCEPT {
    if (!nstrips || slen < 3u) return sq;
    SHZ_DCE_ASSERT_ALIGNED(verts, 4);
    SHZ_DCE_ASSERT_ALIGNED(idx, 2);
    {
        volatile uint32_t *sq0_p = (volatile uint32_t *)(uintptr_t)0xe0000000u;
        volatile uint32_t *sq1_p = (volatile uint32_t *)(uintptr_t)0xe0000020u;
        const uint16_t *ip = idx;
        size_t s = nstrips;
        const uint32_t cfg[2] = { (uint32_t)(slen - 1u), PVR_CMD_VERTEX_EOL };
        const uint32_t cmd_vtx = PVR_CMD_VERTEX;
        uint32_t sq_run = sq;
        uintptr_t pcur = 0u, pnxt = 0u;
        uint32_t tmp = 0u, v0 = 0u, v1 = 0u;
        size_t n = 0u;

        /* Pre-seed unused u, v, oargb latches in SQ0 & SQ1 once per batch (persist across PREF). */
        sq0_p[4] = 0u; sq0_p[5] = 0u; sq0_p[7] = 0u;
        sq1_p[4] = 0u; sq1_p[5] = 0u; sq1_p[7] = 0u;

        asm volatile(
            SHZ_DCE_SQSEND_ALIGN32_
            "2:\n\t"
            /* Prime first vertex pointer pcur = verts + (idx[0] << 4) */
            "mov.w  @%[ip]+, %[tmp]\n\t"
            "mov    %[verts], %[pcur]\n\t"
            "mov.l  @%[cfg], %[n]\n\t"
            "extu.w %[tmp], %[tmp]\n\t"
            "shll2  %[tmp]\n\t"
            "shll2  %[tmp]\n\t"
            "add    %[tmp], %[pcur]\n\t"
            "pref   @%[pcur]\n\t"
            SHZ_DCE_SQSEND_ALIGN4_
            "1:\n\t"
            /* 12-cycle / 12-LS-slot Zen 16B->32B loop (12 GP regs, 0 FP, 0 fschg):
               cyc 0: mov.w  + add #32,sq      cyc 6: pref @pnxt + dt n
               cyc 1: ld x   + mov verts,pnxt  cyc 7: st argb @(24,sq)
               cyc 2: ld y   + extu.w          cyc 8: st iw   + mov pnxt,pcur
               cyc 3: st x   + shll2           cyc 9: st y
               cyc 4: ld iw  + shll2           cyc 10: st vtx + bf/s 1b
               cyc 5: ld argb+ add tmp,pnxt    cyc 11: pref @sq (delay slot) */
            "mov.w  @%[ip]+, %[tmp]\n\t"
            "add    #32, %[sq]\n\t"
            "mov.l  @%[pcur]+, %[v0]\n\t"
            "mov    %[verts], %[pnxt]\n\t"
            "mov.l  @%[pcur]+, %[v1]\n\t"
            "extu.w %[tmp], %[tmp]\n\t"
            "mov.l  %[v0], @(4, %[sq])\n\t"
            "shll2  %[tmp]\n\t"
            "mov.l  @%[pcur]+, %[v0]\n\t"
            "shll2  %[tmp]\n\t"
            "mov.l  @%[pcur], %[pcur]\n\t"
            "add    %[tmp], %[pnxt]\n\t"
            "pref   @%[pnxt]\n\t"
            "dt     %[n]\n\t"
            "mov.l  %[pcur], @(24, %[sq])\n\t"
            "mov.l  %[v0], @(12, %[sq])\n\t"
            "mov    %[pnxt], %[pcur]\n\t"
            "mov.l  %[v1], @(8, %[sq])\n\t"
            "mov.l  %[vtx], @%[sq]\n\t"
            "bf/s   1b\n\t"
            "pref   @%[sq]\n\t"
            /* Peeled final vertex (already prefetched in pcur): stamp EOL */
            "mov.l  @%[pcur]+, %[v0]\n\t"
            "add    #32, %[sq]\n\t"
            "mov.l  @%[pcur]+, %[v1]\n\t"
            "mov.l  %[v0], @(4, %[sq])\n\t"
            "mov.l  @%[pcur]+, %[v0]\n\t"
            "mov.l  @%[pcur], %[pcur]\n\t"
            "mov.l  @(4, %[cfg]), %[tmp]\n\t"
            "mov.l  %[v1], @(8, %[sq])\n\t"
            "mov.l  %[v0], @(12, %[sq])\n\t"
            "dt     %[s]\n\t"
            "mov.l  %[pcur], @(24, %[sq])\n\t"
            "mov.l  %[tmp], @%[sq]\n\t"
            "bf/s   2b\n\t"
            "pref   @%[sq]\n\t"
            : [ip] "+&r" (ip), [s] "+&r" (s), [sq] "+&r" (sq_run),
              [pcur] "=&r" (pcur), [pnxt] "=&r" (pnxt), [tmp] "=&r" (tmp), [n] "=&r" (n),
              [v0] "=&r" (v0), [v1] "=&r" (v1)
            : [verts] "r" (verts), [cfg] "r" (cfg), [vtx] "r" (cmd_vtx)
            : "t", "memory"
        );
        return (uint32_t)(0xe0000000u | (sq_run & 32u));
    }
}

/** \brief Zen 16-byte -> 32-byte indexed untextured model strip-batch SQ sender with 2-vertex-ahead
    prefetch (~24-cycle lead distance):
    - The same hand count of cycles a vertex (ESTIMATE; 0 fschg, 0 FP/XMTRX clobbers, 13 GP
      regs, 0 stack spills) as shz_dce_sqsend_model_batch_16b_swp.
    - 2-stage pointer pipeline (pcur -> pnxt -> pnxt2) fires pref @pnxt2 two full vertices ahead
      with ZERO extra mov.w and ZERO idx over-read (peels final 2 vertices per strip).
    Alignment: verts 4-byte aligned (16-byte recommended); idx 2-byte aligned; slen >= 3.
    Error bound: none. Bit-identical to shz_dce_sqsend_model_batch_16b_ref: YES by execution in the
    interpreter; console byte check NOT RUN. */
SHZ_FORCE_INLINE uint32_t shz_dce_sqsend_model_batch_16b_swp_pf2(uint32_t sq,
                                                                 const shz_dce_sqsend_mvtx_t *verts,
                                                                 const uint16_t *idx,
                                                                 size_t nstrips,
                                                                 size_t slen) SHZ_NOEXCEPT {
    if (!nstrips || slen < 3u) return sq;
    SHZ_DCE_ASSERT_ALIGNED(verts, 4);
    SHZ_DCE_ASSERT_ALIGNED(idx, 2);
    {
        volatile uint32_t *sq0_p = (volatile uint32_t *)(uintptr_t)0xe0000000u;
        volatile uint32_t *sq1_p = (volatile uint32_t *)(uintptr_t)0xe0000020u;
        const uint16_t *ip = idx;
        size_t s = nstrips;
        const uint32_t cfg[2] = { (uint32_t)(slen - 2u), PVR_CMD_VERTEX_EOL };
        const uint32_t cmd_vtx = PVR_CMD_VERTEX;
        uint32_t sq_run = sq;
        uintptr_t pcur = 0u, pnxt = 0u, pnxt2 = 0u;
        uint32_t tmp = 0u, v0 = 0u, v1 = 0u;
        size_t n = 0u;

        sq0_p[4] = 0u; sq0_p[5] = 0u; sq0_p[7] = 0u;
        sq1_p[4] = 0u; sq1_p[5] = 0u; sq1_p[7] = 0u;

        asm volatile(
            SHZ_DCE_SQSEND_ALIGN32_
            "2:\n\t"
            /* Prime pcur = verts + (idx[0] << 4) and pnxt = verts + (idx[1] << 4) */
            "mov.w  @%[ip]+, %[tmp]\n\t"
            "mov    %[verts], %[pcur]\n\t"
            "mov.l  @%[cfg], %[n]\n\t"
            "extu.w %[tmp], %[tmp]\n\t"
            "shll2  %[tmp]\n\t"
            "shll2  %[tmp]\n\t"
            "add    %[tmp], %[pcur]\n\t"
            "pref   @%[pcur]\n\t"
            "mov.w  @%[ip]+, %[tmp]\n\t"
            "mov    %[verts], %[pnxt]\n\t"
            "extu.w %[tmp], %[tmp]\n\t"
            "shll2  %[tmp]\n\t"
            "shll2  %[tmp]\n\t"
            "add    %[tmp], %[pnxt]\n\t"
            "pref   @%[pnxt]\n\t"
            SHZ_DCE_SQSEND_ALIGN4_
            "1:\n\t"
            /* 12-cycle / 12-LS-slot Zen pf=2 loop (13 GP regs, 0 FP, 24-cyc PREF lead):
               cyc 0: mov.w  + add #32,sq      cyc 6: pref @pnxt2 + dt n
               cyc 1: ld x   + mov verts,pnxt2 cyc 7: st argb @(24,sq)
               cyc 2: ld y   + extu.w          cyc 8: st iw   + mov pnxt,pcur
               cyc 3: st x   + shll2           cyc 9: st y    + mov pnxt2,pnxt
               cyc 4: ld iw  + shll2           cyc 10: st vtx + bf/s 1b
               cyc 5: ld argb+ add tmp,pnxt2   cyc 11: pref @sq (delay slot) */
            "mov.w  @%[ip]+, %[tmp]\n\t"
            "add    #32, %[sq]\n\t"
            "mov.l  @%[pcur]+, %[v0]\n\t"
            "mov    %[verts], %[pnxt2]\n\t"
            "mov.l  @%[pcur]+, %[v1]\n\t"
            "extu.w %[tmp], %[tmp]\n\t"
            "mov.l  %[v0], @(4, %[sq])\n\t"
            "shll2  %[tmp]\n\t"
            "mov.l  @%[pcur]+, %[v0]\n\t"
            "shll2  %[tmp]\n\t"
            "mov.l  @%[pcur], %[pcur]\n\t"
            "add    %[tmp], %[pnxt2]\n\t"
            "pref   @%[pnxt2]\n\t"
            "dt     %[n]\n\t"
            "mov.l  %[pcur], @(24, %[sq])\n\t"
            "mov.l  %[v0], @(12, %[sq])\n\t"
            "mov    %[pnxt], %[pcur]\n\t"
            "mov.l  %[v1], @(8, %[sq])\n\t"
            "mov    %[pnxt2], %[pnxt]\n\t"
            "mov.l  %[vtx], @%[sq]\n\t"
            "bf/s   1b\n\t"
            "pref   @%[sq]\n\t"
            /* Peeled vertex slen-2 (pcur, VTX) */
            "mov.l  @%[pcur]+, %[v0]\n\t"
            "add    #32, %[sq]\n\t"
            "mov.l  @%[pcur]+, %[v1]\n\t"
            "mov.l  %[v0], @(4, %[sq])\n\t"
            "mov.l  @%[pcur]+, %[v0]\n\t"
            "mov.l  @%[pcur], %[pcur]\n\t"
            "mov.l  %[vtx], @%[sq]\n\t"
            "mov.l  %[v1], @(8, %[sq])\n\t"
            "mov.l  %[v0], @(12, %[sq])\n\t"
            "mov.l  %[pcur], @(24, %[sq])\n\t"
            "pref   @%[sq]\n\t"
            /* Peeled final vertex slen-1 (pnxt, EOL) */
            "mov.l  @%[pnxt]+, %[v0]\n\t"
            "add    #32, %[sq]\n\t"
            "mov.l  @%[pnxt]+, %[v1]\n\t"
            "mov.l  %[v0], @(4, %[sq])\n\t"
            "mov.l  @%[pnxt]+, %[v0]\n\t"
            "mov.l  @%[pnxt], %[pnxt]\n\t"
            "mov.l  @(4, %[cfg]), %[tmp]\n\t"
            "dt     %[s]\n\t"
            "mov.l  %[v1], @(8, %[sq])\n\t"
            "mov.l  %[v0], @(12, %[sq])\n\t"
            "mov.l  %[pnxt], @(24, %[sq])\n\t"
            "mov.l  %[tmp], @%[sq]\n\t"
            "bf/s   2b\n\t"
            "pref   @%[sq]\n\t"
            : [ip] "+&r" (ip), [s] "+&r" (s), [sq] "+&r" (sq_run),
              [pcur] "=&r" (pcur), [pnxt] "=&r" (pnxt), [pnxt2] "=&r" (pnxt2),
              [tmp] "=&r" (tmp), [n] "=&r" (n), [v0] "=&r" (v0), [v1] "=&r" (v1)
            : [verts] "r" (verts), [cfg] "r" (cfg), [vtx] "r" (cmd_vtx)
            : "t", "memory"
        );
        return (uint32_t)(0xe0000000u | (sq_run & 32u));
    }
}

/** \brief Zen 16-byte regular-grid textured ground strip sender -> 32-byte TA SQ0/SQ1:
    - Reads 16-byte shz_dce_sqsend_mvtx_t ({x, y, iw, argb}): HALF the cold DRAM footprint of
      32-byte records (1.6 KB/row for 100 cols -> shared row stays hot in 16 KB OC -> ~8 B DRAM
      read per emitted vertex, 4x less than linear 32 B pre_g!).
    - Computes u += du live in an FP register (dual-issued FREE with LS); pre-seeds strip-constant
      flags=VTX, v0/v1, and oargb=0 in SQ0 & SQ1 latches once per strip.
    - A hand count of cycles a vertex (22 LS slots / 2 vertices; ESTIMATE; figures: wiki/methods/sh4zam-rule.md, section 5), 0 fschg, 0
      callee-saved FP clobbers, 0 XMTRX clobbers, SQ-flush separation, 64 B-ahead PREF.
      Its FADD runs in single precision whatever the caller's FPSCR.
    Alignment: row0, row1 4-byte aligned (16-byte recommended).
    Error bound: u matches u0 + c*du exactly when du is a power-of-two fraction, <= cols*0.5 ulp
    otherwise. Bit-identical to shz_dce_sqsend_ground_16b_ref (the same float sums): YES by
    execution in the interpreter, a PR = 1 entry included; console byte check NOT RUN. */
SHZ_FORCE_INLINE uint32_t shz_dce_sqsend_ground_16b_swp(uint32_t sq,
                                                        const shz_dce_sqsend_mvtx_t *row0,
                                                        const shz_dce_sqsend_mvtx_t *row1,
                                                        size_t cols,
                                                        float u0, float du,
                                                        float v0, float v1) SHZ_NOEXCEPT {
    if (cols < 2u) return sq;
    SHZ_DCE_ASSERT_ALIGNED(row0, 4);
    SHZ_DCE_ASSERT_ALIGNED(row1, 4);
    {
        uint32_t sq0 = sq ^ 32u;
        uint32_t sq1 = sq;
        volatile uint32_t *p0 = (volatile uint32_t *)(uintptr_t)sq0;
        volatile uint32_t *p1 = (volatile uint32_t *)(uintptr_t)sq1;
        union { float f; uint32_t u; } bv0, bv1;
        const shz_dce_sqsend_mvtx_t *r0p = row0;
        const shz_dce_sqsend_mvtx_t *r1p = row1;
        const shz_dce_sqsend_mvtx_t *pf0 = row0 + 4;
        const shz_dce_sqsend_mvtx_t *pf1 = row1 + 4;
        size_t n = cols - 1u;
        const uint32_t cmd_eol = PVR_CMD_VERTEX_EOL;
        uint32_t off16 = 16u;
        uint32_t t0 = 0u, t1 = 0u, t2 = 0u, t3 = 0u;
        float u = u0;

        bv0.f = v0; bv1.f = v1;
        SHZ_PREFETCH(r0p);
        SHZ_PREFETCH(r1p);
        SHZ_PREFETCH(r0p + 2);
        SHZ_PREFETCH(r1p + 2);
        p0[0] = PVR_CMD_VERTEX; p0[5] = bv0.u; p0[7] = 0u;
        p1[0] = PVR_CMD_VERTEX; p1[5] = bv1.u; p1[7] = 0u;

        asm volatile(
            SHZ_DCE_SQSEND_FP_ENTER_("%[t0]", "%[t1]")
            SHZ_DCE_SQSEND_ALIGN32_
            "1:\n\t"
            /* Load A[c] (16 B) — 4-cycle gap after prev pref @sq1 */
            "mov.l  @%[r0p]+, %[t0]\n\t"
            "mov.l  @%[r0p]+, %[t1]\n\t"
            "mov.l  @%[r0p]+, %[t2]\n\t"
            "mov.l  @%[r0p]+, %[t3]\n\t"
            /* Store A[c] (x, y, iw, u, argb) into SQ0 & fire SQ0 */
            "mov.l  %[t0], @(4, %[sq0])\n\t"
            "mov.l  %[t1], @(8, %[sq0])\n\t"
            "mov.l  %[t2], @(12, %[sq0])\n\t"
            "fmov.s %[u], @(r0, %[sq0])\n\t"
            "mov.l  %[t3], @(24, %[sq0])\n\t"
            "pref   @%[sq0]\n\t"
            /* Prefetch row0[c+4] (64 B ahead) & load B[c] (16 B) — 5-cyc SQ gap! */
            "pref   @%[pf0]\n\t"
            "mov.l  @%[r1p]+, %[t0]\n\t"
            "add    #16, %[pf0]\n\t"
            "mov.l  @%[r1p]+, %[t1]\n\t"
            "mov.l  @%[r1p]+, %[t2]\n\t"
            "mov.l  @%[r1p]+, %[t3]\n\t"
            /* Store B[c] into SQ1, step u += du (FE dual-issued), pref row1[c+4], fire SQ1 */
            "mov.l  %[t0], @(4, %[sq1])\n\t"
            "fmov.s %[u], @(r0, %[sq1])\n\t"
            "mov.l  %[t1], @(8, %[sq1])\n\t"
            "fadd   %[du], %[u]\n\t"
            "pref   @%[pf1]\n\t"
            "dt     %[n]\n\t"
            "mov.l  %[t2], @(12, %[sq1])\n\t"
            "add    #16, %[pf1]\n\t"
            "mov.l  %[t3], @(24, %[sq1])\n\t"
            "bf/s   1b\n\t"
            "pref   @%[sq1]\n\t"
            /* Peeled final column: A[last] (VTX) -> SQ0, B[last] (EOL) -> SQ1 */
            "mov.l  @%[r0p]+, %[t0]\n\t"
            "mov.l  @%[r0p]+, %[t1]\n\t"
            "mov.l  @%[r0p]+, %[t2]\n\t"
            "mov.l  @%[r0p]+, %[t3]\n\t"
            "mov.l  %[t0], @(4, %[sq0])\n\t"
            "mov.l  %[t1], @(8, %[sq0])\n\t"
            "mov.l  %[t2], @(12, %[sq0])\n\t"
            "fmov.s %[u], @(r0, %[sq0])\n\t"
            "mov.l  %[t3], @(24, %[sq0])\n\t"
            "pref   @%[sq0]\n\t"
            "mov.l  @%[r1p]+, %[t0]\n\t"
            "mov.l  @%[r1p]+, %[t1]\n\t"
            "mov.l  @%[r1p]+, %[t2]\n\t"
            "mov.l  @%[r1p]+, %[t3]\n\t"
            "mov.l  %[eol], @%[sq1]\n\t"
            "mov.l  %[t0], @(4, %[sq1])\n\t"
            "mov.l  %[t1], @(8, %[sq1])\n\t"
            "mov.l  %[t2], @(12, %[sq1])\n\t"
            "fmov.s %[u], @(r0, %[sq1])\n\t"
            "mov.l  %[t3], @(24, %[sq1])\n\t"
            "pref   @%[sq1]\n\t"
            SHZ_DCE_SQSEND_FP_LEAVE_
            : [r0p] "+&r" (r0p), [r1p] "+&r" (r1p), [pf0] "+&r" (pf0), [pf1] "+&r" (pf1),
              [n] "+&r" (n), [t0] "=&r" (t0), [t1] "=&r" (t1), [t2] "=&r" (t2), [t3] "=&r" (t3),
              [u] "+&f" (u)
            : [sq0] "r" (sq0), [sq1] "r" (sq1), [eol] "r" (cmd_eol), [du] "f" (du),
              "z" (off16)
            : "t", "memory"
        );
        return sq1;
    }
}

/* ---- The plain C record senders: the defaults' path for records off a multiple of 8 --------- */

/** \brief One 32-byte record into the next store queue (sq ^= 32) under the command word
    `flags`, the other seven words copied as 32-bit words, then the queue flushed. Needs src on a
    multiple of 4 only. */
SHZ_FORCE_INLINE uint32_t shz_dce_sqsend_rec_put_c(uint32_t sq, const shz_dce_sqsend_rec_t *src,
                                                   uint32_t flags) SHZ_NOEXCEPT {
    const uint32_t *s = (const uint32_t *)(const void *)src;
    uint32_t *o;

    sq ^= 32u;
    o = (uint32_t *)(uintptr_t)sq;
    o[0] = flags; o[1] = s[1]; o[2] = s[2]; o[3] = s[3];
    o[4] = s[4];  o[5] = s[5]; o[6] = s[6]; o[7] = s[7];
    sq_flush(o);
    return sq;
}

/** \brief Ground strip from records in plain C, the same words as
    shz_dce_sqsend_ground_fmovd_swp (stamp 0) or _swp_stamp (stamp 1) send, from records on any
    multiple of 4. Slower than the asm (ESTIMATE, the interpreter, cache hits,
    tests/sh4/sqsend_bench.c; figures: wiki/methods/sh4zam-rule.md, section 5); for what the asm refuses. */
SHZ_INLINE uint32_t shz_dce_sqsend_ground_rec_c(uint32_t sq,
                                                const shz_dce_sqsend_rec_t *row0,
                                                const shz_dce_sqsend_rec_t *row1,
                                                size_t cols, int stamp) SHZ_NOEXCEPT {
    size_t c;

    if (cols < 2u) return sq;
    for (c = 0u; c < cols; c++) {
        sq = shz_dce_sqsend_rec_put_c(sq, &row0[c], stamp ? SHZ_DCE_SQSEND_CMD_VTX : row0[c].flags);
        sq = shz_dce_sqsend_rec_put_c(sq, &row1[c], c + 1u == cols ? SHZ_DCE_SQSEND_CMD_EOL
                                                    : stamp ? SHZ_DCE_SQSEND_CMD_VTX : row1[c].flags);
    }
    return sq;
}

/** \brief Model strip batch from records in plain C, the same words as
    shz_dce_sqsend_model_batch_fmovd_swp (stamp 0) or _swp_stamp (stamp 1). verts on any multiple
    of 4, idx on a multiple of 2. */
SHZ_INLINE uint32_t shz_dce_sqsend_model_batch_rec_c(uint32_t sq,
                                                     const shz_dce_sqsend_rec_t *verts,
                                                     const uint16_t *idx,
                                                     size_t nstrips,
                                                     size_t slen, int stamp) SHZ_NOEXCEPT {
    size_t s, i;

    if (!nstrips || slen < 3u) return sq;
    for (s = 0u; s < nstrips; s++, idx += slen) {
        for (i = 0u; i < slen; i++) {
            const shz_dce_sqsend_rec_t *v = &verts[idx[i]];
            sq = shz_dce_sqsend_rec_put_c(sq, v, i + 1u == slen ? SHZ_DCE_SQSEND_CMD_EOL
                                                 : stamp ? SHZ_DCE_SQSEND_CMD_VTX : v->flags);
        }
    }
    return sq;
}

/* ---- The defaults ------------------------------------------------------------------------- */

#if SHZ_DCE_SQSEND_STAMP
#define SHZ_DCE_SQSEND_FLAGS_OK_(bad) ((void)0)
#else
#define SHZ_DCE_SQSEND_FLAGS_OK_(bad) assert((bad) == 0u)
#endif

/** \brief Default textured ground strip sender. Records on a multiple of 8 (every array of the
    record type): shz_dce_sqsend_ground_fmovd_swp, or _swp_stamp when
    SHZ_DCE_SQSEND_STAMP is 1. Records off a multiple of 8 (a cast pointer): the same words through
    shz_dce_sqsend_ground_rec_c. The check is in every build (a test and a branch a call; GCC drops
    it where it can see the array); a debug build with the pass-through form also checks every
    record's flags word. Keeps XMTRX.
    Console: NOT RUN as this function. The front-bank kernel it calls ran once, in a
    stage of a console run (one console, figures not written down); the other runs' rows are the
    back-bank kernel _swp_xmtrx (see wiki/methods/sq-vertex-submit.md). */
SHZ_FORCE_INLINE uint32_t shz_dce_sqsend_ground(uint32_t sq,
                                                const shz_dce_sqsend_rec_t *row0,
                                                const shz_dce_sqsend_rec_t *row1,
                                                size_t cols) SHZ_NOEXCEPT {
    SHZ_DCE_SQSEND_FLAGS_OK_(cols < 2u ? 0u : shz_dce_sqsend_rec_flags_bad(row0, cols) + shz_dce_sqsend_rec_flags_bad(row1, cols - 1u));
    if (!SHZ_DCE_IS_ALIGNED((uintptr_t)row0 | (uintptr_t)row1, 8))
        return shz_dce_sqsend_ground_rec_c(sq, row0, row1, cols, SHZ_DCE_SQSEND_STAMP);
#if SHZ_DCE_SQSEND_STAMP
    return shz_dce_sqsend_ground_fmovd_swp_stamp(sq, row0, row1, cols);
#else
    return shz_dce_sqsend_ground_fmovd_swp(sq, row0, row1, cols);
#endif
}

/** \brief Default batched indexed model strip sender: shz_dce_sqsend_model_batch_fmovd_swp, or
    _swp_stamp when SHZ_DCE_SQSEND_STAMP is 1; records off a multiple of 8 through
    shz_dce_sqsend_model_batch_rec_c. As shz_dce_sqsend_ground for the checks.
    Console: the pass-through kernel is the one of the "500-strip batch" model rows (one
    console, one run; figures: wiki/methods/sq-vertex-submit.md); NOT RUN as this function. */
SHZ_FORCE_INLINE uint32_t shz_dce_sqsend_model_batch(uint32_t sq,
                                                     const shz_dce_sqsend_rec_t *verts,
                                                     const uint16_t *idx,
                                                     size_t nstrips,
                                                     size_t slen) SHZ_NOEXCEPT {
    SHZ_DCE_SQSEND_FLAGS_OK_(slen < 3u ? 0u : shz_dce_sqsend_rec_flags_bad_idx(verts, idx, nstrips, slen));
    if (!SHZ_DCE_IS_ALIGNED(verts, 8))
        return shz_dce_sqsend_model_batch_rec_c(sq, verts, idx, nstrips, slen, SHZ_DCE_SQSEND_STAMP);
#if SHZ_DCE_SQSEND_STAMP
    return shz_dce_sqsend_model_batch_fmovd_swp_stamp(sq, verts, idx, nstrips, slen);
#else
    return shz_dce_sqsend_model_batch_fmovd_swp(sq, verts, idx, nstrips, slen);
#endif
}

/** \brief Default single indexed model strip sender: shz_dce_sqsend_model_batch with one strip
    (an FPSCR set-up a strip; for a mesh of many strips call the batch once). Console: NOT RUN in
    this one-strip-a-call form. */
SHZ_FORCE_INLINE uint32_t shz_dce_sqsend_model(uint32_t sq,
                                               const shz_dce_sqsend_rec_t *verts,
                                               const uint16_t *idx,
                                               size_t count) SHZ_NOEXCEPT {
    return shz_dce_sqsend_model_batch(sq, verts, idx, 1u, count);
}

#endif /* _arch_dreamcast */

#ifdef __cplusplus
}
#endif

#endif /* SHZ_DCE_SQSEND_H */
