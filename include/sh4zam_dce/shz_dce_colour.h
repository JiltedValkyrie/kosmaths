/* SH4ZAM-DCE: batched vertex colour shading (SWAR saturated add, compact L1 palette, PREF + MOVCA)

   shz_dce_colour.h
   Based on SH4ZAM by Falco Girgis (https://github.com/gyrovorbis/sh4zam).
   Copyright (c) 2025, 2026 Falco Girgis and SH4ZAM Contributors.
   MIT License: see ../../LICENSE.
   NOT affiliated with, endorsed by or maintained by Falco Girgis or the SH4ZAM
   project. Report problems with this library to SH4DER-PVR, not to them.
*/

/** \file    shz_dce_colour.h
    \brief   Batched ground and model vertex colour shading for the Dreamcast SH-4.

    Two bottlenecks govern per-vertex lighting colour on the SH-4:
    1. Writing a 4-byte ARGB8888 output array sequentially without MOVCA reads every cold
       32-byte cache line from DRAM before overwriting all 8 colours (2x DRAM traffic).
    2. Indexing two 64 KB palette LUTs (mlut_a[64][256] and mlut_s[64][256] = 128 KB total)
       thrashes the 16 KB direct-mapped SH-4 operand cache on every material/AO/sun jump,
       and when the two tables sit 64 KB apart (0 mod 16 KB) they evict each other on every
       vertex whose AO and sun bytes are within 8.

    This header provides:
    - shz_dce_colour_ground(): 256-entry L1-resident ambient+sun LUT blend with branchless SWAR
      saturated 8-bit RGB addition, SHZ_PREFETCH, and shz_dcache_alloc_line (MOVCA) every 8 verts.
    - shz_dce_colour_models(): replaces the 128 KB dual LUT with a 512-byte (64 x 8 B) L1-resident
      pre-multiplied palette (shz_dce_colour_pal_t), computing (ar*a + sr*d + 128) >> 8 with
      branchless saturation, SHZ_PREFETCH, and MOVCA.

    Alignment:
    - Output uint32_t *out: 4-byte minimum; 32-byte aligned enables MOVCA (8 verts/line).
    - Input uint8_t arrays: 1-byte aligned (32-byte recommended).
    - LUT / palette arrays: 4-byte aligned (32-byte recommended).

    Error bound:
    - shz_dce_colour_ground(): exact (bit-identical to per-channel min(a + b, 255)).
    - shz_dce_colour_models(): within +/- 1 LSB per channel of float albedo*(amb*a + sun*d)*255.
    Bit-identical to _c reference: YES for both routines.

    Status: NOT RUN on a real console yet (console spike: demo/psm/sqbench/sqcol_spike.c).
    Version: v0.10
    The effect: nothing on screen (identical or +/-1 LSB vertex ARGB8888). Fewer SH-4 cache misses.
    Use it for: shading thousands of ground or model vertices per frame on the Dreamcast.
*/

#ifndef SHZ_DCE_COLOUR_H
#define SHZ_DCE_COLOUR_H

#include "shz_dce_cdefs.h"

