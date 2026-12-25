/* KOSMOS Maths: 2D video block, motion compensation, YUV420 MB packing, and RGB565 helpers

   ksma_block2d.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM
*/

/** \file    ksma_block2d.h
    \brief   Reusable 2D pixel-block primitives for video decoders and texture packers
             on Dreamcast SH-4, built directly on SH4ZAM memory/cache primitives.

    Provides:
    - Fast integer clamps and branchless SWAR 4-byte average (ksma_swar_avg4_u8).
    - RGB565 pack / unpack and block-exponent atlas packing.
    - Half-pel 2D motion compensation with an unclamped fast interior path
      (SHZ_PREFETCH + shz_memcpy8 + SWAR average) and a clamped edge fallback.
    - Planar YUV420 macroblock MC using ISO/IEC 13818-2 chroma truncation (/ 2).
    - 8x8 intra store and saturating residual add.
    - Holly PVR_TA_YUV_CONV 384-byte YUV420 macroblock row packer (U 64B, V 64B, Y 256B).
    - Fixed-point YUV420 -> RGB8 / signed residual conversion matching Holly's YUV422 matrix.

    Alignment: plane pointers 1-byte minimum (8-byte enables shz_memcpy8, 32-byte enables
    MOVCA line allocation in the PVR MB packer).
    Error bound: exact integer arithmetic throughout.
    Bit-identical to scalar integer references: YES.

    Version: v0.10
    The effect: nothing on screen. Fast, readable block-level video primitives.
    Use it for: MPEG-2 or similar block-based decoders and dynamic YUV texture uploaders.
*/

#ifndef KSMA_BLOCK2D_H
#define KSMA_BLOCK2D_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ksma_cdefs.h"
#include "ksma_fill.h"

