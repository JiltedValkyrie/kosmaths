/* KOSMOS Maths: signed-near linear-Z to PowerVR2 128-entry fog table builder

   ksma_fog_linear.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM
*/

/** \file    ksma_fog_linear.h
    \brief   ksma_fog_linear: convert a linear-Z fog ramp with optional signed near plane into
             PowerVR2's 128-entry logarithmic `1/w` fog table (`pvr_fog_table_custom`).

    FORMULA. For table entry `i` in `0..127`:
      z_i = pvr_far_depth * 2^(-i / 16)
      t_i = clamp01((z_i - near_m) / max(far_m - near_m, 1e-4))
      out_tbl[i] = min_opacity + t_i * (max_opacity - min_opacity)
    Entry `i = 0` corresponds to the farthest depth (`pvr_far_depth`), and `i = 127` to the
    nearest depth (`pvr_far_depth / 256`). Negative `near_m` produces non-zero baseline haze
    at `z = 0`, matching console linear-Z atmospheric fog ramps.

    Inputs:
      - `out_tbl`: `float[128]`, 4-byte aligned.
      - `near_m`: linear fog start distance in metres (may be negative for baseline haze).
      - `far_m`: linear fog end distance in metres (`> near_m`).
      - `min_opacity`, `max_opacity`: fog alpha clamp range in `[0, 1]`.
      - `pvr_far_depth`: depth scale matching `pvr_fog_table_dist` / projection far plane.
    Overwrites: 128 floats in `out_tbl`.
    Error bound: within `1e-5` of `ksma_fog_linear_table_c`.
    Budget: 0 KB VRAM, load-time / scene-change only (~2 us on SH-4).

    Recommended:
      - Start with: `min_opacity = 0.0f`, `max_opacity = 1.0f`, `pvr_far_depth = camera_far`.
      - Do: call only when fog parameters change and pass `out_tbl` to `pvr_fog_table_custom`.
      - Do not: rebuild every frame when fog distances are static.
*/

#ifndef KSMA_FOG_LINEAR_H
#define KSMA_FOG_LINEAR_H

#include <stdint.h>
#include <sh4zam/shz_scalar.h>

#include "ksma_cdefs.h"
#include "ksma_exp.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KSMA_FOG_TABLE_LEN 128u

/** \brief Plain-C reference builder for host tests. */
SHZ_INLINE void ksma_fog_linear_table_c(float out_tbl[KSMA_FOG_TABLE_LEN],
                                        float near_m,
                                        float far_m,
                                        float min_opacity,
                                        float max_opacity,
                                        float pvr_far_depth) SHZ_NOEXCEPT {
    const float span = (far_m > near_m + 1e-4f) ? (far_m - near_m) : 1e-4f;
    const float inv_span = 1.0f / span;
    const float lo = (min_opacity < 0.0f) ? 0.0f : (min_opacity > 1.0f ? 1.0f : min_opacity);
    const float hi = (max_opacity < lo) ? lo : (max_opacity > 1.0f ? 1.0f : max_opacity);
    const float alpha_span = hi - lo;
    uint32_t i;

    for (i = 0u; i < KSMA_FOG_TABLE_LEN; i++) {
        const float z = pvr_far_depth * ksma_exp2f(-((float)i * 0.0625f));
        float t = (z - near_m) * inv_span;

        if (t < 0.0f) {
            t = 0.0f;
        } else if (t > 1.0f) {
            t = 1.0f;
        }
        out_tbl[i] = lo + t * alpha_span;
    }
}

/** \brief Fast SH-4 builder using SH4ZAM and `ksma_exp2f` (zero `<math.h>`). */
/* kosmos:node
   id: ksma.fog.linear_table
   title: Linear fog table
   call: ksma_fog_linear_table
   stage: setup
   arg: out_tbl runtime
   arg: near_m float "Near m" default=0 unit=m
   arg: far_m float "Far m" default=150 unit=m
   arg: min_opacity float "Min opacity" min=0 max=1 default=0
   arg: max_opacity float "Max opacity" min=0 max=1 default=1
   arg: pvr_far_depth float "PVR far depth" default=150
*/
SHZ_INLINE void ksma_fog_linear_table(float out_tbl[KSMA_FOG_TABLE_LEN],
                                      float near_m,
                                      float far_m,
                                      float min_opacity,
                                      float max_opacity,
                                      float pvr_far_depth) SHZ_NOEXCEPT {
    const float span = (far_m > near_m + 1e-4f) ? (far_m - near_m) : 1e-4f;
    const float inv_span = shz_invf(span);
    const float lo = shz_clampf(min_opacity, 0.0f, 1.0f);
    const float hi = shz_clampf(max_opacity, lo, 1.0f);
    const float alpha_span = hi - lo;
    uint32_t i;

    for (i = 0u; i < KSMA_FOG_TABLE_LEN; i++) {
        const float z = shz_fmaf(pvr_far_depth, ksma_exp2f(-((float)i * 0.0625f)), 0.0f);
        const float t = shz_clampf(shz_fmaf(z - near_m, inv_span, 0.0f), 0.0f, 1.0f);

        out_tbl[i] = shz_fmaf(t, alpha_span, lo);
    }
}

#ifdef __cplusplus
}
#endif

#endif /* KSMA_FOG_LINEAR_H */
