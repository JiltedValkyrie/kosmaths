/* KOSMOS Maths: batched view-space screen UV refraction offset via XMTRX

   ksma_refract_uv.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM
*/

/** \file    ksma_refract_uv.h
    \brief   ksma_refract_uv: transform object-space normals through XMTRX into view space and
             offset base screen UVs for optical camouflage, glass, or heat-shimmer refraction.

    FORMULA. With `nv = MV_3x3 * n`:
      u = clamp01(base_uv[0] + refract_k * nv.x)
      v = clamp01(base_uv[1] - refract_k * nv.y)

    Inputs:
      - `mv`: 4x4 model-view matrix, 8-byte aligned (translation ignored).
      - `base_uv`: `const float (*)[2]`, 4-byte aligned, unperturbed screen UVs.
      - `nrm`: `const float (*)[3]`, 4-byte aligned, unit normals.
      - `out_uv`: `float (*)[2]`, 4-byte aligned.
    Overwrites: `count` UV pairs in `out_uv`. Loads `mv` into XMTRX and leaves it there.
    Error bound: within `1e-4` of `ksma_refract_uv_batch_c`.
    Bit-identical to `_c`: not guaranteed (FTRV rounds once).
    Budget: 0 KB VRAM (RTT owned by caller), ~16 SH-4 cycles per vertex.

    Recommended:
      - Start with: `refract_k = 0.035f` for subtle optical stealth shimmer,
        `0.06f` for thick glass/lens distortion.
      - Do: clamp base UVs to the valid RTT sub-region before passing or rescale after.
      - Do not: use `refract_k > 0.12f` on low-poly meshes (causes visible tearing at seams).
*/

#ifndef KSMA_REFRACT_UV_H
#define KSMA_REFRACT_UV_H

#include <stddef.h>
#include <sh4zam/shz_sh4zam.h>

#include "ksma_cdefs.h"

#ifdef __cplusplus
extern "C" {
#endif

/** \brief Plain-C reference batch for host tests. */
SHZ_INLINE void ksma_refract_uv_batch_c(float (*SHZ_RESTRICT out_uv)[2],
                                        const float (*SHZ_RESTRICT base_uv)[2],
                                        const float (*SHZ_RESTRICT nrm)[3],
                                        size_t count,
                                        const shz_mat4x4_t *mv,
                                        float refract_k) SHZ_NOEXCEPT {
    size_t i;

    for (i = 0u; i < count; i++) {
        const float nx = nrm[i][0];
        const float ny = nrm[i][1];
        const float nz = nrm[i][2];
        const float vx = mv->elem2D[0][0] * nx + mv->elem2D[1][0] * ny + mv->elem2D[2][0] * nz;
        const float vy = mv->elem2D[0][1] * nx + mv->elem2D[1][1] * ny + mv->elem2D[2][1] * nz;
        float u = base_uv[i][0] + refract_k * vx;
        float v = base_uv[i][1] - refract_k * vy;

        if (u < 0.0f) u = 0.0f;
        else if (u > 1.0f) u = 1.0f;
        if (v < 0.0f) v = 0.0f;
        else if (v > 1.0f) v = 1.0f;
        out_uv[i][0] = u;
        out_uv[i][1] = v;
    }
}

/** \brief Fast SH-4 batch computing refracted screen UVs via XMTRX. Leaves `mv` in XMTRX. */
/* kosmos:node
   id: ksma.refract.uv_batch
   title: Refract UV batch
   call: ksma_refract_uv_batch
   stage: step
   arg: out_uv runtime
   arg: base_uv runtime
   arg: nrm runtime
   arg: count int "Vertex count" default=0
   arg: mv runtime
   arg: refract_k float "Refract K" min=0 max=0.12 default=0.035
*/
SHZ_INLINE void ksma_refract_uv_batch(float (*SHZ_RESTRICT out_uv)[2],
                                      const float (*SHZ_RESTRICT base_uv)[2],
                                      const float (*SHZ_RESTRICT nrm)[3],
                                      size_t count,
                                      const shz_mat4x4_t *mv,
                                      float refract_k) SHZ_NOEXCEPT {
    size_t i;

    if (count == 0u) {
        return;
    }
    shz_xmtrx_load_4x4(mv);
    for (i = 0u; i < count; i++) {
        const shz_vec4_t v = shz_xmtrx_transform_vec4(
            shz_vec4_init(nrm[i][0], nrm[i][1], nrm[i][2], 0.0f));

        out_uv[i][0] = shz_saturatef(shz_fmaf(refract_k, v.x, base_uv[i][0]));
        out_uv[i][1] = shz_saturatef(shz_fmaf(-refract_k, v.y, base_uv[i][1]));
    }
}

#ifdef __cplusplus
}
#endif

#endif /* KSMA_REFRACT_UV_H */
