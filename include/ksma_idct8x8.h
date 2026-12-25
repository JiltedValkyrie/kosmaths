/* KOSMOS Maths: 8x8 2D Type-II IDCT through SH4ZAM XMTRX / FTRV

   ksma_idct8x8.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM
*/

/** \file    ksma_idct8x8.h
    \brief   Separable 8x8 2D inverse discrete cosine transform (IDCT) using the
             even/odd 4x4 cosine split over SH4ZAM's XMTRX / FTRV batch transform.

    An 8-point Type-II IDCT splits into two 4x4 matrix-vector products (even
    frequencies k = {0, 2, 4, 6} and odd frequencies k = {1, 3, 5, 7}), followed
    by a symmetric butterfly:
        out[n]     = even[n] + odd[n]
        out[7 - n] = even[n] - odd[n]   (n = 0..3)

    Running the row pass and column pass through ksma_xmtrx_transform_vec4_batch()
    loads each 4x4 cosine basis matrix into XMTRX once per pass and streams all
    8 rows or columns through FTRV. A fast DC-only path skips both passes when
    all 63 AC coefficients are zero.

    Inputs: in[64] (16-bit signed frequency coefficients), out[64] (16-bit signed
    spatial samples clamped to [-256, 255] and rounded to nearest integer).
    Overwrites XMTRX.

    Alignment: in and out on a multiple of 2 bytes.
    Error bound: FTRV's own; within +/- 1 LSB of double-precision reference.
    Bit-identical to scalar reference: NO (FTRV rounding).

    Version: v0.10
    The effect: nothing on screen. Clean, reusable XMTRX-accelerated 8x8 IDCT.
    Use it for: MPEG-1/2, JPEG, or block-based video/image decoding on SH-4.
*/

#ifndef KSMA_IDCT8X8_H
#define KSMA_IDCT8X8_H

#include "ksma_cdefs.h"
#include "ksma_xmtrx.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Column-major 4x4 even and odd cosine matrices matching shz_xmtrx_load_4x4():
 *   c(k, n) = alpha(k) * cos((2*n + 1) * k * pi / 16)
 *   alpha(0) = 1 / sqrt(8) = 0.35355339f, alpha(k > 0) = 0.5f
 *   elem2D[col = j][row = n]
 */
static const shz_mat4x4_t ksma_idct8x8_even_mat_ __attribute__((aligned(8))) = {
    .elem = {
        /* col 0: k = 0 */
         0.35355339f,  0.35355339f,  0.35355339f,  0.35355339f,
        /* col 1: k = 2 */
         0.46193977f,  0.19134172f, -0.19134172f, -0.46193977f,
        /* col 2: k = 4 */
         0.35355339f, -0.35355339f, -0.35355339f,  0.35355339f,
        /* col 3: k = 6 */
         0.19134172f, -0.46193977f,  0.46193977f, -0.19134172f
    }
};

static const shz_mat4x4_t ksma_idct8x8_odd_mat_ __attribute__((aligned(8))) = {
    .elem = {
        /* col 0: k = 1 */
         0.49039264f,  0.41573481f,  0.27778512f,  0.09754516f,
        /* col 1: k = 3 */
         0.41573481f, -0.09754516f, -0.49039264f, -0.27778512f,
        /* col 2: k = 5 */
         0.27778512f, -0.49039264f,  0.09754516f,  0.41573481f,
        /* col 3: k = 7 */
         0.09754516f, -0.27778512f,  0.41573481f, -0.49039264f
    }
};

/** \brief Compute an 8x8 2D Type-II IDCT into out[64] clamped to [-256, 255].
    Overwrites XMTRX. Alignment: in and out 2-byte aligned. */
