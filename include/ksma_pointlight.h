/* KOSMOS Maths: batched dynamic point lights with positive and subtractive attenuation

   ksma_pointlight.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM
*/

/** \file    ksma_pointlight.h
    \brief   ksma_pointlight: evaluate up to four dynamic point lights (positive illumination
             or subtractive darkness lights) on a batch of vertex positions and normals.

    Each light holds a position in the mesh's working space (world or model), a signed RGB
    colour (negative values darken surfaces inside the radius, e.g. canopy or alcove shade),
    a falloff radius `r`, and its precomputed `inv_r2 = 1 / (r * r)`.

    ATTENUATION. For vector `d = light_pos - pos` with squared length `dist2 = d.d`:
      att = clamp01(1 - dist2 * inv_r2)
      att = att * att                                    smooth quadratic falloff to 0 at r
      ndotl = clamp01(dot(normal, d) * rsqrt(dist2))     zero when light sits on the vertex
      rgb += light_rgb * (att * ndotl)                   per channel, signed (unclamped)
    An omnidirectional mode (`omni = 1`) skips the normal dot product (`ndotl = 1`) for soft
    ambient pools or subtractive shadow volumes.

    Inputs:
      - `pos`: `const float (*)[3]`, 4-byte aligned, unit length not required.
      - `nrm`: `const float (*)[3]`, 4-byte aligned, unit length (may be NULL when `omni = 1`).
      - `set`: `ksma_pointlight_set_t`, 4-byte aligned, built with `ksma_pointlight_set_init` /
        `ksma_pointlight_set_add`.
      - `out_rgb`: `float (*)[3]`, 4-byte aligned. Either overwritten (`accumulate = 0`) or
        added to existing RGB lighting (`accumulate = 1`).
    Overwrites: `count` RGB triplets at `out_rgb`. Does not touch XMTRX or FPSCR.
    Error bound: `shz_inv_sqrtf_fsrra` gives ~0.002 relative error on normalise; output RGB
      stays within 0.005 of `ksma_pointlight_batch_c` (double-precision `sqrt` reference).
    Bit-identical to `_c`: NO (uses `shz_inv_sqrtf_fsrra` and `shz_dot6f`).
    Budget: 0 KB VRAM, 0 ms extra PVR fill-rate, ~30-45 SH-4 cycles per vertex per active light.

    Recommended:
      - Start with: 1-2 active point lights per mesh (e.g. muzzle flash + torch, or 1 canopy
        darkness pool), `radius = 3.0f .. 12.0f`, quadratic falloff.
      - Do: precompute `inv_r2` once per frame when updating lights, cull lights whose bounding
        sphere misses the mesh before calling the batch, and pair with `ksma_overbright.h` to
        split highlights above 1.0 into PowerVR2 `oargb`.
      - Do not: run 4 lights across distant background terrain or pass unnormalised normals
        when `omni = 0`.
*/

#ifndef KSMA_POINTLIGHT_H
#define KSMA_POINTLIGHT_H

#include <stddef.h>
#include <stdint.h>
#include <sh4zam/shz_sh4zam.h>

#include "ksma_cdefs.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KSMA_POINTLIGHT_MAX     4u      /**< \brief Maximum lights evaluated per batch. */
#define KSMA_POINTLIGHT_EPS2    1e-6f   /**< \brief Distance-squared floor for safe rsqrt. */

/** \brief One dynamic point light (positive or subtractive). */
typedef struct ksma_pointlight {
    float pos[3];       /**< \brief Light position in the batch's coordinate space. */
    float inv_r2;       /**< \brief Precomputed 1 / (radius * radius). */
    float rgb[3];       /**< \brief Signed linear colour (negative values subtract light). */
    uint8_t omni;       /**< \brief Non-zero to skip the N.L term (soft sphere/volume). */
    uint8_t pad[3];
} ksma_pointlight_t;

/** \brief Fixed-capacity set of up to KSMA_POINTLIGHT_MAX point lights. */
typedef struct ksma_pointlight_set {
    unsigned count;
    ksma_pointlight_t lights[KSMA_POINTLIGHT_MAX];
} ksma_pointlight_set_t;

/** \brief Reset a light set to empty. */
/* kosmos:node
   id: ksma.pointlight.set_init
   title: Pointlight set init
   call: ksma_pointlight_set_init
   stage: setup
   arg: s runtime
*/
SHZ_FORCE_INLINE void ksma_pointlight_set_init(ksma_pointlight_set_t *s) SHZ_NOEXCEPT {
    s->count = 0u;
}

/** \brief Append a point light if room remains. Returns 1 on success, 0 if full or radius <= 0. */
/* kosmos:node
   id: ksma.pointlight.set_add
   title: Pointlight set add
   call: ksma_pointlight_set_add
   stage: step
   arg: s runtime
   arg: pos runtime
   arg: radius float "Radius" min=0 max=200 default=10 unit=m
   arg: rgb runtime
   arg: omni bool "Omni" default=1
   out: return bool "Added"
*/
SHZ_INLINE int ksma_pointlight_set_add(ksma_pointlight_set_t *s, const float pos[3],
                                       float radius, const float rgb[3], int omni) SHZ_NOEXCEPT {
    ksma_pointlight_t *l;
    float inv_r;

    if (s->count >= KSMA_POINTLIGHT_MAX || radius <= 0.0f) {
        return 0;
    }
    inv_r = shz_invf(radius);
    l = &s->lights[s->count++];
    l->pos[0] = pos[0];
    l->pos[1] = pos[1];
    l->pos[2] = pos[2];
    l->inv_r2 = inv_r * inv_r;
    l->rgb[0] = rgb[0];
    l->rgb[1] = rgb[1];
    l->rgb[2] = rgb[2];
    l->omni = omni ? 1u : 0u;
    l->pad[0] = 0u;
    l->pad[1] = 0u;
    l->pad[2] = 0u;
    return 1;
}

