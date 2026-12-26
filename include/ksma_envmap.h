/* KOSMOS Maths: batched view-space spherical and cylindrical environment-map UVs

   ksma_envmap.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM
*/

/** \file    ksma_envmap.h
    \brief   ksma_envmap: transform a batch of object-space normals into view space through
             XMTRX and emit spherical or cylindrical environment-map UVs (0..1 range) for
             wet metal, glass, armor, and hair sheen passes.

    FORMULAS. With `nv = normalize_assumed(MV_3x3 * n)`:
      Spherical:   u = 0.5 + 0.5 * nv.x,   v = 0.5 - 0.5 * nv.y
      Cylindrical: u = 0.5 + 0.5 * nv.x,   v = 0.5 - 0.5 * nv.z   (horizontal wrap sheen)
    Optional `scale` and `bias` allow sub-atlas sampling without changing the vertex loop.

    Inputs:
      - `mv`: 4x4 model-view matrix, 8-byte aligned (translation row/column ignored).
      - `nrm`: `const float (*)[3]`, 4-byte aligned, unit normals.
      - `out_uv`: `float (*)[2]`, 4-byte aligned.
    Overwrites: `count` UV pairs in `out_uv`. Loads `mv` into XMTRX and leaves it there.
    Error bound: within `1e-5` of `ksma_envmap_batch_c`.
    Bit-identical to `_c`: not guaranteed (FTRV rounds once).
    Budget: 0 KB VRAM (uses caller's sheen texture), ~14 SH-4 cycles per vertex.

    Recommended:
      - Start with: spherical mode, `u_scale = 0.5f`, `v_scale = -0.5f`, `bias = 0.5f`,
        paired with a 64x64 twiddled `RGB565` or `ARGB4444` matcap rendered additively.
      - Do: use cylindrical mode on hair/brushed metal for anisotropic highlights.
      - Do not: pass scaled non-orthonormal model matrices without renormalising normals first.
*/

#ifndef KSMA_ENVMAP_H
#define KSMA_ENVMAP_H

#include <stddef.h>
#include <sh4zam/shz_sh4zam.h>

#include "ksma_cdefs.h"

#ifdef __cplusplus
extern "C" {
#endif

/** \brief Environment-map projection mode. */
typedef enum ksma_envmap_mode {
    KSMA_ENVMAP_SPHERICAL = 0,
    KSMA_ENVMAP_CYLINDRICAL = 1
} ksma_envmap_mode_t;

/** \brief Plain-C reference batch for host tests. */
SHZ_INLINE void ksma_envmap_batch_c(float (*SHZ_RESTRICT out_uv)[2],
                                    const float (*SHZ_RESTRICT nrm)[3],
                                    size_t count,
                                    const shz_mat4x4_t *mv,
                                    ksma_envmap_mode_t mode,
                                    float u_scale,
                                    float v_scale,
                                    float u_bias,
                                    float v_bias) SHZ_NOEXCEPT {
    size_t i;

    for (i = 0u; i < count; i++) {
        const float nx = nrm[i][0];
        const float ny = nrm[i][1];
        const float nz = nrm[i][2];
        const float vx = mv->elem2D[0][0] * nx + mv->elem2D[1][0] * ny + mv->elem2D[2][0] * nz;
        const float vy = mv->elem2D[0][1] * nx + mv->elem2D[1][1] * ny + mv->elem2D[2][1] * nz;
        const float vz = mv->elem2D[0][2] * nx + mv->elem2D[1][2] * ny + mv->elem2D[2][2] * nz;
        const float vc = (mode == KSMA_ENVMAP_CYLINDRICAL) ? vz : vy;

        out_uv[i][0] = vx * u_scale + u_bias;
        out_uv[i][1] = vc * v_scale + v_bias;
    }
}

/** \brief Fast SH-4 batch transforming normals via XMTRX. Leaves `mv` in XMTRX. */
/* kosmos:node
   id: ksma.envmap.batch
   title: Envmap UV batch
   call: ksma_envmap_batch
   stage: step
   arg: out_uv runtime
   arg: nrm runtime
   arg: count int "Vertex count" default=0
   arg: mv runtime
   arg: mode int "Mode" min=0 max=1 default=0
   arg: u_scale float "U scale" default=0.5
   arg: v_scale float "V scale" default=-0.5
   arg: u_bias float "U bias" default=0.5
   arg: v_bias float "V bias" default=0.5
*/
SHZ_INLINE void ksma_envmap_batch(float (*SHZ_RESTRICT out_uv)[2],
                                  const float (*SHZ_RESTRICT nrm)[3],
                                  size_t count,
                                  const shz_mat4x4_t *mv,
                                  ksma_envmap_mode_t mode,
                                  float u_scale,
                                  float v_scale,
                                  float u_bias,
                                  float v_bias) SHZ_NOEXCEPT {
    size_t i;

    if (count == 0u) {
        return;
    }
    shz_xmtrx_load_4x4(mv);
    if (mode == KSMA_ENVMAP_CYLINDRICAL) {
        for (i = 0u; i < count; i++) {
            const shz_vec4_t v = shz_xmtrx_transform_vec4(
                shz_vec4_init(nrm[i][0], nrm[i][1], nrm[i][2], 0.0f));

            out_uv[i][0] = shz_fmaf(v.x, u_scale, u_bias);
            out_uv[i][1] = shz_fmaf(v.z, v_scale, v_bias);
        }
    } else {
        for (i = 0u; i < count; i++) {
            const shz_vec4_t v = shz_xmtrx_transform_vec4(
                shz_vec4_init(nrm[i][0], nrm[i][1], nrm[i][2], 0.0f));

            out_uv[i][0] = shz_fmaf(v.x, u_scale, u_bias);
            out_uv[i][1] = shz_fmaf(v.y, v_scale, v_bias);
        }
    }
}

#ifdef __cplusplus
}
#endif

#endif /* KSMA_ENVMAP_H */
