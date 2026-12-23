/* KOSMOS Maths: batched orthographic projected texture UVs via XMTRX

   ksma_proj_uv.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM
*/

/** \file    ksma_proj_uv.h
    \brief   ksma_proj_uv: project a batch of 3D positions onto a scrolling orthographic plane
             (e.g. dappled canopy light masks, moving cloud shadows, or projected decals)
             through XMTRX.

    FORMULA. Caller loads a 4x4 projection matrix `proj` mapping world/object space into
    texture coordinates (with scale and scroll baked into row/column translation):
      (u, v, _, _) = XMTRX * (x, y, z, 1)
    Keeping scrolling inside the matrix eliminates per-vertex additions in the loop.

    Inputs:
      - `proj`: 4x4 orthographic UV matrix, 8-byte aligned (build once per frame with
        `ksma_proj_uv_make`).
      - `pos`: `const float (*)[3]`, 4-byte aligned.
      - `out_uv`: `float (*)[2]`, 4-byte aligned.
    Overwrites: `count` UV pairs in `out_uv`. Loads `proj` into XMTRX and leaves it there.
    Error bound: within `1e-5` of `ksma_proj_uv_batch_c`.
    Bit-identical to `_c`: not guaranteed (FTRV rounds once).
    Budget: 0 KB VRAM (mask owned by caller), ~12 SH-4 cycles per vertex.

    Recommended:
      - Start with: `tile_scale = 0.08f` (~12.5 m per tile), scroll speed
        `(0.025f, 0.012f)` UV/s, paired with a 128x128 twiddled `PAL4BPP` leaf-shadow mask
        using `PVR_DEPTHCMP_EQUAL` and `DESTCOLOR / ZERO` blend.
      - Do: bake `u_scroll` and `v_scroll` into `ksma_proj_uv_make` once per frame.
      - Do not: run this pass on distant fogged geometry or unshadowed sky/water cards.
*/

#ifndef KSMA_PROJ_UV_H
#define KSMA_PROJ_UV_H

#include <stddef.h>
#include <sh4zam/shz_sh4zam.h>

#include "ksma_cdefs.h"

#ifdef __cplusplus
extern "C" {
#endif

/** \brief Build an orthographic UV projection matrix from two world-space axes and scroll. */
SHZ_INLINE void ksma_proj_uv_make(shz_mat4x4_t *m,
                                  const float u_axis[3],
                                  const float v_axis[3],
                                  float u_scale,
                                  float v_scale,
                                  float u_scroll,
                                  float v_scroll) SHZ_NOEXCEPT {
    shz_mat4x4_init_zero(m);
    m->elem2D[0][0] = u_axis[0] * u_scale;
    m->elem2D[1][0] = u_axis[1] * u_scale;
    m->elem2D[2][0] = u_axis[2] * u_scale;
    m->elem2D[3][0] = u_scroll;

    m->elem2D[0][1] = v_axis[0] * v_scale;
    m->elem2D[1][1] = v_axis[1] * v_scale;
    m->elem2D[2][1] = v_axis[2] * v_scale;
    m->elem2D[3][1] = v_scroll;

    m->elem2D[3][3] = 1.0f;
}

/** \brief Plain-C reference batch for host tests. */
SHZ_INLINE void ksma_proj_uv_batch_c(float (*SHZ_RESTRICT out_uv)[2],
                                     const float (*SHZ_RESTRICT pos)[3],
                                     size_t count,
                                     const shz_mat4x4_t *proj) SHZ_NOEXCEPT {
    size_t i;

    for (i = 0u; i < count; i++) {
        const float x = pos[i][0];
        const float y = pos[i][1];
        const float z = pos[i][2];

        out_uv[i][0] = proj->elem2D[0][0] * x + proj->elem2D[1][0] * y
                     + proj->elem2D[2][0] * z + proj->elem2D[3][0];
        out_uv[i][1] = proj->elem2D[0][1] * x + proj->elem2D[1][1] * y
                     + proj->elem2D[2][1] * z + proj->elem2D[3][1];
    }
}

/** \brief Fast SH-4 batch projecting `count` positions via XMTRX. Leaves `proj` in XMTRX. */
SHZ_INLINE void ksma_proj_uv_batch(float (*SHZ_RESTRICT out_uv)[2],
                                   const float (*SHZ_RESTRICT pos)[3],
                                   size_t count,
                                   const shz_mat4x4_t *proj) SHZ_NOEXCEPT {
    size_t i;

    if (count == 0u) {
        return;
    }
    shz_xmtrx_load_4x4(proj);
    for (i = 0u; i < count; i++) {
        const shz_vec4_t v = shz_xmtrx_transform_vec4(
            shz_vec4_init(pos[i][0], pos[i][1], pos[i][2], 1.0f));

        out_uv[i][0] = v.x;
        out_uv[i][1] = v.y;
    }
}

#ifdef __cplusplus
}
#endif

#endif /* KSMA_PROJ_UV_H */