/** \brief Evaluate one point light contribution weight (attenuation * N.L) on SH-4. */
SHZ_FORCE_INLINE float ksma_pointlight_weight_(const ksma_pointlight_t *l, const float p[3],
                                               const float n[3]) SHZ_NOEXCEPT {
    const float dx = l->pos[0] - p[0];
    const float dy = l->pos[1] - p[1];
    const float dz = l->pos[2] - p[2];
    const float d2 = shz_dot6f(dx, dy, dz, dx, dy, dz);
    float att = shz_saturatef(1.0f - d2 * l->inv_r2);

    if (att <= 0.0f) {
        return 0.0f;
    }
    att = att * att;
    if (l->omni || n == NULL) {
        return att;
    }
    if (d2 <= KSMA_POINTLIGHT_EPS2) {
        return 0.0f;
    }
    {
        const float nd = shz_dot6f(n[0], n[1], n[2], dx, dy, dz);
        const float ndotl = shz_saturatef(nd * shz_inv_sqrtf_fsrra(d2));

        return att * ndotl;
    }
}

/** \brief Plain-C reference batch (uses double-precision sqrt for host-test comparison). */
SHZ_INLINE void ksma_pointlight_batch_c(float (*SHZ_RESTRICT out_rgb)[3],
                                        const float (*SHZ_RESTRICT pos)[3],
                                        const float (*SHZ_RESTRICT nrm)[3],
                                        size_t count,
                                        const ksma_pointlight_set_t *set,
                                        int accumulate) SHZ_NOEXCEPT {
    size_t i;
    unsigned k;

    for (i = 0u; i < count; i++) {
        float r = accumulate ? out_rgb[i][0] : 0.0f;
        float g = accumulate ? out_rgb[i][1] : 0.0f;
        float b = accumulate ? out_rgb[i][2] : 0.0f;

        for (k = 0u; k < set->count; k++) {
            const ksma_pointlight_t *l = &set->lights[k];
            const float dx = l->pos[0] - pos[i][0];
            const float dy = l->pos[1] - pos[i][1];
            const float dz = l->pos[2] - pos[i][2];
            const float d2 = dx * dx + dy * dy + dz * dz;
            float att = 1.0f - d2 * l->inv_r2;

            if (att <= 0.0f) {
                continue;
            }
            if (att > 1.0f) {
                att = 1.0f;
            }
            att = att * att;
            if (!l->omni && nrm != NULL) {
                if (d2 <= KSMA_POINTLIGHT_EPS2) {
                    continue;
                }
                {
                    const float nd = nrm[i][0] * dx + nrm[i][1] * dy + nrm[i][2] * dz;
                    const float w = nd / (float)__builtin_sqrt((double)d2);

                    if (w <= 0.0f) {
                        continue;
                    }
                    att *= w > 1.0f ? 1.0f : w;
                }
            }
            r += l->rgb[0] * att;
            g += l->rgb[1] * att;
            b += l->rgb[2] * att;
        }
        out_rgb[i][0] = r;
        out_rgb[i][1] = g;
        out_rgb[i][2] = b;
    }
}

/** \brief Fast SH-4 batch evaluating `set` over `count` vertices. Unclamped linear RGB output. */
/* kosmos:node
   id: ksma.pointlight.batch
   title: Pointlight batch
   call: ksma_pointlight_batch
   stage: step
   arg: out_rgb runtime
   arg: pos runtime
   arg: nrm runtime
   arg: count int "Vertex count" default=0
   arg: set runtime
   arg: accumulate bool "Accumulate" default=1
*/
SHZ_INLINE void ksma_pointlight_batch(float (*SHZ_RESTRICT out_rgb)[3],
                                      const float (*SHZ_RESTRICT pos)[3],
                                      const float (*SHZ_RESTRICT nrm)[3],
                                      size_t count,
                                      const ksma_pointlight_set_t *set,
                                      int accumulate) SHZ_NOEXCEPT {
    size_t i;
    unsigned k;

    for (i = 0u; i < count; i++) {
        float r = accumulate ? out_rgb[i][0] : 0.0f;
        float g = accumulate ? out_rgb[i][1] : 0.0f;
        float b = accumulate ? out_rgb[i][2] : 0.0f;

        for (k = 0u; k < set->count; k++) {
            const ksma_pointlight_t *l = &set->lights[k];
            const float w = ksma_pointlight_weight_(l, pos[i], nrm ? nrm[i] : NULL);

            r = shz_fmaf(l->rgb[0], w, r);
            g = shz_fmaf(l->rgb[1], w, g);
            b = shz_fmaf(l->rgb[2], w, b);
        }
        out_rgb[i][0] = r;
        out_rgb[i][1] = g;
        out_rgb[i][2] = b;
    }
}

#ifdef __cplusplus
}
#endif

#endif /* KSMA_POINTLIGHT_H */
