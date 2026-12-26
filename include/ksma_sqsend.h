/* KOSMOS Maths: direct store-queue vertex submission with AoS packing and prefetch

   ksma_sqsend.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM
*/

/** \file    ksma_sqsend.h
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
    1. Pack SoA arrays into ksma_sqsend_gvtx_t / ksma_sqsend_mvtx_t, or into 32-byte
       records ksma_sqsend_rec_t, once per update (ksma_sqsend_pack_ground / _model /
       _ground_rec / _model_rec).
    2. Work inside pvr_list_begin()..pvr_list_end() of a list that is NOT a vertex-DMA list.
       KallistiOS points the store queues at the TA (QACR0 = QACR1 = 0x10) for a direct list
       only; in a DMA list they name whatever the last store-queue user set, a texture upload's
       video memory for one. A debug build checks both in ksma_sqsend_begin.
    3. Call sq = ksma_sqsend_begin() once, then send the compiled header with
       sq = ksma_sqsend_hdr(sq, &hdr) and stream that header's strips (the strip senders send
       polygon vertices, so the header before them is a polygon header). A strip that needs
       another header gets it the same way, between strips: after the last strip's final (EOL)
       vertex, never inside a strip. One begin/end run can hold any number of headers and
       strips. Sending the first header with KallistiOS's pvr_prim before ksma_sqsend_begin
       works too.
    4. Call ksma_sqsend_end(sq) before any KallistiOS pvr_prim / pvr_dr_* call or pvr_list_end().

    What a sender asks of its caller:
    - FPSCR: none, with one exception. Every other asm sender saves the caller's FPSCR, clears PR
      and SZ, and gives the word back at its end, so a double or a uint32_t -> float conversion
      just before an inlined sender is safe (FSCHG with PR = 1 is undefined on the SH-4). The
      exception is ksma_sqsend_vtx_oargb: it neither reads nor sets FPSCR, and needs SZ = 0 (the
      state GCC's -m4-single code keeps between its own FMOV.D pairs); PR may be 0 or 1.
    - The flags word of a record: KSMA_SQSEND_STAMP 0 (the default) sends it as it is, so every
      record but a strip's last must hold PVR_CMD_VERTEX. 0, a zeroed or bss buffer's word, is the
      TA's end-of-list command and ends the whole list. A debug build checks it in the defaults;
      KSMA_SQSEND_STAMP 1 writes the command itself and needs nothing.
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
    - ksma_sqsend_rec_t is aligned to 32 by its type, as KallistiOS's pvr_vertex_t
      is: an array, a static or a stack variable of the type lands on a multiple of 32. A pointer
      cast from another type or from malloc may not: the defaults test it in every build and send
      records off a multiple of 8 through plain C (slower than the asm;
      tests/sh4/sqsend_bench.c; figures: wiki/methods/sq-vertex-submit.md).
    - ksma_sqsend_gvtx_t arrays: multiple of 32 bytes (1 OC line per vertex; debug asserts
      4-byte minimum and allocates lines with shz_dcache_alloc_line when 32-byte aligned).
    - ksma_sqsend_mvtx_t arrays: multiple of 32 bytes (2 vertices per OC line; 4-byte min).
    - scr_xyz3, uv2, argb inputs: multiple of 4 bytes. idx inputs: multiple of 2 bytes.
    - Headers (ksma_sqsend_hdr, _hdr32): multiple of 4 bytes. KallistiOS's pvr_poly_hdr_t is
      aligned to 32 by its type.

    Error bound: none. Every word is copied verbatim with no arithmetic (the 16-byte ground's u,
    a float sum, excepted). The SH-4 code gives its C reference's words, all 32 bytes of every
    store-queue transfer, in the queue order: run in the interpreter, which models the store
    queues (tests/sh4/sqsend_check.c, and sqsendnd_check.c for the NDEBUG build; four flag sets
    each).
    tests/host/sqsend_test.c checks the C references against each other.

    Console results and figures: wiki/methods/sq-vertex-submit.md in SH4DER-PVR.

    SH4ZAM check: uses SH4ZAM's SHZ_PREFETCH, shz_dcache_alloc_line and shz_alias_uint32_t
    directly (no copy or duplicate). SH4ZAM has no live 2-row strip interleaver, indexed
    strip-batch gather, or 16 B->32 B SQ emitter. For one 32-byte block SH4ZAM has
    shz_sq_memcpy32_1, but it needs the source on a multiple of 8 and uses FSCHG, valid only with
    FPSCR.PR = 0: ksma_sqsend_hdr32 exists for headers that meet neither. All kernels here stay in
    kosmaths.

    Version: v0.14
    The effect: nothing on screen. Sends the same TA vertices with fewer SH-4 cycles.
    Use it for: any Dreamcast scene or pass sending hundreds to thousands of strip vertices
      per frame to the PowerVR2 Tile Accelerator.
*/

#ifndef KSMA_SQSEND_H
#define KSMA_SQSEND_H

#include "ksma_cdefs.h"