#ifdef __cplusplus
extern "C" {
#endif

/** \name Holly YUV422 10-bit fixed-point decode constants
    @{ */
#define KSMA_YUV_CHROMA_ZERO   128
#define KSMA_YUV_FIX_SHIFT     10
#define KSMA_YUV_FIX_HALF      512
#define KSMA_YUV_R_FROM_V      1404
#define KSMA_YUV_G_FROM_V      715
#define KSMA_YUV_G_FROM_U      344
#define KSMA_YUV_B_FROM_U      1774
/** @} */

/** \name Holly PVR_TA_YUV_CONV 4:2:0 macroblock layout
    @{ */
#define KSMA_PVR_YUV_MB_BYTES  384u
#define KSMA_PVR_YUV_U_OFF     0u
#define KSMA_PVR_YUV_V_OFF     64u
#define KSMA_PVR_YUV_Y_OFF     128u
/** @} */

/** \brief 8-bit 2D pixel plane descriptor. */
typedef struct ksma_plane_u8 {
    uint8_t *data;
    uint32_t stride;
    uint32_t width;
    uint32_t height;
} ksma_plane_u8_t;

/** \brief Planar YUV 4:2:0 image descriptor (chroma dimensions are half luma). */
typedef struct ksma_yuv420 {
    ksma_plane_u8_t y;
    ksma_plane_u8_t cb;
    ksma_plane_u8_t cr;
} ksma_yuv420_t;

/** \brief Build a tightly packed 8-bit plane descriptor (stride == width). */
SHZ_FORCE_INLINE ksma_plane_u8_t ksma_plane_u8_make(uint8_t *data,
                                                    uint32_t width,
                                                    uint32_t height) SHZ_NOEXCEPT {
    ksma_plane_u8_t p = { data, width, width, height };
    return p;
}

/** \brief Build a tightly packed planar YUV 4:2:0 descriptor. */
SHZ_FORCE_INLINE ksma_yuv420_t ksma_yuv420_make(uint8_t *y,
                                                uint8_t *cb,
                                                uint8_t *cr,
                                                uint32_t width,
                                                uint32_t height) SHZ_NOEXCEPT {
    const uint32_t cw = width >> 1;
    const uint32_t ch = height >> 1;
    ksma_yuv420_t img = {
        ksma_plane_u8_make(y,  width, height),
        ksma_plane_u8_make(cb, cw,    ch),
        ksma_plane_u8_make(cr, cw,    ch)
    };
    return img;
}

/** \brief Branchless clamp of a signed integer to [0, 255]. Exact. */
SHZ_FORCE_INLINE uint8_t ksma_clamp_u8(int32_t v) SHZ_NOEXCEPT {
    return ((uint32_t)v <= 255u) ? (uint8_t)v : (uint8_t)(v < 0 ? 0u : 255u);
}

/** \brief Clamp a signed integer to [lo, hi]. Exact. */
SHZ_FORCE_INLINE int32_t ksma_clamp_i32(int32_t v, int32_t lo, int32_t hi) SHZ_NOEXCEPT {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

/** \brief Branchless SWAR rounded average of four packed uint8 bytes: (a + b + 1) >> 1. */
SHZ_FORCE_INLINE uint32_t ksma_swar_avg4_u8(uint32_t a, uint32_t b) SHZ_NOEXCEPT {
    return (a | b) - (((a ^ b) & 0xfefefefeu) >> 1);
}

/** \brief Pack 8-bit R, G, B channels into RGB565. */
SHZ_FORCE_INLINE uint16_t ksma_rgb565_pack(uint32_t r, uint32_t g, uint32_t b) SHZ_NOEXCEPT {
    return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

/** \brief Unpack RGB565 to 8-bit R, G, B with bit replication. */
SHZ_FORCE_INLINE void ksma_rgb565_unpack(uint16_t px,
                                         uint32_t *r,
                                         uint32_t *g,
                                         uint32_t *b) SHZ_NOEXCEPT {
    const uint32_t r5 = (px >> 11) & 31u;
    const uint32_t g6 = (px >> 5) & 63u;
    const uint32_t b5 = px & 31u;

    *r = (r5 << 3) | (r5 >> 2);
    *g = (g6 << 2) | (g6 >> 4);
    *b = (b5 << 3) | (b5 >> 2);
}

/** \brief Pick a power-of-two block-exponent left-shift (0..3) fitting max_abs in uint8. */
SHZ_FORCE_INLINE uint8_t ksma_block_exp_shift(int32_t max_abs) SHZ_NOEXCEPT {
    if (max_abs <= 31)  return 3u;
    if (max_abs <= 63)  return 2u;
    if (max_abs <= 127) return 1u;
    return 0u;
}

/** \brief Pack one 8x8 RGB8 block into an RGB565 texture atlas cell. */
SHZ_INLINE void ksma_rgb565_pack_block8x8(uint16_t *SHZ_RESTRICT atlas,
                                          uint32_t atlas_w,
                                          uint32_t atlas_cols,
                                          uint32_t atlas_idx,
                                          const uint8_t r[64],
                                          const uint8_t g[64],
                                          const uint8_t b[64]) SHZ_NOEXCEPT {
    const uint32_t bx = (atlas_idx % atlas_cols) * 8u;
    const uint32_t by = (atlas_idx / atlas_cols) * 8u;
    uint32_t y, x;

    for (y = 0u; y < 8u; y++) {
        uint16_t *row = atlas + (by + y) * atlas_w + bx;
        for (x = 0u; x < 8u; x++) {
            const uint32_t k = y * 8u + x;
            row[x] = ksma_rgb565_pack(r[k], g[k], b[k]);
        }
    }
}

/* Clamped edge fallback for motion compensation when a vector reaches outside the plane. */
SHZ_INLINE void ksma_mc_block_u8_clamped_(const ksma_plane_u8_t *dst,
                                          const ksma_plane_u8_t *src,
                                          int x0, int y0, int bw, int bh,
                                          int ix, int iy, int hx, int hy,
                                          bool avg) SHZ_NOEXCEPT {
    const int iw = (int)src->width;
    const int ih = (int)src->height;
    int y, x;

    for (y = 0; y < bh; y++) {
        const int sy0 = ksma_clamp_i32(iy + y, 0, ih - 1);
        const int sy1 = ksma_clamp_i32(sy0 + hy, 0, ih - 1);
        const uint8_t *r0 = src->data + (uint32_t)sy0 * src->stride;
        const uint8_t *r1 = src->data + (uint32_t)sy1 * src->stride;
        uint8_t *d = dst->data + (uint32_t)(y0 + y) * dst->stride + (uint32_t)x0;

        for (x = 0; x < bw; x++) {
            const int sx0 = ksma_clamp_i32(ix + x, 0, iw - 1);
            const int sx1 = ksma_clamp_i32(sx0 + hx, 0, iw - 1);
            uint32_t p;

            if (!hx && !hy) {
                p = r0[sx0];
            } else if (hx && !hy) {
                p = ((uint32_t)r0[sx0] + (uint32_t)r0[sx1] + 1u) >> 1;
            } else if (!hx && hy) {
                p = ((uint32_t)r0[sx0] + (uint32_t)r1[sx0] + 1u) >> 1;
            } else {
                p = ((uint32_t)r0[sx0] + (uint32_t)r0[sx1] +
                     (uint32_t)r1[sx0] + (uint32_t)r1[sx1] + 2u) >> 2;
            }
            d[x] = avg ? (uint8_t)(((uint32_t)d[x] + p + 1u) >> 1) : (uint8_t)p;
        }
    }
}

/** \brief Half-pel 2D motion compensation on an 8-bit plane.
    Uses a fast unclamped interior path with SHZ_PREFETCH, shz_memcpy8, and SWAR
    4-byte averaging, falling back to clamped edge handling near borders. Exact. */
SHZ_INLINE void ksma_mc_block_u8(const ksma_plane_u8_t *dst,
                                 const ksma_plane_u8_t *src,
                                 int x0, int y0, int bw, int bh,
                                 int mv_x, int mv_y, bool avg) SHZ_NOEXCEPT {
    const int ix = x0 + (mv_x >> 1);
    const int iy = y0 + (mv_y >> 1);
    const int hx = mv_x & 1;
    const int hy = mv_y & 1;
    int y, x;

    if (ix < 0 || iy < 0 ||
        ix + bw + hx > (int)src->width ||
        iy + bh + hy > (int)src->height) {
        ksma_mc_block_u8_clamped_(dst, src, x0, y0, bw, bh, ix, iy, hx, hy, avg);
        return;
    }

    for (y = 0; y < bh; y++) {
        const uint8_t *r0 = src->data + (uint32_t)(iy + y) * src->stride + (uint32_t)ix;
        const uint8_t *r1 = r0 + src->stride;
        uint8_t *d = dst->data + (uint32_t)(y0 + y) * dst->stride + (uint32_t)x0;

        if (y + 1 < bh) {
            SHZ_PREFETCH(r1);
        }

        if (!hx && !hy) {
            if (!avg) {
                if ((bw & 7) == 0 && KSMA_IS_ALIGNED(d, 8) && KSMA_IS_ALIGNED(r0, 8)) {
                    shz_memcpy8(d, r0, (size_t)bw);
                } else {
                    shz_memcpy(d, r0, (size_t)bw);
                }
            } else if ((bw & 3) == 0 && KSMA_IS_ALIGNED(d, 4) && KSMA_IS_ALIGNED(r0, 4)) {
                shz_alias_uint32_t *d4 = (shz_alias_uint32_t *)(void *)d;
                const shz_alias_uint32_t *s4 = (const shz_alias_uint32_t *)(const void *)r0;
                for (x = 0; x < (bw >> 2); x++) {
                    d4[x] = ksma_swar_avg4_u8(d4[x], s4[x]);
                }
            } else {
                for (x = 0; x < bw; x++) {
                    d[x] = (uint8_t)(((uint32_t)d[x] + (uint32_t)r0[x] + 1u) >> 1);
                }
            }
        } else if (hx && !hy) {
            for (x = 0; x < bw; x++) {
                uint32_t p = ((uint32_t)r0[x] + (uint32_t)r0[x + 1] + 1u) >> 1;
                d[x] = avg ? (uint8_t)(((uint32_t)d[x] + p + 1u) >> 1) : (uint8_t)p;
            }
        } else if (!hx && hy) {
            if ((bw & 3) == 0 && KSMA_IS_ALIGNED(d, 4) && KSMA_IS_ALIGNED(r0, 4) && KSMA_IS_ALIGNED(r1, 4)) {
                shz_alias_uint32_t *d4 = (shz_alias_uint32_t *)(void *)d;
                const shz_alias_uint32_t *a4 = (const shz_alias_uint32_t *)(const void *)r0;
                const shz_alias_uint32_t *b4 = (const shz_alias_uint32_t *)(const void *)r1;
                for (x = 0; x < (bw >> 2); x++) {
                    const uint32_t p4 = ksma_swar_avg4_u8(a4[x], b4[x]);
                    d4[x] = avg ? ksma_swar_avg4_u8(d4[x], p4) : p4;
                }
            } else {
                for (x = 0; x < bw; x++) {
                    uint32_t p = ((uint32_t)r0[x] + (uint32_t)r1[x] + 1u) >> 1;
                    d[x] = avg ? (uint8_t)(((uint32_t)d[x] + p + 1u) >> 1) : (uint8_t)p;
                }
            }
        } else {
            for (x = 0; x < bw; x++) {
                uint32_t p = ((uint32_t)r0[x] + (uint32_t)r0[x + 1] +
                              (uint32_t)r1[x] + (uint32_t)r1[x + 1] + 2u) >> 2;
                d[x] = avg ? (uint8_t)(((uint32_t)d[x] + p + 1u) >> 1) : (uint8_t)p;
            }
        }
    }
}

/** \brief Motion-compensate one 16x16 YUV 4:2:0 macroblock (chroma MV uses / 2 truncation
    toward zero per ISO/IEC 13818-2 section 7.6.3.7). Exact. */
SHZ_INLINE void ksma_mc_yuv420_mb(const ksma_yuv420_t *dst,
                                  const ksma_yuv420_t *src,
                                  uint32_t mb_x, uint32_t mb_y,
                                  int mv_x, int mv_y, bool avg) SHZ_NOEXCEPT {
    const int lx = (int)mb_x * 16;
    const int ly = (int)mb_y * 16;
    const int cx = (int)mb_x * 8;
    const int cy = (int)mb_y * 8;
    const int cmvx = (mv_x + (mv_x < 0 ? 1 : 0)) >> 1;
    const int cmvy = (mv_y + (mv_y < 0 ? 1 : 0)) >> 1;

    ksma_mc_block_u8(&dst->y,  &src->y,  lx, ly, 16, 16, mv_x, mv_y, avg);
    ksma_mc_block_u8(&dst->cb, &src->cb, cx, cy,  8,  8, cmvx, cmvy, avg);
    ksma_mc_block_u8(&dst->cr, &src->cr, cx, cy,  8,  8, cmvx, cmvy, avg);
}

/** \brief Store an 8x8 intra block of signed samples clamped to [0, 255]. Exact. */
SHZ_INLINE void ksma_block8x8_store_u8(const ksma_plane_u8_t *dst,
                                       int x0, int y0,
                                       const int16_t blk[64]) SHZ_NOEXCEPT {
    int y, x;
    for (y = 0; y < 8; y++) {
        uint8_t *d = dst->data + (uint32_t)(y0 + y) * dst->stride + (uint32_t)x0;
        const int16_t *s = blk + y * 8;
        for (x = 0; x < 8; x++) {
            d[x] = ksma_clamp_u8((int32_t)s[x]);
        }
    }
}

/** \brief Add an 8x8 residual block onto dst with saturation to [0, 255]. Exact. */
SHZ_INLINE void ksma_block8x8_add_u8(const ksma_plane_u8_t *dst,
                                     int x0, int y0,
                                     const int16_t blk[64]) SHZ_NOEXCEPT {
    int y, x;
    for (y = 0; y < 8; y++) {
        uint8_t *d = dst->data + (uint32_t)(y0 + y) * dst->stride + (uint32_t)x0;
        const int16_t *s = blk + y * 8;
        for (x = 0; x < 8; x++) {
            d[x] = ksma_clamp_u8((int32_t)d[x] + (int32_t)s[x]);
        }
    }
}

/** \brief Pack one row of YUV 4:2:0 macroblocks into Holly's 384-byte PVR_TA_YUV_CONV format
    (64B U + 64B V + 256B Y), zero-padding columns mb_x >= mb_w up to dst_mb_w. Exact. */
SHZ_INLINE void ksma_yuv420_pack_pvr_mb_row(uint8_t *SHZ_RESTRICT dst_mb,
                                            uint32_t dst_mb_w,
                                            const ksma_yuv420_t *src,
                                            uint32_t mb_w,
                                            uint32_t mb_y) SHZ_NOEXCEPT {
    const uint32_t y_stride = src->y.stride;
    const uint32_t c_stride = src->cb.stride;
    uint32_t mb_x, r;

    for (mb_x = 0u; mb_x < dst_mb_w; mb_x++) {
        uint8_t *out = dst_mb + mb_x * KSMA_PVR_YUV_MB_BYTES;

        if (mb_x >= mb_w) {
            if (KSMA_IS_ALIGNED(out, 8)) {
                shz_memset8(out, 0u, KSMA_PVR_YUV_MB_BYTES);
            } else {
                ksma_zero_bytes(out, KSMA_PVR_YUV_MB_BYTES);
            }
            continue;
        }

        if (KSMA_IS_ALIGNED(out, 32)) {
            uint32_t off;
            for (off = 0u; off < KSMA_PVR_YUV_MB_BYTES; off += 32u) {
                shz_dcache_alloc_line(out + off);
            }
        }

        {
            const uint8_t *u_src = src->cb.data + (mb_y * 8u) * c_stride + mb_x * 8u;
            const uint8_t *v_src = src->cr.data + (mb_y * 8u) * c_stride + mb_x * 8u;
            const uint8_t *y_src = src->y.data  + (mb_y * 16u) * y_stride + mb_x * 16u;

            for (r = 0u; r < 8u; r++) {
                uint8_t *du = out + KSMA_PVR_YUV_U_OFF + r * 8u;
                uint8_t *dv = out + KSMA_PVR_YUV_V_OFF + r * 8u;
                if (KSMA_IS_ALIGNED(du, 8) && KSMA_IS_ALIGNED(u_src, 8)) {
                    shz_memcpy8(du, u_src, 8u);
                } else {
                    shz_memcpy(du, u_src, 8u);
                }
                if (KSMA_IS_ALIGNED(dv, 8) && KSMA_IS_ALIGNED(v_src, 8)) {
                    shz_memcpy8(dv, v_src, 8u);
                } else {
                    shz_memcpy(dv, v_src, 8u);
                }
                u_src += c_stride;
                v_src += c_stride;
            }
            {
                /* Holly PVR_TA_YUV_CONV expects luma as 4x(8x8) sub-blocks: Y0, Y1, Y2, Y3. */
                uint32_t b;
                for (b = 0u; b < 4u; b++) {
                    const uint8_t *ys = y_src + ((b >> 1) * 8u) * y_stride + (b & 1u) * 8u;
                    uint8_t *dy = out + KSMA_PVR_YUV_Y_OFF + b * 64u;
                    for (r = 0u; r < 8u; r++) {
                        if (KSMA_IS_ALIGNED(dy, 8) && KSMA_IS_ALIGNED(ys, 8)) {
                            shz_memcpy8(dy, ys, 8u);
                        } else {
                            shz_memcpy(dy, ys, 8u);
                        }
                        dy += 8u;
                        ys += y_stride;
                    }
                }
            }
        }
    }
}

/** \brief Convert one 8x8 intra luma sub-block (sub_idx 0..3) and its 4:2:0 chroma
    blocks to RGB8 using Holly's fixed-point YUV422 decode matrix. Exact. */
SHZ_INLINE void ksma_yuv420_intra_to_rgb8_8x8(const int16_t y_blk[64],
                                              const int16_t cb_blk[64],
                                              const int16_t cr_blk[64],
                                              uint32_t sub_idx,
                                              uint8_t r_out[64],
                                              uint8_t g_out[64],
                                              uint8_t b_out[64]) SHZ_NOEXCEPT {
    const uint32_t oy = (sub_idx >> 1) * 4u;
    const uint32_t ox = (sub_idx & 1u) * 4u;
    uint32_t py, px;

    for (py = 0u; py < 8u; py++) {
        const uint32_t cy = (oy + (py >> 1)) * 8u + ox;
        for (px = 0u; px < 8u; px++) {
            const uint32_t k = py * 8u + px;
            const uint32_t ck = cy + (px >> 1);
            const int32_t yv = y_blk[k];
            const int32_t uv = cb_blk[ck] - KSMA_YUV_CHROMA_ZERO;
            const int32_t vv = cr_blk[ck] - KSMA_YUV_CHROMA_ZERO;

            r_out[k] = ksma_clamp_u8(yv + ((KSMA_YUV_R_FROM_V * vv + KSMA_YUV_FIX_HALF) >> KSMA_YUV_FIX_SHIFT));
            g_out[k] = ksma_clamp_u8(yv - ((KSMA_YUV_G_FROM_V * vv + KSMA_YUV_G_FROM_U * uv + KSMA_YUV_FIX_HALF) >> KSMA_YUV_FIX_SHIFT));
            b_out[k] = ksma_clamp_u8(yv + ((KSMA_YUV_B_FROM_U * uv + KSMA_YUV_FIX_HALF) >> KSMA_YUV_FIX_SHIFT));
        }
    }
}

/** \brief Convert one 8x8 signed YUV 4:2:0 residual sub-block (sub_idx 0..3) to signed
    RGB int16 deltas using Holly's fixed-point YUV422 decode matrix. Exact. */
SHZ_INLINE void ksma_yuv420_res_to_rgb_i16_8x8(const int16_t y_blk[64],
                                               const int16_t cb_blk[64],
                                               const int16_t cr_blk[64],
                                               uint32_t sub_idx,
                                               bool coded_y,
                                               bool coded_u,
                                               bool coded_v,
                                               int16_t dr_out[64],
                                               int16_t dg_out[64],
                                               int16_t db_out[64]) SHZ_NOEXCEPT {
    const uint32_t oy = (sub_idx >> 1) * 4u;
    const uint32_t ox = (sub_idx & 1u) * 4u;
    const bool has_chr = coded_u || coded_v;
    uint32_t py, px;

    for (py = 0u; py < 8u; py++) {
        const uint32_t cy = (oy + (py >> 1)) * 8u + ox;
        for (px = 0u; px < 8u; px++) {
            const uint32_t k = py * 8u + px;
            const int32_t dy = coded_y ? y_blk[k] : 0;

            if (!has_chr) {
                dr_out[k] = (int16_t)dy;
                dg_out[k] = (int16_t)dy;
                db_out[k] = (int16_t)dy;
            } else {
                const uint32_t ck = cy + (px >> 1);
                const int32_t du = coded_u ? cb_blk[ck] : 0;
                const int32_t dv = coded_v ? cr_blk[ck] : 0;

                dr_out[k] = (int16_t)(dy + ((KSMA_YUV_R_FROM_V * dv + KSMA_YUV_FIX_HALF) >> KSMA_YUV_FIX_SHIFT));
                dg_out[k] = (int16_t)(dy - ((KSMA_YUV_G_FROM_V * dv + KSMA_YUV_G_FROM_U * du + KSMA_YUV_FIX_HALF) >> KSMA_YUV_FIX_SHIFT));
                db_out[k] = (int16_t)(dy + ((KSMA_YUV_B_FROM_U * du + KSMA_YUV_FIX_HALF) >> KSMA_YUV_FIX_SHIFT));
            }
        }
    }
}

#ifdef __cplusplus
}
#endif

#endif /* KSMA_BLOCK2D_H */