#ifdef __cplusplus
extern "C" {
#endif

/** \brief Compact 8-byte pre-multiplied material entry (64 entries = 512 bytes = 16 OC lines). */
typedef struct shz_dce_colour_pal {
    uint8_t ar, ag, ab, pad0;
    uint8_t sr, sg, sb, pad1;
} shz_dce_colour_pal_t;

typedef char shz_dce_colour_chk_pal_[sizeof(shz_dce_colour_pal_t) == 8u ? 1 : -1];

/** \brief Branchless SWAR saturated ARGB8888 RGB addition (alpha forced to 0xFF).
    Bit-identical to per-channel min(a_c + b_c, 255). Error bound: none. */
SHZ_FORCE_INLINE uint32_t shz_dce_colour_rgb_add(uint32_t a, uint32_t b) SHZ_NOEXCEPT {
    uint32_t rb = (a & 0x00ff00ffu) + (b & 0x00ff00ffu);
    uint32_t g  = (a & 0x0000ff00u) + (b & 0x0000ff00u);

    rb |= ((rb >> 8) & 0x00010001u) * 0xffu;
    g  |= ((g  >> 8) & 0x00000100u) * 0xffu;
    return 0xff000000u | (rb & 0x00ff00ffu) | (g & 0x0000ff00u);
}

/** \brief Build compact 8-byte palette entries from float albedos pal[n][3], amb[3], sunc[3]. */
SHZ_INLINE void shz_dce_colour_pal_build(shz_dce_colour_pal_t *SHZ_RESTRICT dst,
                                         const float (*pal)[3],
                                         size_t n,
                                         const float amb[3],
                                         const float sunc[3]) SHZ_NOEXCEPT {
    size_t k;

    for (k = 0u; k < n; k++) {
        const float ar = shz_clampf(pal[k][0] * amb[0],  0.0f, 1.0f) * 255.0f + 0.5f;
        const float ag = shz_clampf(pal[k][1] * amb[1],  0.0f, 1.0f) * 255.0f + 0.5f;
        const float ab = shz_clampf(pal[k][2] * amb[2],  0.0f, 1.0f) * 255.0f + 0.5f;
        const float sr = shz_clampf(pal[k][0] * sunc[0], 0.0f, 1.0f) * 255.0f + 0.5f;
        const float sg = shz_clampf(pal[k][1] * sunc[1], 0.0f, 1.0f) * 255.0f + 0.5f;
        const float sb = shz_clampf(pal[k][2] * sunc[2], 0.0f, 1.0f) * 255.0f + 0.5f;

        dst[k].ar = (uint8_t)ar; dst[k].ag = (uint8_t)ag; dst[k].ab = (uint8_t)ab; dst[k].pad0 = 0u;
        dst[k].sr = (uint8_t)sr; dst[k].sg = (uint8_t)sg; dst[k].sb = (uint8_t)sb; dst[k].pad1 = 0u;
    }
}

/** \brief Plain-C reference ground colour pass: out[i] = rgb_add(lut_a[ao[i]], lut_s[lit[i]]). */
SHZ_INLINE void shz_dce_colour_ground_c(uint32_t *SHZ_RESTRICT out,
                                        const uint8_t *SHZ_RESTRICT ao,
                                        const uint8_t *SHZ_RESTRICT lit,
                                        const uint32_t *lut_a,
                                        const uint32_t *lut_s,
                                        size_t n) SHZ_NOEXCEPT {
    size_t i;

    if (!n) return;
    SHZ_DCE_ASSERT_ALIGNED(out, 4);
    SHZ_DCE_ASSERT_ALIGNED(lut_a, 4);
    SHZ_DCE_ASSERT_ALIGNED(lut_s, 4);
    for (i = 0u; i < n; i++) {
        out[i] = shz_dce_colour_rgb_add(lut_a[ao[i]], lut_s[lit[i]]);
    }
}

/** \brief Batched ground colour pass with SHZ_PREFETCH and MOVCA (8 verts per 32-byte line).
    Bit-identical to shz_dce_colour_ground_c: YES. Error bound: none. */
SHZ_INLINE void shz_dce_colour_ground(uint32_t *SHZ_RESTRICT out,
                                      const uint8_t *SHZ_RESTRICT ao,
                                      const uint8_t *SHZ_RESTRICT lit,
                                      const uint32_t *lut_a,
                                      const uint32_t *lut_s,
                                      size_t n) SHZ_NOEXCEPT {
    const int alloc = SHZ_DCE_IS_ALIGNED(out, 32);
    size_t i = 0u;

    if (!n) return;
    SHZ_DCE_ASSERT_ALIGNED(out, 4);
    SHZ_DCE_ASSERT_ALIGNED(lut_a, 4);
    SHZ_DCE_ASSERT_ALIGNED(lut_s, 4);

    if (alloc) {
        const size_t n8 = n & ~(size_t)7u;
        for (; i < n8; i += 8u) {
            if (i + 32u < n) {
                SHZ_PREFETCH(&ao[i + 32u]);
                SHZ_PREFETCH(&lit[i + 32u]);
            }
            shz_dcache_alloc_line(&out[i]);
            out[i + 0u] = shz_dce_colour_rgb_add(lut_a[ao[i + 0u]], lut_s[lit[i + 0u]]);
            out[i + 1u] = shz_dce_colour_rgb_add(lut_a[ao[i + 1u]], lut_s[lit[i + 1u]]);
            out[i + 2u] = shz_dce_colour_rgb_add(lut_a[ao[i + 2u]], lut_s[lit[i + 2u]]);
            out[i + 3u] = shz_dce_colour_rgb_add(lut_a[ao[i + 3u]], lut_s[lit[i + 3u]]);
            out[i + 4u] = shz_dce_colour_rgb_add(lut_a[ao[i + 4u]], lut_s[lit[i + 4u]]);
            out[i + 5u] = shz_dce_colour_rgb_add(lut_a[ao[i + 5u]], lut_s[lit[i + 5u]]);
            out[i + 6u] = shz_dce_colour_rgb_add(lut_a[ao[i + 6u]], lut_s[lit[i + 6u]]);
            out[i + 7u] = shz_dce_colour_rgb_add(lut_a[ao[i + 7u]], lut_s[lit[i + 7u]]);
        }
    }
    for (; i < n; i++) {
        out[i] = shz_dce_colour_rgb_add(lut_a[ao[i]], lut_s[lit[i]]);
    }
}

/** \brief Compute one ARGB8888 colour from a compact 8-byte palette entry and AO/sun bytes. */
SHZ_FORCE_INLINE uint32_t shz_dce_colour_eval_one(const shz_dce_colour_pal_t *p,
                                                  uint32_t a,
                                                  uint32_t d) SHZ_NOEXCEPT {
    uint32_t r = ((uint32_t)p->ar * a + (uint32_t)p->sr * d + 128u) >> 8;
    uint32_t g = ((uint32_t)p->ag * a + (uint32_t)p->sg * d + 128u) >> 8;
    uint32_t b = ((uint32_t)p->ab * a + (uint32_t)p->sb * d + 128u) >> 8;

    if (r > 255u) r = 255u;
    if (g > 255u) g = 255u;
    if (b > 255u) b = 255u;
    return 0xff000000u | (r << 16) | (g << 8) | b;
}

/** \brief Plain-C reference model colour pass from compact L1-resident palette (zero 128 KB LUT). */
SHZ_INLINE void shz_dce_colour_models_c(uint32_t *SHZ_RESTRICT out,
                                        const uint8_t *SHZ_RESTRICT kind,
                                        const uint8_t *SHZ_RESTRICT ao,
                                        const uint8_t *SHZ_RESTRICT lit,
                                        const shz_dce_colour_pal_t *pal,
                                        size_t pal_n,
                                        size_t n) SHZ_NOEXCEPT {
    size_t i;

    if (!n || !pal_n) return;
    SHZ_DCE_ASSERT_ALIGNED(out, 4);
    SHZ_DCE_ASSERT_ALIGNED(pal, 4);
    for (i = 0u; i < n; i++) {
        const size_t k = kind[i] < pal_n ? (size_t)kind[i] : 0u;
        out[i] = shz_dce_colour_eval_one(&pal[k], ao[i], lit[i]);
    }
}

/** \brief Batched model colour pass from compact L1-resident palette with SHZ_PREFETCH + MOVCA.
    Eliminates 128 KB mlut_a/mlut_s OC thrashing. Bit-identical to shz_dce_colour_models_c: YES. */
SHZ_INLINE void shz_dce_colour_models(uint32_t *SHZ_RESTRICT out,
                                      const uint8_t *SHZ_RESTRICT kind,
                                      const uint8_t *SHZ_RESTRICT ao,
                                      const uint8_t *SHZ_RESTRICT lit,
                                      const shz_dce_colour_pal_t *pal,
                                      size_t pal_n,
                                      size_t n) SHZ_NOEXCEPT {
    const int alloc = SHZ_DCE_IS_ALIGNED(out, 32);
    size_t i = 0u;

    if (!n || !pal_n) return;
    SHZ_DCE_ASSERT_ALIGNED(out, 4);
    SHZ_DCE_ASSERT_ALIGNED(pal, 4);

    if (alloc) {
        const size_t n8 = n & ~(size_t)7u;
        for (; i < n8; i += 8u) {
            size_t j;
            if (i + 32u < n) {
                SHZ_PREFETCH(&kind[i + 32u]);
                SHZ_PREFETCH(&ao[i + 32u]);
                SHZ_PREFETCH(&lit[i + 32u]);
            }
            shz_dcache_alloc_line(&out[i]);
            for (j = 0u; j < 8u; j++) {
                const size_t idx = i + j;
                const size_t k = kind[idx] < pal_n ? (size_t)kind[idx] : 0u;
                out[idx] = shz_dce_colour_eval_one(&pal[k], ao[idx], lit[idx]);
            }
        }
    }
    for (; i < n; i++) {
        const size_t k = kind[i] < pal_n ? (size_t)kind[i] : 0u;
        out[i] = shz_dce_colour_eval_one(&pal[k], ao[i], lit[i]);
    }
}

#ifdef __cplusplus
}
#endif

#endif /* SHZ_DCE_COLOUR_H */