#ifdef __cplusplus
extern "C" {
#endif

/** \name Tile Accelerator command words (match KallistiOS PVR_CMD_VERTEX / _EOL)
    @{ */
#define KSMA_SQSEND_CMD_VTX 0xe0000000u
#define KSMA_SQSEND_CMD_EOL 0xf0000000u
/** @} */

/** \brief Packed textured vertex: exactly 32 bytes (1 SH-4 operand cache line).
    Keep arrays 32-byte aligned so one SHZ_PREFETCH pulls the full vertex with zero OC conflict. */
typedef struct ksma_sqsend_gvtx {
    float    x, y, iw;
    float    u, v;
    uint32_t argb;
    float    u2, v2;
} ksma_sqsend_gvtx_t;

/** \brief Packed untextured vertex: exactly 16 bytes (2 vertices per SH-4 OC line).
    Keep arrays 32-byte aligned so one SHZ_PREFETCH pulls a pair of vertices. */
typedef struct ksma_sqsend_mvtx {
    float    x, y, iw;
    uint32_t argb;
} ksma_sqsend_mvtx_t;

/** \brief 32-byte TA vertex record matching KallistiOS pvr_vertex_t word-for-word, and like
    pvr_vertex_t aligned to 32 by its type: an array, a static, a stack variable or a
    struct member of this type lands on a multiple of 32, so the senders' 8-byte FMOV.D loads
    cannot meet a record on 4 mod 8 (an address error: the console stops). A pointer cast from
    another type or from malloc carries no such promise: the default senders check it at run
    time, in every build, and send such records through the plain C path (see ksma_sqsend_ground).
    Used by the plain-C reference sink so host tests verify bit-identical TA output. */
typedef struct ksma_sqsend_rec {
    uint32_t flags;
    float    x, y, z;
    float    u, v;
    uint32_t argb;
    uint32_t oargb;
} __attribute__((aligned(32))) ksma_sqsend_rec_t;

typedef char ksma_sqsend_chk_gvtx_[sizeof(ksma_sqsend_gvtx_t) == 32u ? 1 : -1];
typedef char ksma_sqsend_chk_mvtx_[sizeof(ksma_sqsend_mvtx_t) == 16u ? 1 : -1];
typedef char ksma_sqsend_chk_rec_[sizeof(ksma_sqsend_rec_t)   == 32u ? 1 : -1];
typedef char ksma_sqsend_chk_rec_align_[__alignof__(ksma_sqsend_rec_t) == 32u ? 1 : -1];

/** \brief 1: the default senders write the TA command word themselves on every vertex
    (PVR_CMD_VERTEX, PVR_CMD_VERTEX_EOL on a strip's last), so a record's own flags word is
    never sent. 0 (the default): they
    send the record's flags word as it is, so a word that is not PVR_CMD_VERTEX is what the TA
    gets: PVR_CMD_VERTEX_EOL ends the strip early, and 0 (a zeroed or bss buffer) is the TA's
    end-of-list command, which ends the whole list there. A debug build checks every record's
    word before such a send (ksma_sqsend_rec_flags_bad). */
#ifndef KSMA_SQSEND_STAMP
#define KSMA_SQSEND_STAMP 0
#endif

/* ---- AoS packers (plain-C reference + SH4ZAM PREF/MOVCA dispatcher) ------------------- */

/** \brief Plain-C reference ground packer: copies scr_xyz3, uv2, argb, optional uv2_alt into dst[n].
    Alignment: all non-NULL pointers 4-byte aligned. Error bound: none. Bit-identical: YES. */
SHZ_INLINE void ksma_sqsend_pack_ground_c(ksma_sqsend_gvtx_t *SHZ_RESTRICT dst,
                                             const float *SHZ_RESTRICT scr_xyz3,
                                             const float *SHZ_RESTRICT uv2,
                                             const uint32_t *SHZ_RESTRICT argb,
                                             const float *SHZ_RESTRICT uv2_alt,
                                             size_t n) SHZ_NOEXCEPT {
    size_t i;

    for (i = 0u; i < n; i++) {
        ksma_sqsend_gvtx_t *d = &dst[i];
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

/** \brief Pack ground SoA arrays into 32-byte AoS ksma_sqsend_gvtx_t[n].
    Uses SH4ZAM's SHZ_PREFETCH 2 records ahead and shz_dcache_alloc_line when dst is 32-byte aligned.
    Alignment: dst/scr_xyz3/uv2/argb (and uv2_alt if non-NULL) 4-byte aligned; dst 32-byte aligned
    for MOVCA line allocation. Error bound: none. Bit-identical to _c: YES. */
SHZ_INLINE void ksma_sqsend_pack_ground(ksma_sqsend_gvtx_t *SHZ_RESTRICT dst,
                                           const float *SHZ_RESTRICT scr_xyz3,
                                           const float *SHZ_RESTRICT uv2,
                                           const uint32_t *SHZ_RESTRICT argb,
                                           const float *SHZ_RESTRICT uv2_alt,
                                           size_t n) SHZ_NOEXCEPT {
    const int alloc = KSMA_IS_ALIGNED(dst, 32);
    size_t i;

    if (!n) return;
    KSMA_ASSERT_ALIGNED(dst, 4);
    KSMA_ASSERT_ALIGNED(scr_xyz3, 4);
    KSMA_ASSERT_ALIGNED(uv2, 4);
    KSMA_ASSERT_ALIGNED(argb, 4);
    if (uv2_alt) KSMA_ASSERT_ALIGNED(uv2_alt, 4);

    for (i = 0u; i < n; i++) {
        ksma_sqsend_gvtx_t *d = &dst[i];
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
SHZ_INLINE void ksma_sqsend_pack_model_c(ksma_sqsend_mvtx_t *SHZ_RESTRICT dst,
                                            const float *SHZ_RESTRICT scr_xyz3,
                                            const uint32_t *SHZ_RESTRICT argb,
                                            size_t n) SHZ_NOEXCEPT {
    size_t i;

    for (i = 0u; i < n; i++) {
        ksma_sqsend_mvtx_t *d = &dst[i];
        const float *s = &scr_xyz3[i * 3u];

        d->x    = s[0];
        d->y    = s[1];
        d->iw   = s[2];
        d->argb = argb[i];
    }
}

/** \brief Pack untextured model SoA arrays into 16-byte AoS ksma_sqsend_mvtx_t[n].
    Uses SH4ZAM's SHZ_PREFETCH 4 records ahead and shz_dcache_alloc_line on even pairs when
    dst is 32-byte aligned (leaving the final odd vertex unallocated so no neighbour line is
    poisoned). Alignment: 4-byte min, 32-byte for MOVCA. Error bound: none. Bit-identical: YES. */
SHZ_INLINE void ksma_sqsend_pack_model(ksma_sqsend_mvtx_t *SHZ_RESTRICT dst,
                                          const float *SHZ_RESTRICT scr_xyz3,
                                          const uint32_t *SHZ_RESTRICT argb,
                                          size_t n) SHZ_NOEXCEPT {
    const int alloc = KSMA_IS_ALIGNED(dst, 32);
    size_t i;

    if (!n) return;
    KSMA_ASSERT_ALIGNED(dst, 4);
    KSMA_ASSERT_ALIGNED(scr_xyz3, 4);
    KSMA_ASSERT_ALIGNED(argb, 4);

    for (i = 0u; i < n; i++) {
        ksma_sqsend_mvtx_t *d = &dst[i];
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

/** \brief Pack ground SoA arrays directly into 32-byte PVR-aligned ksma_sqsend_rec_t[n]
    for the default FSCHG FMOV.D strip sender (plain-C reference). Bit-identical: YES. */
SHZ_INLINE void ksma_sqsend_pack_ground_rec_c(ksma_sqsend_rec_t *SHZ_RESTRICT dst,
                                                 const float *SHZ_RESTRICT scr_xyz3,
                                                 const float *SHZ_RESTRICT uv2,
                                                 const uint32_t *SHZ_RESTRICT argb,
                                                 size_t n) SHZ_NOEXCEPT {
    size_t i;

    if (!n) return;
    KSMA_ASSERT_ALIGNED(dst, 8);
    KSMA_ASSERT_ALIGNED(scr_xyz3, 4);
    KSMA_ASSERT_ALIGNED(uv2, 4);
    KSMA_ASSERT_ALIGNED(argb, 4);
    for (i = 0u; i < n; i++) {
        ksma_sqsend_rec_t *d = &dst[i];
        const float *s = &scr_xyz3[i * 3u];
        const float *t = &uv2[i * 2u];
        d->flags = KSMA_SQSEND_CMD_VTX;
        d->x = s[0]; d->y = s[1]; d->z = s[2];
        d->u = t[0]; d->v = t[1];
        d->argb = argb[i]; d->oargb = 0u;
    }
}

/** \brief Pack ground SoA arrays directly into 32-byte PVR-aligned ksma_sqsend_rec_t[n]
    using SHZ_PREFETCH + MOVCA (32-byte aligned dst). Bit-identical to _c: YES. */
SHZ_INLINE void ksma_sqsend_pack_ground_rec(ksma_sqsend_rec_t *SHZ_RESTRICT dst,
                                               const float *SHZ_RESTRICT scr_xyz3,
                                               const float *SHZ_RESTRICT uv2,
                                               const uint32_t *SHZ_RESTRICT argb,
                                               size_t n) SHZ_NOEXCEPT {
    const int alloc = KSMA_IS_ALIGNED(dst, 32);
    size_t i;

    if (!n) return;
    KSMA_ASSERT_ALIGNED(dst, 8);
    KSMA_ASSERT_ALIGNED(scr_xyz3, 4);
    KSMA_ASSERT_ALIGNED(uv2, 4);
    KSMA_ASSERT_ALIGNED(argb, 4);
    for (i = 0u; i < n; i++) {
        ksma_sqsend_rec_t *d = &dst[i];
        const float *s = &scr_xyz3[i * 3u];
        const float *t = &uv2[i * 2u];
        if (i + 2u < n) {
            SHZ_PREFETCH(&scr_xyz3[(i + 2u) * 3u]);
            SHZ_PREFETCH(&uv2[(i + 2u) * 2u]);
            SHZ_PREFETCH(&argb[i + 2u]);
        }
        if (alloc) shz_dcache_alloc_line(d);
        d->flags = KSMA_SQSEND_CMD_VTX;
        d->x = s[0]; d->y = s[1]; d->z = s[2];
        d->u = t[0]; d->v = t[1];
        d->argb = argb[i]; d->oargb = 0u;
    }
}

/** \brief Pack untextured model SoA arrays directly into 32-byte PVR-aligned ksma_sqsend_rec_t[n]
    for the default FSCHG FMOV.D strip sender (plain-C reference). Bit-identical: YES. */
SHZ_INLINE void ksma_sqsend_pack_model_rec_c(ksma_sqsend_rec_t *SHZ_RESTRICT dst,
                                                const float *SHZ_RESTRICT scr_xyz3,
                                                const uint32_t *SHZ_RESTRICT argb,
                                                size_t n) SHZ_NOEXCEPT {
    size_t i;

    if (!n) return;
    KSMA_ASSERT_ALIGNED(dst, 8);
    KSMA_ASSERT_ALIGNED(scr_xyz3, 4);
    KSMA_ASSERT_ALIGNED(argb, 4);
    for (i = 0u; i < n; i++) {
        ksma_sqsend_rec_t *d = &dst[i];
        const float *s = &scr_xyz3[i * 3u];
        d->flags = KSMA_SQSEND_CMD_VTX;
        d->x = s[0]; d->y = s[1]; d->z = s[2];
        d->u = 0.0f; d->v = 0.0f;
        d->argb = argb[i]; d->oargb = 0u;
    }
}

/** \brief Pack untextured model SoA arrays directly into 32-byte PVR-aligned ksma_sqsend_rec_t[n]
    using SHZ_PREFETCH + MOVCA (32-byte aligned dst). Bit-identical to _c: YES. */
SHZ_INLINE void ksma_sqsend_pack_model_rec(ksma_sqsend_rec_t *SHZ_RESTRICT dst,
                                              const float *SHZ_RESTRICT scr_xyz3,
                                              const uint32_t *SHZ_RESTRICT argb,
                                              size_t n) SHZ_NOEXCEPT {
    const int alloc = KSMA_IS_ALIGNED(dst, 32);
    size_t i;

    if (!n) return;
    KSMA_ASSERT_ALIGNED(dst, 8);
    KSMA_ASSERT_ALIGNED(scr_xyz3, 4);
    KSMA_ASSERT_ALIGNED(argb, 4);
    for (i = 0u; i < n; i++) {
        ksma_sqsend_rec_t *d = &dst[i];
        const float *s = &scr_xyz3[i * 3u];
        if (i + 2u < n) {
            SHZ_PREFETCH(&scr_xyz3[(i + 2u) * 3u]);
            SHZ_PREFETCH(&argb[i + 2u]);
        }
        if (alloc) shz_dcache_alloc_line(d);
        d->flags = KSMA_SQSEND_CMD_VTX;
        d->x = s[0]; d->y = s[1]; d->z = s[2];
        d->u = 0.0f; d->v = 0.0f;
        d->argb = argb[i]; d->oargb = 0u;
    }
}

/* ---- Plain-C reference TA record sink (host-testable twin of Dreamcast SQ emitters) --- */

typedef struct ksma_sqsend_ref {
    ksma_sqsend_rec_t *out;
    size_t n;
    size_t cap;
    size_t overflow;
} ksma_sqsend_ref_t;

SHZ_FORCE_INLINE void ksma_sqsend_ref_init(ksma_sqsend_ref_t *r,
                                              ksma_sqsend_rec_t *buf,
                                              size_t cap) SHZ_NOEXCEPT {
    r->out = buf;
    r->n = 0u;
    r->cap = cap;
    r->overflow = 0u;
}

SHZ_FORCE_INLINE void ksma_sqsend_ref_emit(ksma_sqsend_ref_t *r, uint32_t flags,
                                              float x, float y, float iw,
                                              float u, float v, uint32_t argb) SHZ_NOEXCEPT {
    if (r->n < r->cap) {
        ksma_sqsend_rec_t *o = &r->out[r->n++];
        o->flags = flags;
        o->x = x; o->y = y; o->z = iw;
        o->u = u; o->v = v;
        o->argb = argb; o->oargb = 0u;
    } else {
        r->overflow++;
    }
}

/** \brief Emit one 32-byte textured vertex with an explicit offset colour word into a reference
    sink. Word for word the same as ksma_sqsend_ref_emit except oargb is copied from the argument.
    Error bound: none (words copied as they are). */
SHZ_FORCE_INLINE void ksma_sqsend_ref_emit_oargb(ksma_sqsend_ref_t *r, uint32_t flags,
                                                 float x, float y, float iw,
                                                 float u, float v,
                                                 uint32_t argb, uint32_t oargb) SHZ_NOEXCEPT {
    if (r->n < r->cap) {
        ksma_sqsend_rec_t *o = &r->out[r->n++];
        o->flags = flags;
        o->x = x; o->y = y; o->z = iw;
        o->u = u; o->v = v;
        o->argb = argb; o->oargb = oargb;
    } else {
        r->overflow++;
    }
}

/** \brief 1 when a header's first word is 0: a header that was never compiled. The TA reads that
    word as its end-of-list command and drops everything sent after it. Plain C, any build; the
    debug check of ksma_sqsend_hdr32. hdr on a multiple of 4. */
SHZ_INLINE int ksma_sqsend_hdr_word_bad(const void *hdr) SHZ_NOEXCEPT {
    return ((const shz_alias_uint32_t *)hdr)[0] == 0u;
}

/** \brief Copy one 32-byte header (polygon, sprite, modifier volume or intensity polygon) into a
    reference sink as one record: its eight words as they are, the plain-C twin of
    ksma_sqsend_hdr. Alignment: hdr a multiple of 4 bytes. Error bound: none (words copied as
    they are). */
SHZ_FORCE_INLINE void ksma_sqsend_ref_emit_hdr(ksma_sqsend_ref_t *r, const void *hdr) SHZ_NOEXCEPT {
    if (r->n < r->cap) {
        const shz_alias_uint32_t *s = (const shz_alias_uint32_t *)hdr;
        shz_alias_uint32_t *o = (shz_alias_uint32_t *)(void *)&r->out[r->n++];
        unsigned k;
        for (k = 0u; k < 8u; k++) o[k] = s[k];
    } else {
        r->overflow++;
    }
}

/** \brief Reference ground strip emitter (2 * cols vertices: row0[c], row1[c], peeled EOL).
    Alignment: row0, row1 4-byte aligned. Error bound: none. Bit-identical to DC SQ path: YES. */
SHZ_INLINE void ksma_sqsend_ground_aos_c(ksma_sqsend_ref_t *r,
                                            const ksma_sqsend_gvtx_t *row0,
                                            const ksma_sqsend_gvtx_t *row1,
                                            size_t cols) SHZ_NOEXCEPT {
    size_t c;

    if (cols < 2u) return;
    KSMA_ASSERT_ALIGNED(row0, 4);
    KSMA_ASSERT_ALIGNED(row1, 4);

    for (c = 0u; c + 1u < cols; c++) {
        const ksma_sqsend_gvtx_t *a = &row0[c];
        const ksma_sqsend_gvtx_t *b = &row1[c];
        ksma_sqsend_ref_emit(r, KSMA_SQSEND_CMD_VTX, a->x, a->y, a->iw, a->u, a->v, a->argb);
        ksma_sqsend_ref_emit(r, KSMA_SQSEND_CMD_VTX, b->x, b->y, b->iw, b->u, b->v, b->argb);
    }
    {
        const ksma_sqsend_gvtx_t *a = &row0[cols - 1u];
        const ksma_sqsend_gvtx_t *b = &row1[cols - 1u];
        ksma_sqsend_ref_emit(r, KSMA_SQSEND_CMD_VTX, a->x, a->y, a->iw, a->u, a->v, a->argb);
        ksma_sqsend_ref_emit(r, KSMA_SQSEND_CMD_EOL, b->x, b->y, b->iw, b->u, b->v, b->argb);
    }
}

/** \brief Reference untextured model strip emitter (count indexed vertices, peeled EOL).
    Alignment: verts 4-byte aligned, idx 2-byte aligned. Error bound: none. Bit-identical: YES. */
SHZ_INLINE void ksma_sqsend_model_aos_c(ksma_sqsend_ref_t *r,
                                           const ksma_sqsend_mvtx_t *verts,
                                           const uint16_t *idx,
                                           size_t count) SHZ_NOEXCEPT {
    size_t i;

    if (count < 3u) return;
    KSMA_ASSERT_ALIGNED(verts, 4);
    KSMA_ASSERT_ALIGNED(idx, 2);

    for (i = 0u; i + 1u < count; i++) {
        const ksma_sqsend_mvtx_t *v = &verts[idx[i]];
        ksma_sqsend_ref_emit(r, KSMA_SQSEND_CMD_VTX, v->x, v->y, v->iw, 0.0f, 0.0f, v->argb);
    }
    {
        const ksma_sqsend_mvtx_t *v = &verts[idx[count - 1u]];
        ksma_sqsend_ref_emit(r, KSMA_SQSEND_CMD_EOL, v->x, v->y, v->iw, 0.0f, 0.0f, v->argb);
    }
}

/** \brief Reference sink for a whole 32-byte record: its own seven data words (x, y, z, u, v,
    argb, oargb, verbatim, any bit pattern) under the command word `flags`. The record senders
    copy words; they do not rebuild a vertex from floats. */
SHZ_FORCE_INLINE void ksma_sqsend_ref_emit_rec(ksma_sqsend_ref_t *r, uint32_t flags,
                                                  const ksma_sqsend_rec_t *src) SHZ_NOEXCEPT {
    if (r->n < r->cap) {
        ksma_sqsend_rec_t *o = &r->out[r->n++];
        *o = *src;
        o->flags = flags;
    } else {
        r->overflow++;
    }
}

/** \brief Records whose command word is not PVR_CMD_VERTEX: the debug check before a send that
    passes the word through (KSMA_SQSEND_STAMP 0). 0: all good. Plain C, any build. Give it the
    records the sender passes through: a strip's last is sent as PVR_CMD_VERTEX_EOL whatever it
    holds, so a ground strip checks row0[0 .. cols-1] and row1[0 .. cols-2]. */
SHZ_INLINE size_t ksma_sqsend_rec_flags_bad(const ksma_sqsend_rec_t *v, size_t n) SHZ_NOEXCEPT {
    size_t i, bad = 0u;

    for (i = 0u; i < n; i++) bad += v[i].flags != KSMA_SQSEND_CMD_VTX;
    return bad;
}

/** \brief The same over the records a model batch names (nstrips strips of slen indices), each
    strip's last left out (sent as PVR_CMD_VERTEX_EOL). */
SHZ_INLINE size_t ksma_sqsend_rec_flags_bad_idx(const ksma_sqsend_rec_t *v, const uint16_t *idx,
                                                   size_t nstrips, size_t slen) SHZ_NOEXCEPT {
    size_t s, i, bad = 0u;

    if (slen < 1u) return 0u;
    for (s = 0u; s < nstrips; s++, idx += slen)
        for (i = 0u; i + 1u < slen; i++) bad += v[idx[i]].flags != KSMA_SQSEND_CMD_VTX;
    return bad;
}

/** \brief Reference ground strip from 32-byte records, the command word STAMPED (C reference for
    ksma_sqsend_ground_fmovd and ksma_sqsend_ground_fmovd_swp_stamp): row0[c], row1[c] per
    column, PVR_CMD_VERTEX on every vertex but the last (PVR_CMD_VERTEX_EOL), the other seven words
    of each record verbatim (oargb included). Equal to ksma_sqsend_ground_aos_c on records
    made by ksma_sqsend_pack_ground_rec (oargb 0). Bit-identical to the SH-4 senders: YES, by
    execution in the interpreter (tests/sh4/sqsend_check.c) */
SHZ_INLINE void ksma_sqsend_ground_fmovd_ref(ksma_sqsend_ref_t *r,
                                                const ksma_sqsend_rec_t *row0,
                                                const ksma_sqsend_rec_t *row1,
                                                size_t cols) SHZ_NOEXCEPT {
    size_t c;

    if (cols < 2u) return;
    KSMA_ASSERT_ALIGNED(row0, 4);
    KSMA_ASSERT_ALIGNED(row1, 4);
    for (c = 0u; c + 1u < cols; c++) {
        ksma_sqsend_ref_emit_rec(r, KSMA_SQSEND_CMD_VTX, &row0[c]);
        ksma_sqsend_ref_emit_rec(r, KSMA_SQSEND_CMD_VTX, &row1[c]);
    }
    ksma_sqsend_ref_emit_rec(r, KSMA_SQSEND_CMD_VTX, &row0[cols - 1u]);
    ksma_sqsend_ref_emit_rec(r, KSMA_SQSEND_CMD_EOL, &row1[cols - 1u]);
}

/** \brief Reference ground strip from 32-byte records, the command word PASSED THROUGH (C
    reference for ksma_sqsend_ground_fmovd_swp and _swp_xmtrx): every record sent as it is,
    its own flags word included, except PVR_CMD_VERTEX_EOL on the strip's last vertex. Equal to
    ksma_sqsend_ground_fmovd_ref only when every record's flags word is PVR_CMD_VERTEX.
    Bit-identical to the SH-4 senders: YES, by execution in the interpreter */
SHZ_INLINE void ksma_sqsend_ground_pass_ref(ksma_sqsend_ref_t *r,
                                               const ksma_sqsend_rec_t *row0,
                                               const ksma_sqsend_rec_t *row1,
                                               size_t cols) SHZ_NOEXCEPT {
    size_t c;

    if (cols < 2u) return;
    KSMA_ASSERT_ALIGNED(row0, 4);
    KSMA_ASSERT_ALIGNED(row1, 4);
    for (c = 0u; c < cols; c++) {
        ksma_sqsend_ref_emit_rec(r, row0[c].flags, &row0[c]);
        ksma_sqsend_ref_emit_rec(r, c + 1u < cols ? row1[c].flags : KSMA_SQSEND_CMD_EOL, &row1[c]);
    }
}

/** \brief Reference indexed model strip from 32-byte records, the command word STAMPED (C
    reference for ksma_sqsend_model_fmovd): count records by index, PVR_CMD_VERTEX on each but
    the last (PVR_CMD_VERTEX_EOL), the other seven words verbatim (oargb included).
    Bit-identical to the SH-4 senders: YES, by execution in the interpreter */
SHZ_INLINE void ksma_sqsend_model_fmovd_ref(ksma_sqsend_ref_t *r,
                                               const ksma_sqsend_rec_t *verts,
                                               const uint16_t *idx,
                                               size_t count) SHZ_NOEXCEPT {
    size_t i;

    if (count < 3u) return;
    KSMA_ASSERT_ALIGNED(verts, 4);
    KSMA_ASSERT_ALIGNED(idx, 2);
    for (i = 0u; i + 1u < count; i++) ksma_sqsend_ref_emit_rec(r, KSMA_SQSEND_CMD_VTX, &verts[idx[i]]);
    ksma_sqsend_ref_emit_rec(r, KSMA_SQSEND_CMD_EOL, &verts[idx[count - 1u]]);
}

/** \brief Reference indexed model strip from 32-byte records, the command word PASSED THROUGH
    (one strip of ksma_sqsend_model_batch_fmovd_swp): each record as it is, PVR_CMD_VERTEX_EOL
    on the last. */
SHZ_INLINE void ksma_sqsend_model_pass_ref(ksma_sqsend_ref_t *r,
                                              const ksma_sqsend_rec_t *verts,
                                              const uint16_t *idx,
                                              size_t count) SHZ_NOEXCEPT {
    size_t i;

    if (count < 3u) return;
    KSMA_ASSERT_ALIGNED(verts, 4);
    KSMA_ASSERT_ALIGNED(idx, 2);
    for (i = 0u; i + 1u < count; i++) ksma_sqsend_ref_emit_rec(r, verts[idx[i]].flags, &verts[idx[i]]);
    ksma_sqsend_ref_emit_rec(r, KSMA_SQSEND_CMD_EOL, &verts[idx[count - 1u]]);
}

/** \brief Reference indexed model strip batch, the command word STAMPED (C reference for
    ksma_sqsend_model_batch_fmovd_swp_stamp): nstrips strips of slen indices each. */
SHZ_INLINE void ksma_sqsend_model_batch_fmovd_ref(ksma_sqsend_ref_t *r,
                                                     const ksma_sqsend_rec_t *verts,
                                                     const uint16_t *idx,
                                                     size_t nstrips,
                                                     size_t slen) SHZ_NOEXCEPT {
    size_t s;

    if (!nstrips || slen < 3u) return;
    for (s = 0u; s < nstrips; s++) ksma_sqsend_model_fmovd_ref(r, verts, &idx[s * slen], slen);
}

/** \brief Reference indexed model strip batch, the command word PASSED THROUGH (C reference for
    ksma_sqsend_model_batch_fmovd_swp). */
SHZ_INLINE void ksma_sqsend_model_batch_pass_ref(ksma_sqsend_ref_t *r,
                                                    const ksma_sqsend_rec_t *verts,
                                                    const uint16_t *idx,
                                                    size_t nstrips,
                                                    size_t slen) SHZ_NOEXCEPT {
    size_t s;

    if (!nstrips || slen < 3u) return;
    for (s = 0u; s < nstrips; s++) ksma_sqsend_model_pass_ref(r, verts, &idx[s * slen], slen);
}

/** \brief Reference indexed model strip-batch emitter from 16-byte ksma_sqsend_mvtx_t
    (C reference for ksma_sqsend_model_batch_16b_swp). Bit-identical: YES. */
SHZ_INLINE void ksma_sqsend_model_batch_16b_ref(ksma_sqsend_ref_t *r,
                                                   const ksma_sqsend_mvtx_t *verts,
                                                   const uint16_t *idx,
                                                   size_t nstrips,
                                                   size_t slen) SHZ_NOEXCEPT {
    size_t s;

    if (!nstrips || slen < 3u) return;
    KSMA_ASSERT_ALIGNED(verts, 4);
    KSMA_ASSERT_ALIGNED(idx, 2);
    for (s = 0u; s < nstrips; s++) {
        ksma_sqsend_model_aos_c(r, verts, &idx[s * slen], slen);
    }
}

/** \brief Reference 16-byte regular-grid ground strip emitter (C reference for
    ksma_sqsend_ground_16b_swp). Accumulates u += du per column; v0 on row0, v1 on row1. */
SHZ_INLINE void ksma_sqsend_ground_16b_ref(ksma_sqsend_ref_t *r,
                                              const ksma_sqsend_mvtx_t *row0,
                                              const ksma_sqsend_mvtx_t *row1,
                                              size_t cols,
                                              float u0, float du,
                                              float v0, float v1) SHZ_NOEXCEPT {
    size_t c;
    float u = u0;

    if (cols < 2u) return;
    KSMA_ASSERT_ALIGNED(row0, 4);
    KSMA_ASSERT_ALIGNED(row1, 4);
    for (c = 0u; c + 1u < cols; c++) {
        const ksma_sqsend_mvtx_t *a = &row0[c];
        const ksma_sqsend_mvtx_t *b = &row1[c];
        ksma_sqsend_ref_emit(r, KSMA_SQSEND_CMD_VTX, a->x, a->y, a->iw, u, v0, a->argb);
        ksma_sqsend_ref_emit(r, KSMA_SQSEND_CMD_VTX, b->x, b->y, b->iw, u, v1, b->argb);
        u += du;
    }
    {
        const ksma_sqsend_mvtx_t *a = &row0[cols - 1u];
        const ksma_sqsend_mvtx_t *b = &row1[cols - 1u];
        ksma_sqsend_ref_emit(r, KSMA_SQSEND_CMD_VTX, a->x, a->y, a->iw, u, v0, a->argb);
        ksma_sqsend_ref_emit(r, KSMA_SQSEND_CMD_EOL, b->x, b->y, b->iw, u, v1, b->argb);
    }
}

/** \brief The references of the defaults (ksma_sqsend_ground, _model, _model_batch): the
    words those send, for KSMA_SQSEND_STAMP as this build sets it. */
#if KSMA_SQSEND_STAMP
#define ksma_sqsend_ground_ref      ksma_sqsend_ground_fmovd_ref
#define ksma_sqsend_model_ref       ksma_sqsend_model_fmovd_ref
#define ksma_sqsend_model_batch_ref ksma_sqsend_model_batch_fmovd_ref
#else
#define ksma_sqsend_ground_ref      ksma_sqsend_ground_pass_ref
#define ksma_sqsend_model_ref       ksma_sqsend_model_pass_ref
#define ksma_sqsend_model_batch_ref ksma_sqsend_model_batch_pass_ref
#endif

/* ---- Dreamcast direct SQ0/SQ1 ping-pong path ------------------------------------------ */

#ifdef _arch_dreamcast
#include <dc/pvr.h>
#include <dc/sq.h>

/* The header ksma_sqsend_hdr sends is one store queue's 32 bytes (the record checks above, for KallistiOS's type). */
typedef char ksma_sqsend_chk_hdr_[sizeof(pvr_poly_hdr_t) == 32u ? 1 : -1];

/* ---- What every asm sender shares ----------------------------------------------------------

   FPSCR. GCC gives an asm statement no FPU mode (sh_mode_needed: FP_MODE_NONE), so an inlined
   sender can begin with FPSCR.PR = 1 when the last FPU instruction before it was a double one: a
   double in the caller, or a uint32_t -> float conversion, which goes through double on the SH-4.
   FSCHG with PR = 1 is undefined (SH-4 software manual, FSCHG) and FADD becomes a double add.
   Every sender with an FPU instruction therefore saves the caller's FPSCR on the stack, clears PR
   and SZ, and loads the saved word back at its end (the FMOV.D senders set SZ with FSCHG after
   that). Cost: 7 instructions in, 1 out, against the 2 FSCHG they replace
   (the interpreter's pipeline model, tests/sh4/sqsend_bench.c; figures: wiki/methods/sq-vertex-submit.md),
   once a call, not a vertex. T and U name two scratch registers of the asm.
   The one exception is ksma_sqsend_vtx_oargb, a single vertex whose asm holds only FMOV.S stores,
   an ADD and a PREF. It does not touch FPSCR: the save and restore are 8 instructions a call, and
   the call is one vertex (26 instructions in a loop that copies records, bench_vtx_oargb). Its
   precondition is SZ = 0: with SZ = 1 each FMOV.S would move 8 bytes. GCC's -m4-single code keeps
   SZ = 0 outside its own FMOV.D pairs, so a caller that does not set SZ itself meets it. The
   precondition is not checked, not even in a debug build: a check is an FPSCR read a vertex. PR
   does not matter to FMOV.S.

   Memory. Every sender's asm has a "memory" clobber: it reads the caller's records and indices
   and writes the store queues, which are not operands. Narrow "m" operands typed as the record
   would let GCC delete a store into the same buffer through another type (a uint64_t copy, say)
   made before the call (tests/sh4/sqsend_kernels.c, t_alias_*).

   Alignment directives. GCC's SH back end counts an asm template at 2 bytes a line, and a
   '.align 5' can emit 30, so the literal pool placer could put a constant out of reach ("pcrel
   too far"). Each ';' is a line to GCC and nothing to the assembler: '.align 5' with 15 of them
   is counted at 32 bytes and assembles to the same bytes. */
#define KSMA_SQSEND_FP_ENTER_(T, U) \
    "sts.l  fpscr, @-r15\n\t"         \
    "sts    fpscr, " T "\n\t"         \
    "mov    #24, " U "\n\t"           \
    "shll16 " U "\n\t"                \
    "or     " U ", " T "\n\t"         \
    "xor    " U ", " T "\n\t"         \
    "lds    " T ", fpscr\n\t"
#define KSMA_SQSEND_FP_LEAVE_ "lds.l  @r15+, fpscr\n\t"
#define KSMA_SQSEND_ALIGN32_  ".align 5;;;;;;;;;;;;;;;\n\t"
#define KSMA_SQSEND_ALIGN4_   ".align 2;\n\t"

/** \brief Load KallistiOS's active store-queue address into a register once per run.
    Call inside pvr_list_begin()..pvr_list_end(), in a list that is NOT a vertex-DMA list, then
    send the polygon header with ksma_sqsend_hdr (or send it with pvr_prim before this call).
    KallistiOS points the store queues at the tile accelerator (QACR0 = QACR1 = 0x10,
    sq_lock(PVR_TA_INPUT), pvr_scene.c) only for a direct list. In a DMA list the
    queues still name whatever the last store-queue user set (a texture upload: video memory), and
    the senders' vertices go there. A debug build checks both registers here (define
    KSMA_SQSEND_NO_QACR_CHECK where they cannot be read: the interpreter tests). */
/* kosmos:node
   id: ksma.sqsend.begin
   title: SQ send begin
   call: ksma_sqsend_begin
   stage: step
   out: return int "SQ address"
   see: README.md
*/
SHZ_FORCE_INLINE uint32_t ksma_sqsend_begin(void) SHZ_NOEXCEPT {
    ksma_sq_check_ta();
    return (uint32_t)pvr_dr_addr;
}

/** \brief Hand the updated SQ0/SQ1 ping-pong address back to KallistiOS before pvr_prim
    or pvr_list_end(). */
/* kosmos:node
   id: ksma.sqsend.end
   title: SQ send end
   call: ksma_sqsend_end
   stage: frame
   arg: sq runtime
   see: README.md
*/
SHZ_FORCE_INLINE void ksma_sqsend_end(uint32_t sq) SHZ_NOEXCEPT {
    pvr_dr_addr = sq;
}

/** \brief Emit one 32-byte textured vertex directly into the alternating store queue
    (sq ^= 32u) and burst it to the Tile Accelerator via sq_flush (PREF @sq). */
/* kosmos:node
   id: ksma.sqsend.vtx
   title: SQ send vertex
   call: ksma_sqsend_vtx
   stage: frame
   arg: sq runtime
   arg: flags int "Flags" default=KSMA_SQSEND_CMD_VTX
   arg: x float "X" unit=px
   arg: y float "Y" unit=px
   arg: iw float "Inverse W"
   arg: u float "U"
   arg: v float "V"
   arg: argb int "Colour ARGB"
   see: README.md
*/
SHZ_FORCE_INLINE uint32_t ksma_sqsend_vtx(uint32_t sq,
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

/** \brief Emit one 32-byte textured vertex with an explicit offset colour word directly into the
    alternating store queue (sq ^= 32u) and burst it to the Tile Accelerator via sq_flush (PREF @sq).
    Word for word the same as ksma_sqsend_vtx except the offset colour word is copied from oargb.
    Error bound: none (words copied as they are). Alignment and call-order rules are those documented
    by ksma_sqsend_begin() and ksma_sqsend_end().

    The five floats go out backwards through one pre-decrement pointer that starts just past v.
    FMOV.S has no displacement form, so plain C stores give each float its own address (a register
    copy and an add before each one); here each float store is one instruction. The three integer
    words stay plain C stores: MOV.L has a displacement form, and the compiler can place them among
    its own loads. The same 32 bytes reach the same queue, and the return is the same.
    FPSCR: needs SZ = 0, and is neither read nor changed (the one sender without the save and
    restore; see "What every asm sender shares"). FMOV.S depends on FPSCR.SZ only, and GCC's
    -m4-single code calls with SZ = 0 (it sets SZ only inside its own FMOV.D pairs); PR = 1 at entry
    (a double just before) changes nothing (t_pr1_vtx_oargb).
    Cycles E a vertex (the interpreter's model), the plain C stores form (bench_vtx_oargb_c) -> this
    one (bench_vtx_oargb), in a loop that only copies records: 19 -> 19, 33 -> 26 instructions. The
    loads set that loop's pace; a loop that computes each vertex before sending it gains where the
    seven instructions were in the way of its float work. Not timed on a console. */
SHZ_FORCE_INLINE uint32_t ksma_sqsend_vtx_oargb(uint32_t sq,
                                                uint32_t flags,
                                                float x, float y, float iw,
                                                float u, float v,
                                                uint32_t argb,
                                                uint32_t oargb) SHZ_NOEXCEPT {
    uint32_t *const o = (uint32_t *)(uintptr_t)(sq ^ 32u);
    uint32_t p = (sq ^ 32u) + 24u;   /* one past v: the float stores walk it back to the command word */

    o[0] = flags;   /* the three integer words: MOV.L has a displacement form, so the compiler places them among its loads */
    o[6] = argb;
    o[7] = oargb;
    __asm__ __volatile__(
        "fmov.s  %[v], @-%[p]\n\t"
        "fmov.s  %[u], @-%[p]\n\t"
        "fmov.s  %[iw], @-%[p]\n\t"
        "fmov.s  %[y], @-%[p]\n\t"
        "fmov.s  %[x], @-%[p]\n\t"
        "add     #-4, %[p]\n\t"
        "pref    @%[p]\n"
        : [p] "+&r" (p)
        : [x] "f" (x), [y] "f" (y), [iw] "f" (iw), [u] "f" (u), [v] "f" (v)
        : "memory");
    return p;
}

/** \brief Emit one 32-byte untextured vertex (u=0, v=0) via SQ0/SQ1 ping-pong. */
/* kosmos:node
   id: ksma.sqsend.vtx_col
   title: SQ send coloured vertex
   call: ksma_sqsend_vtx_col
   stage: frame
   arg: sq runtime
   arg: flags int "Flags" default=KSMA_SQSEND_CMD_VTX
   arg: x float "X" unit=px
   arg: y float "Y" unit=px
   arg: iw float "Inverse W"
   arg: argb int "Colour ARGB"
   see: README.md
*/
SHZ_FORCE_INLINE uint32_t ksma_sqsend_vtx_col(uint32_t sq,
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
    Figures: wiki/methods/sq-vertex-submit.md. */
SHZ_FORCE_INLINE uint32_t ksma_sqsend_ground_aos(uint32_t sq,
                                                    const ksma_sqsend_gvtx_t *row0,
                                                    const ksma_sqsend_gvtx_t *row1,
                                                    size_t cols) SHZ_NOEXCEPT {
    size_t c;
    const size_t last = cols - 1u;

    if (cols < 2u) return sq;
    KSMA_ASSERT_ALIGNED(row0, 4);
    KSMA_ASSERT_ALIGNED(row1, 4);

    SHZ_PREFETCH(&row0[0]);
    SHZ_PREFETCH(&row1[0]);
    if (cols > 1u) {
        SHZ_PREFETCH(&row0[1]);
        SHZ_PREFETCH(&row1[1]);
    }
    for (c = 0u; c < last; c++) {
        const ksma_sqsend_gvtx_t *a = &row0[c];
        const ksma_sqsend_gvtx_t *b = &row1[c];

        if (c + 2u < cols) {
            SHZ_PREFETCH(&row0[c + 2u]);
            SHZ_PREFETCH(&row1[c + 2u]);
        }
        sq = ksma_sqsend_vtx(sq, PVR_CMD_VERTEX, a->x, a->y, a->iw, a->u, a->v, a->argb);
        sq = ksma_sqsend_vtx(sq, PVR_CMD_VERTEX, b->x, b->y, b->iw, b->u, b->v, b->argb);
    }
    {
        const ksma_sqsend_gvtx_t *a = &row0[last];
        const ksma_sqsend_gvtx_t *b = &row1[last];

        sq = ksma_sqsend_vtx(sq, PVR_CMD_VERTEX,     a->x, a->y, a->iw, a->u, a->v, a->argb);
        sq = ksma_sqsend_vtx(sq, PVR_CMD_VERTEX_EOL, b->x, b->y, b->iw, b->u, b->v, b->argb);
    }
    return sq;
}

/** \brief Stream an indexed untextured model strip (16 B AoS vertices) directly to the TA
    via SQ0/SQ1 ping-pong, prefetching 2 vertices ahead with peeled branchless EOL.
    Figures: wiki/methods/sq-vertex-submit.md. */
SHZ_FORCE_INLINE uint32_t ksma_sqsend_model_aos(uint32_t sq,
                                                   const ksma_sqsend_mvtx_t *verts,
                                                   const uint16_t *idx,
                                                   size_t count) SHZ_NOEXCEPT {
    size_t i;
    const size_t last = count - 1u;

    if (count < 3u) return sq;
    KSMA_ASSERT_ALIGNED(verts, 4);
    KSMA_ASSERT_ALIGNED(idx, 2);

    SHZ_PREFETCH(&verts[idx[0]]);
    SHZ_PREFETCH(&verts[idx[1]]);
    for (i = 0u; i < last; i++) {
        const ksma_sqsend_mvtx_t *v = &verts[idx[i]];

        if (i + 2u < count) SHZ_PREFETCH(&verts[idx[i + 2u]]);
        sq = ksma_sqsend_vtx_col(sq, PVR_CMD_VERTEX, v->x, v->y, v->iw, v->argb);
    }
    {
        const ksma_sqsend_mvtx_t *v = &verts[idx[last]];

        sq = ksma_sqsend_vtx_col(sq, PVR_CMD_VERTEX_EOL, v->x, v->y, v->iw, v->argb);
    }
    return sq;
}

/** \brief Stream a textured ground strip from 32-byte PVR-aligned records (ksma_sqsend_rec_t,
    8-byte aligned pairs: [flags,x], [y,z], [u,v], [argb,oargb]) using SH-4 FSCHG 64-bit pairwise
    FMOV.D loads and pre-decrement SQ0/SQ1 stores (4 pair loads + 4 pair stores + 1 flag stamp +
    PREF per vertex; zero stack spills). FPSCR: any mode on entry, the caller's on exit.
    Alignment: row0, row1 MUST be 8-byte aligned.
    Error bound: none. Bit-identical to ksma_sqsend_ground_fmovd_ref (command word stamped,
    oargb as the record holds it): YES by execution in the interpreter. */
SHZ_FORCE_INLINE uint32_t ksma_sqsend_ground_fmovd(uint32_t sq,
                                                      const ksma_sqsend_rec_t *row0,
                                                      const ksma_sqsend_rec_t *row1,
                                                      size_t cols) SHZ_NOEXCEPT {
    if (cols < 2u) return sq;
    KSMA_ASSERT_ALIGNED(row0, 8);
    KSMA_ASSERT_ALIGNED(row1, 8);
    {
        const ksma_sqsend_rec_t *r0 = row0;
        const ksma_sqsend_rec_t *r1 = row1;
        const ksma_sqsend_rec_t *pf0 = row0 + 1;
        const ksma_sqsend_rec_t *pf1 = row1 + 1;
        size_t n = cols - 1u;
        uint32_t sq0 = sq ^ 32u;
        uint32_t sq1 = sq;
        const uint32_t cmd_vtx = PVR_CMD_VERTEX;
        const uint32_t cmd_eol = PVR_CMD_VERTEX_EOL;
        uint32_t t = 0u, u = 0u;

        SHZ_PREFETCH(r0);
        SHZ_PREFETCH(r1);
        asm volatile(
            KSMA_SQSEND_FP_ENTER_("%[t]", "%[u]")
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
            KSMA_SQSEND_FP_LEAVE_
            : [r0] "+&r" (r0), [r1] "+&r" (r1), [pf0] "+&r" (pf0), [pf1] "+&r" (pf1),
              [n] "+&r" (n), [sq0] "+&r" (sq0), [sq1] "+&r" (sq1), [t] "=&r" (t), [u] "=&r" (u)
            : [vtx] "r" (cmd_vtx), [eol] "r" (cmd_eol)
            : "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7", "t", "memory"
        );
        return sq1;
    }
}

/** \brief Stream an indexed model strip from 32-byte PVR-aligned records (ksma_sqsend_rec_t)
    using SH-4 FSCHG 64-bit pairwise FMOV.D loads and pre-decrement SQ0/SQ1 stores, the command
    word stamped. FPSCR: any mode on entry, the caller's on exit.
    Alignment: verts MUST be 8-byte aligned; idx 2-byte aligned.
    Error bound: none. Bit-identical to ksma_sqsend_model_fmovd_ref: YES by execution in the
    interpreter. */
SHZ_FORCE_INLINE uint32_t ksma_sqsend_model_fmovd(uint32_t sq,
                                                     const ksma_sqsend_rec_t *verts,
                                                     const uint16_t *idx,
                                                     size_t count) SHZ_NOEXCEPT {
    if (count < 3u) return sq;
    KSMA_ASSERT_ALIGNED(verts, 8);
    KSMA_ASSERT_ALIGNED(idx, 2);
    {
        const uint16_t *ip = idx;
        size_t n = count - 1u;
        const uint32_t cmd_vtx = PVR_CMD_VERTEX;
        const uint32_t cmd_eol = PVR_CMD_VERTEX_EOL;
        const uint32_t toggle = 32u;
        uintptr_t p = 0u;
        uint32_t tmp = 0u;

        asm volatile(
            KSMA_SQSEND_FP_ENTER_("%[tmp]", "%[p]")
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
            KSMA_SQSEND_FP_LEAVE_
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
#define KSMA_SQSEND_GROUND_SWP_ASM_(SA, SB)                                   \
            KSMA_SQSEND_FP_ENTER_("%[t]", "%[u]")                             \
            "fschg\n\t"                                                          \
            /* Prologue: prime A0 into dr0..dr6 */                               \
            "fmov   @%[r0]+, dr0\n\t"                                            \
            "fmov   @%[r0]+, dr2\n\t"                                            \
            "fmov   @%[r0]+, dr4\n\t"                                            \
            "fmov   @%[r0]+, dr6\n\t"                                            \
            KSMA_SQSEND_ALIGN32_                                              \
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
            KSMA_SQSEND_FP_LEAVE_

/** \brief Software-pipelined FSCHG FMOV.D ground strip sender (v2, the default when
    KSMA_SQSEND_STAMP is 0): two vertices in flight (dr0..dr6 = vertex A, dr8..dr14 = vertex B).
    - 10 LS slots a vertex (4 loads, 4 stores, a source PREF, a queue PREF): an issue count, not
      a time (from a hand schedule from the SH7750 tables, which the interpreter
      agrees with; figures: wiki/methods/sq-vertex-submit.md).
    - The two queues are flushed a few cycles apart; every register stored was
      loaded well before.
    - Inputs: the records' own flags words are SENT (pass-through); only the strip's last vertex
      gets PVR_CMD_VERTEX_EOL. A record whose word is not PVR_CMD_VERTEX is wrong output, and 0 ends
      the TA's list (see KSMA_SQSEND_STAMP). oargb is sent as the record holds it.
    - FPSCR: any mode on entry; the caller's mode on exit. XMTRX is not touched; fr0..fr15
      are clobbered (GCC saves fr12..fr15 round it).
    Alignment: row0, row1 MUST be 8-byte aligned (the record type is 32-aligned).
    Error bound: none. Bit-identical to ksma_sqsend_ground_pass_ref: YES by execution in the
    interpreter (tests/sh4/sqsend_check.c, four builds). */
SHZ_FORCE_INLINE uint32_t ksma_sqsend_ground_fmovd_swp(uint32_t sq,
                                                          const ksma_sqsend_rec_t *row0,
                                                          const ksma_sqsend_rec_t *row1,
                                                          size_t cols) SHZ_NOEXCEPT {
    if (cols < 2u) return sq;
    KSMA_ASSERT_ALIGNED(row0, 8);
    KSMA_ASSERT_ALIGNED(row1, 8);
    {
        const ksma_sqsend_rec_t *r0 = row0;
        const ksma_sqsend_rec_t *r1 = row1;
        const ksma_sqsend_rec_t *pf0 = row0 + 2;
        const ksma_sqsend_rec_t *pf1 = row1 + 2;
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
            KSMA_SQSEND_GROUND_SWP_ASM_("", "")
            : [r0] "+&r" (r0), [r1] "+&r" (r1), [pf0] "+&r" (pf0), [pf1] "+&r" (pf1),
              [n] "+&r" (n), [sq0] "+&r" (sq0), [sq1] "+&r" (sq1), [t] "=&r" (t), [u] "=&r" (u)
            : [eol] "r" (cmd_eol)
            : "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7",
              "fr8", "fr9", "fr10", "fr11", "fr12", "fr13", "fr14", "fr15", "t", "memory"
        );
        return sq1;
    }
}

/** \brief ksma_sqsend_ground_fmovd_swp with the command word STAMPED: one more store a
    vertex (mov.l PVR_CMD_VERTEX over the record's flags word, before its flush), so the records'
    own flags words are never sent and a zeroed one cannot end the list. Same loads, same flushes;
    11 LS slots a vertex against 10. C reference: ksma_sqsend_ground_fmovd_ref. */
SHZ_FORCE_INLINE uint32_t ksma_sqsend_ground_fmovd_swp_stamp(uint32_t sq,
                                                                const ksma_sqsend_rec_t *row0,
                                                                const ksma_sqsend_rec_t *row1,
                                                                size_t cols) SHZ_NOEXCEPT {
    if (cols < 2u) return sq;
    KSMA_ASSERT_ALIGNED(row0, 8);
    KSMA_ASSERT_ALIGNED(row1, 8);
    {
        const ksma_sqsend_rec_t *r0 = row0;
        const ksma_sqsend_rec_t *r1 = row1;
        const ksma_sqsend_rec_t *pf0 = row0 + 2;
        const ksma_sqsend_rec_t *pf1 = row1 + 2;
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
            KSMA_SQSEND_GROUND_SWP_ASM_("mov.l  %[vtx], @%[sq0]\n\t", "mov.l  %[vtx], @%[sq1]\n\t")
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
    vertex as ksma_sqsend_ground_fmovd_swp, no front FP register clobbered (no
    fr12..fr15 saves in the caller). The ground kernel of the console runs' "FMOV.D v2 SWP"
    rows (wiki/methods/sq-vertex-submit.md), which is not the default.
    WARNING: CLOBBERS XMTRX (back FP bank xf0..xf15), which GCC is not told. Reload XMTRX before
    any later ftrv. Flags pass-through as in _swp. FPSCR: any mode on entry, the caller's on exit.
    Alignment: row0, row1 MUST be 8-byte aligned.
    Error bound: none. Bit-identical to ksma_sqsend_ground_pass_ref: YES by execution in the
    interpreter. */
SHZ_FORCE_INLINE uint32_t ksma_sqsend_ground_fmovd_swp_xmtrx(uint32_t sq,
                                                                const ksma_sqsend_rec_t *row0,
                                                                const ksma_sqsend_rec_t *row1,
                                                                size_t cols) SHZ_NOEXCEPT {
    if (cols < 2u) return sq;
    KSMA_ASSERT_ALIGNED(row0, 8);
    KSMA_ASSERT_ALIGNED(row1, 8);
    {
        const ksma_sqsend_rec_t *r0 = row0;
        const ksma_sqsend_rec_t *r1 = row1;
        const ksma_sqsend_rec_t *pf0 = row0 + 2;
        const ksma_sqsend_rec_t *pf1 = row1 + 2;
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
            KSMA_SQSEND_FP_ENTER_("%[t]", "%[u]")
            "fschg\n\t"
            "fmov   @%[r0]+, xd0\n\t"
            "fmov   @%[r0]+, xd2\n\t"
            "fmov   @%[r0]+, xd4\n\t"
            "fmov   @%[r0]+, xd6\n\t"
            KSMA_SQSEND_ALIGN32_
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
            KSMA_SQSEND_FP_LEAVE_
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
#define KSMA_SQSEND_MODEL_BATCH_ASM_(SB)                                      \
            KSMA_SQSEND_FP_ENTER_("%[tmp]", "%[pnxt]")                        \
            "fschg\n\t"                                                          \
            KSMA_SQSEND_ALIGN32_                                              \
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
            KSMA_SQSEND_ALIGN4_                                               \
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
            KSMA_SQSEND_FP_LEAVE_

/** \brief Software-pipelined FSCHG FMOV.D indexed model strip-batch sender (v2, the default
    behind ksma_sqsend_model and ksma_sqsend_model_batch when KSMA_SQSEND_STAMP is 0):
    - one FPSCR set-up for all nstrips strips; the next vertex's index decode and prefetch in the
      EX / MT slots of this vertex's stores: 11 LS slots a vertex (an issue
      count, not a time: see ksma_sqsend_ground_fmovd_swp; figures: wiki/methods/sq-vertex-submit.md).
    - Inputs: each record's own flags word is SENT (pass-through); a strip's last vertex gets
      PVR_CMD_VERTEX_EOL. oargb as the record holds it.
    - The queue address marches 32 bytes a vertex within a call (the return value is folded back
      to H'E0000000 or H'E0000020): keep a call under 262,144 vertices, or the address leaves the
      tile accelerator's 8 MB input window.
    - FPSCR: any mode on entry, the caller's on exit. Clobbers fr0..fr7.
    Alignment: verts 8-byte aligned; idx 2-byte aligned; slen >= 3.
    Error bound: none. Bit-identical to ksma_sqsend_model_batch_pass_ref: YES by execution in the
    interpreter. */
SHZ_FORCE_INLINE uint32_t ksma_sqsend_model_batch_fmovd_swp(uint32_t sq,
                                                               const ksma_sqsend_rec_t *verts,
                                                               const uint16_t *idx,
                                                               size_t nstrips,
                                                               size_t slen) SHZ_NOEXCEPT {
    if (!nstrips || slen < 3u) return sq;
    KSMA_ASSERT_ALIGNED(verts, 8);
    KSMA_ASSERT_ALIGNED(idx, 2);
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
            KSMA_SQSEND_MODEL_BATCH_ASM_("")
            : [ip] "+&r" (ip), [s] "+&r" (s), [sq] "+&r" (sq_run),
              [pcur] "=&r" (pcur), [pnxt] "=&r" (pnxt), [tmp] "=&r" (tmp), [n] "=&r" (n)
            : [verts] "r" (verts), [inner] "r" (inner), [eol] "r" (cmd_eol)
            : "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7", "t", "memory"
        );
        return (uint32_t)(0xe0000000u | (sq_run & 32u));
    }
}

/** \brief ksma_sqsend_model_batch_fmovd_swp with the command word STAMPED: one more
    store a vertex (mov.l PVR_CMD_VERTEX before the flush), so no record's flags word is sent.
    12 LS slots a vertex against 11. C reference: ksma_sqsend_model_batch_fmovd_ref. */
SHZ_FORCE_INLINE uint32_t ksma_sqsend_model_batch_fmovd_swp_stamp(uint32_t sq,
                                                                     const ksma_sqsend_rec_t *verts,
                                                                     const uint16_t *idx,
                                                                     size_t nstrips,
                                                                     size_t slen) SHZ_NOEXCEPT {
    if (!nstrips || slen < 3u) return sq;
    KSMA_ASSERT_ALIGNED(verts, 8);
    KSMA_ASSERT_ALIGNED(idx, 2);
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
            KSMA_SQSEND_MODEL_BATCH_ASM_("mov.l  %[vtx], @%[sq]\n\t")
            : [ip] "+&r" (ip), [s] "+&r" (s), [sq] "+&r" (sq_run),
              [pcur] "=&r" (pcur), [pnxt] "=&r" (pnxt), [tmp] "=&r" (tmp), [n] "=&r" (n)
            : [verts] "r" (verts), [inner] "r" (inner), [vtx] "r" (cmd_vtx), [eol] "r" (cmd_eol)
            : "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7", "t", "memory"
        );
        return (uint32_t)(0xe0000000u | (sq_run & 32u));
    }
}

/** \brief Zen 16-byte -> 32-byte indexed untextured model strip-batch SQ sender:
    - Reads 16-byte ksma_sqsend_mvtx_t ({x, y, iw, argb}): HALF the cold DRAM read
      bandwidth and HALF the OC footprint vs 32-byte PVR records (2 vertices per 32 B cache line).
    - Pure integer GP pipeline: ZERO fschg, ZERO FP/XMTRX clobbers, a "memory" clobber.
    - A hand count of cycles a vertex (12 LS slots, EX/MT/BR dual-issued, 0 load-use stalls,
      a gap between pref @sq and next SQ write) (figures: wiki/methods/sq-vertex-submit.md).
    - Pre-zeroes unused u/v/oargb (+16/+20/+28) in SQ0 & SQ1 once per batch; stamps flags, x, y,
      iw, argb on every vertex (EOL on the peeled final vertex of each strip).
    Alignment: verts 4-byte aligned (16-byte recommended); idx 2-byte aligned; slen >= 3.
    Error bound: none. Bit-identical to ksma_sqsend_model_batch_16b_ref: YES by execution in the
    interpreter (store queues that keep their contents, as the SH7750's do). */
SHZ_FORCE_INLINE uint32_t ksma_sqsend_model_batch_16b_swp(uint32_t sq,
                                                             const ksma_sqsend_mvtx_t *verts,
                                                             const uint16_t *idx,
                                                             size_t nstrips,
                                                             size_t slen) SHZ_NOEXCEPT {
    if (!nstrips || slen < 3u) return sq;
    KSMA_ASSERT_ALIGNED(verts, 4);
    KSMA_ASSERT_ALIGNED(idx, 2);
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
            KSMA_SQSEND_ALIGN32_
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
            KSMA_SQSEND_ALIGN4_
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
    - The same hand count of cycles a vertex (0 fschg, 0 FP/XMTRX clobbers, 13 GP
      regs, 0 stack spills) as ksma_sqsend_model_batch_16b_swp.
    - 2-stage pointer pipeline (pcur -> pnxt -> pnxt2) fires pref @pnxt2 two full vertices ahead
      with ZERO extra mov.w and ZERO idx over-read (peels final 2 vertices per strip).
    Alignment: verts 4-byte aligned (16-byte recommended); idx 2-byte aligned; slen >= 3.
    Error bound: none. Bit-identical to ksma_sqsend_model_batch_16b_ref: YES by execution in the
    interpreter. */
SHZ_FORCE_INLINE uint32_t ksma_sqsend_model_batch_16b_swp_pf2(uint32_t sq,
                                                                 const ksma_sqsend_mvtx_t *verts,
                                                                 const uint16_t *idx,
                                                                 size_t nstrips,
                                                                 size_t slen) SHZ_NOEXCEPT {
    if (!nstrips || slen < 3u) return sq;
    KSMA_ASSERT_ALIGNED(verts, 4);
    KSMA_ASSERT_ALIGNED(idx, 2);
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
            KSMA_SQSEND_ALIGN32_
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
            KSMA_SQSEND_ALIGN4_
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
    - Reads 16-byte ksma_sqsend_mvtx_t ({x, y, iw, argb}): HALF the cold DRAM footprint of
      32-byte records (1.6 KB/row for 100 cols -> shared row stays hot in 16 KB OC -> ~8 B DRAM
      read per emitted vertex, 4x less than linear 32 B pre_g!).
    - Computes u += du live in an FP register (dual-issued FREE with LS); pre-seeds strip-constant
      flags=VTX, v0/v1, and oargb=0 in SQ0 & SQ1 latches once per strip.
    - A hand count of cycles a vertex (22 LS slots / 2 vertices; figures: wiki/methods/sq-vertex-submit.md), 0 fschg, 0
      callee-saved FP clobbers, 0 XMTRX clobbers, SQ-flush separation, 64 B-ahead PREF.
      Its FADD runs in single precision whatever the caller's FPSCR.
    Alignment: row0, row1 4-byte aligned (16-byte recommended).
    Error bound: u matches u0 + c*du exactly when du is a power-of-two fraction, <= cols*0.5 ulp
    otherwise. Bit-identical to ksma_sqsend_ground_16b_ref (the same float sums): YES by
    execution in the interpreter, a PR = 1 entry included. */
SHZ_FORCE_INLINE uint32_t ksma_sqsend_ground_16b_swp(uint32_t sq,
                                                        const ksma_sqsend_mvtx_t *row0,
                                                        const ksma_sqsend_mvtx_t *row1,
                                                        size_t cols,
                                                        float u0, float du,
                                                        float v0, float v1) SHZ_NOEXCEPT {
    if (cols < 2u) return sq;
    KSMA_ASSERT_ALIGNED(row0, 4);
    KSMA_ASSERT_ALIGNED(row1, 4);
    {
        uint32_t sq0 = sq ^ 32u;
        uint32_t sq1 = sq;
        volatile uint32_t *p0 = (volatile uint32_t *)(uintptr_t)sq0;
        volatile uint32_t *p1 = (volatile uint32_t *)(uintptr_t)sq1;
        union { float f; uint32_t u; } bv0, bv1;
        const ksma_sqsend_mvtx_t *r0p = row0;
        const ksma_sqsend_mvtx_t *r1p = row1;
        const ksma_sqsend_mvtx_t *pf0 = row0 + 4;
        const ksma_sqsend_mvtx_t *pf1 = row1 + 4;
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
            KSMA_SQSEND_FP_ENTER_("%[t0]", "%[t1]")
            KSMA_SQSEND_ALIGN32_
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
            KSMA_SQSEND_FP_LEAVE_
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
SHZ_FORCE_INLINE uint32_t ksma_sqsend_rec_put_c(uint32_t sq, const ksma_sqsend_rec_t *src,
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

/* ---- Headers between strips ----------------------------------------------------------------- */

/** \brief Send one 32-byte header through the alternating store queue (sq ^= 32u) and burst it to
    the Tile Accelerator (PREF @sq): ksma_sqsend_rec_put_c with the header's own first word as the
    command word, so the eight words go as they are, with 32-bit loads and stores. The copy works
    for any 32-byte header the TA takes: a polygon, sprite, modifier volume or intensity polygon
    header, or a header kept as eight words.

    What follows a header must be the vertex kind that header names. The strip senders of this file
    send polygon vertices in the layout of KallistiOS's pvr_vertex_t (packed ARGB colour, 32-bit
    U and V), so before their strips send only a polygon header compiled for that layout. A sprite,
    modifier volume or intensity header is followed by its own kind of vertex, sent another way.

    A header can sit between strips inside one ksma_sqsend_begin / ksma_sqsend_end run: before
    the first strip, or after a strip's final (EOL) vertex, never inside a strip. It must be
    compiled for the list that is open, as with pvr_prim.

    Alignment: hdr a multiple of 4 bytes. A debug build checks it, and checks that the first word
    is not 0: a header that was never compiled reads as the TA's end-of-list command, and
    everything sent after it is lost (ksma_sqsend_hdr_word_bad). No FPU instruction is used, so
    FPSCR is not touched. SH4ZAM's shz_sq_memcpy32_1 sends one 32-byte block through a store queue
    too, but it needs the source on a multiple of 8 and uses FSCHG, which is valid only with
    FPSCR.PR = 0; this call has neither limit.
    Error bound: none (words copied as they are). Interpreter: header, strip, header, strip with
    the 32-byte and the 16-byte senders, all eight words of every transfer, and FPSCR as it was
    (tests/sh4/sqsend_check.c). */
SHZ_FORCE_INLINE uint32_t ksma_sqsend_hdr32(uint32_t sq, const void *SHZ_RESTRICT hdr) SHZ_NOEXCEPT {
    KSMA_ASSERT_ALIGNED(hdr, 4);
    assert(!ksma_sqsend_hdr_word_bad(hdr));
    return ksma_sqsend_rec_put_c(sq, (const ksma_sqsend_rec_t *)hdr, ((const shz_alias_uint32_t *)hdr)[0]);
}

/** \brief Send one compiled header (pvr_poly_compile, pvr_sprite_compile, pvr_mod_compile) through
    the alternating store queue: ksma_sqsend_hdr32 with KallistiOS's header type. In KallistiOS
    pvr_sprite_hdr_t, pvr_mod_hdr_t and pvr_poly_ic_hdr_t are the same type as pvr_poly_hdr_t
    (dc/pvr.h), so this call takes all four. Rules, alignment and error bound: ksma_sqsend_hdr32. */
/* kosmos:node
   id: ksma.sqsend.hdr
   title: SQ send header
   call: ksma_sqsend_hdr
   stage: step
   arg: sq runtime
   arg: hdr runtime
   out: return int "SQ address"
   see: README.md
*/
SHZ_FORCE_INLINE uint32_t ksma_sqsend_hdr(uint32_t sq, const pvr_poly_hdr_t *SHZ_RESTRICT hdr) SHZ_NOEXCEPT {
    return ksma_sqsend_hdr32(sq, hdr);
}

/** \brief Ground strip from records in plain C, the same words as
    ksma_sqsend_ground_fmovd_swp (stamp 0) or _swp_stamp (stamp 1) send, from records on any
    multiple of 4. Slower than the asm (the interpreter, cache hits,
    tests/sh4/sqsend_bench.c; figures: wiki/methods/sq-vertex-submit.md); for what the asm refuses. */
SHZ_INLINE uint32_t ksma_sqsend_ground_rec_c(uint32_t sq,
                                                const ksma_sqsend_rec_t *row0,
                                                const ksma_sqsend_rec_t *row1,
                                                size_t cols, int stamp) SHZ_NOEXCEPT {
    size_t c;

    if (cols < 2u) return sq;
    for (c = 0u; c < cols; c++) {
        sq = ksma_sqsend_rec_put_c(sq, &row0[c], stamp ? KSMA_SQSEND_CMD_VTX : row0[c].flags);
        sq = ksma_sqsend_rec_put_c(sq, &row1[c], c + 1u == cols ? KSMA_SQSEND_CMD_EOL
                                                    : stamp ? KSMA_SQSEND_CMD_VTX : row1[c].flags);
    }
    return sq;
}

/** \brief Model strip batch from records in plain C, the same words as
    ksma_sqsend_model_batch_fmovd_swp (stamp 0) or _swp_stamp (stamp 1). verts on any multiple
    of 4, idx on a multiple of 2. */
SHZ_INLINE uint32_t ksma_sqsend_model_batch_rec_c(uint32_t sq,
                                                     const ksma_sqsend_rec_t *verts,
                                                     const uint16_t *idx,
                                                     size_t nstrips,
                                                     size_t slen, int stamp) SHZ_NOEXCEPT {
    size_t s, i;

    if (!nstrips || slen < 3u) return sq;
    for (s = 0u; s < nstrips; s++, idx += slen) {
        for (i = 0u; i < slen; i++) {
            const ksma_sqsend_rec_t *v = &verts[idx[i]];
            sq = ksma_sqsend_rec_put_c(sq, v, i + 1u == slen ? KSMA_SQSEND_CMD_EOL
                                                 : stamp ? KSMA_SQSEND_CMD_VTX : v->flags);
        }
    }
    return sq;
}

/* ---- The defaults ------------------------------------------------------------------------- */

#if KSMA_SQSEND_STAMP
#define KSMA_SQSEND_FLAGS_OK_(bad) ((void)0)
#else
#define KSMA_SQSEND_FLAGS_OK_(bad) assert((bad) == 0u)
#endif

/** \brief Default textured ground strip sender. Records on a multiple of 8 (every array of the
    record type): ksma_sqsend_ground_fmovd_swp, or _swp_stamp when
    KSMA_SQSEND_STAMP is 1. Records off a multiple of 8 (a cast pointer): the same words through
    ksma_sqsend_ground_rec_c. The check is in every build (a test and a branch a call; GCC drops
    it where it can see the array); a debug build with the pass-through form also checks every
    record's flags word. Keeps XMTRX. */
SHZ_FORCE_INLINE uint32_t ksma_sqsend_ground(uint32_t sq,
                                                const ksma_sqsend_rec_t *row0,
                                                const ksma_sqsend_rec_t *row1,
                                                size_t cols) SHZ_NOEXCEPT {
    KSMA_SQSEND_FLAGS_OK_(cols < 2u ? 0u : ksma_sqsend_rec_flags_bad(row0, cols) + ksma_sqsend_rec_flags_bad(row1, cols - 1u));
    if (!KSMA_IS_ALIGNED((uintptr_t)row0 | (uintptr_t)row1, 8))
        return ksma_sqsend_ground_rec_c(sq, row0, row1, cols, KSMA_SQSEND_STAMP);
#if KSMA_SQSEND_STAMP
    return ksma_sqsend_ground_fmovd_swp_stamp(sq, row0, row1, cols);
#else
    return ksma_sqsend_ground_fmovd_swp(sq, row0, row1, cols);
#endif
}

/** \brief Default batched indexed model strip sender: ksma_sqsend_model_batch_fmovd_swp, or
    _swp_stamp when KSMA_SQSEND_STAMP is 1; records off a multiple of 8 through
    ksma_sqsend_model_batch_rec_c. As ksma_sqsend_ground for the checks. */
SHZ_FORCE_INLINE uint32_t ksma_sqsend_model_batch(uint32_t sq,
                                                     const ksma_sqsend_rec_t *verts,
                                                     const uint16_t *idx,
                                                     size_t nstrips,
                                                     size_t slen) SHZ_NOEXCEPT {
    KSMA_SQSEND_FLAGS_OK_(slen < 3u ? 0u : ksma_sqsend_rec_flags_bad_idx(verts, idx, nstrips, slen));
    if (!KSMA_IS_ALIGNED(verts, 8))
        return ksma_sqsend_model_batch_rec_c(sq, verts, idx, nstrips, slen, KSMA_SQSEND_STAMP);
#if KSMA_SQSEND_STAMP
    return ksma_sqsend_model_batch_fmovd_swp_stamp(sq, verts, idx, nstrips, slen);
#else
    return ksma_sqsend_model_batch_fmovd_swp(sq, verts, idx, nstrips, slen);
#endif
}

/** \brief Default single indexed model strip sender: ksma_sqsend_model_batch with one strip
    (an FPSCR set-up a strip; for a mesh of many strips call the batch once). */
SHZ_FORCE_INLINE uint32_t ksma_sqsend_model(uint32_t sq,
                                               const ksma_sqsend_rec_t *verts,
                                               const uint16_t *idx,
                                               size_t count) SHZ_NOEXCEPT {
    return ksma_sqsend_model_batch(sq, verts, idx, 1u, count);
}

#endif /* _arch_dreamcast */

#ifdef __cplusplus
}
#endif

#endif /* KSMA_SQSEND_H */