SHZ_INLINE void ksma_idct8x8(const int16_t in[64], int16_t out[64]) SHZ_NOEXCEPT {
    shz_vec4_t ev[8];
    shz_vec4_t od[8];
    float tmp[8][8];
    int nz = 0;
    size_t i;

    KSMA_ASSERT_ALIGNED(in, 2);
    KSMA_ASSERT_ALIGNED(out, 2);

    for (i = 1u; i < 64u; i++) {
        nz |= (int)in[i];
    }
    if (nz == 0) {
        const int16_t dc = (int16_t)((in[0] + 4) >> 3);
        for (i = 0u; i < 64u; i++) {
            out[i] = dc;
        }
        return;
    }

    /* Row pass: skip all-zero rows and batch-transform only active rows through XMTRX. */
    {
        uint32_t row_map[8];
        size_t n_rows = 0u;

        for (i = 0u; i < 8u; i++) {
            const int16_t *r = in + i * 8u;
            if ((r[0] | r[1] | r[2] | r[3] | r[4] | r[5] | r[6] | r[7]) == 0) {
                tmp[i][0] = 0.0f; tmp[i][1] = 0.0f; tmp[i][2] = 0.0f; tmp[i][3] = 0.0f;
                tmp[i][4] = 0.0f; tmp[i][5] = 0.0f; tmp[i][6] = 0.0f; tmp[i][7] = 0.0f;
                continue;
            }
            ev[n_rows] = shz_vec4_init((float)r[0], (float)r[2], (float)r[4], (float)r[6]);
            od[n_rows] = shz_vec4_init((float)r[1], (float)r[3], (float)r[5], (float)r[7]);
            row_map[n_rows] = (uint32_t)i;
            n_rows++;
        }
        shz_xmtrx_load_4x4(&ksma_idct8x8_even_mat_);
        ksma_xmtrx_transform_vec4_batch(ev, sizeof(shz_vec4_t), ev, sizeof(shz_vec4_t), n_rows);
        shz_xmtrx_load_4x4(&ksma_idct8x8_odd_mat_);
        ksma_xmtrx_transform_vec4_batch(od, sizeof(shz_vec4_t), od, sizeof(shz_vec4_t), n_rows);

        for (i = 0u; i < n_rows; i++) {
            const uint32_t ri = row_map[i];
            const shz_vec4_t hi = shz_vec4_add(ev[i], od[i]);
            const shz_vec4_t lo = shz_vec4_sub(ev[i], od[i]);
            tmp[ri][0] = hi.x; tmp[ri][1] = hi.y; tmp[ri][2] = hi.z; tmp[ri][3] = hi.w;
            tmp[ri][4] = lo.w; tmp[ri][5] = lo.z; tmp[ri][6] = lo.y; tmp[ri][7] = lo.x;
        }
    }

    /* Column pass: transpose columns into even/odd 4-vectors and batch-transform. */
    for (i = 0u; i < 8u; i++) {
        ev[i] = shz_vec4_init(tmp[0][i], tmp[2][i], tmp[4][i], tmp[6][i]);
        od[i] = shz_vec4_init(tmp[1][i], tmp[3][i], tmp[5][i], tmp[7][i]);
    }
    shz_xmtrx_load_4x4(&ksma_idct8x8_even_mat_);
    ksma_xmtrx_transform_vec4_batch(ev, sizeof(shz_vec4_t), ev, sizeof(shz_vec4_t), 8u);
    shz_xmtrx_load_4x4(&ksma_idct8x8_odd_mat_);
    ksma_xmtrx_transform_vec4_batch(od, sizeof(shz_vec4_t), od, sizeof(shz_vec4_t), 8u);

    for (i = 0u; i < 8u; i++) {
        const shz_vec4_t hi = shz_vec4_round(shz_vec4_clamp(shz_vec4_add(ev[i], od[i]), -256.0f, 255.0f));
        const shz_vec4_t lo = shz_vec4_round(shz_vec4_clamp(shz_vec4_sub(ev[i], od[i]), -256.0f, 255.0f));
        out[0u * 8u + i] = (int16_t)hi.x;
        out[1u * 8u + i] = (int16_t)hi.y;
        out[2u * 8u + i] = (int16_t)hi.z;
        out[3u * 8u + i] = (int16_t)hi.w;
        out[4u * 8u + i] = (int16_t)lo.w;
        out[5u * 8u + i] = (int16_t)lo.z;
        out[6u * 8u + i] = (int16_t)lo.y;
        out[7u * 8u + i] = (int16_t)lo.x;
    }
}

#ifdef __cplusplus
}
#endif

#endif /* KSMA_IDCT8X8_H */
