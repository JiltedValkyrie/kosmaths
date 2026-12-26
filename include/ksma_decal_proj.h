/* KOSMOS Maths: surface-aligned tangent-frame decal quad & ground shadow projector

   ksma_decal_proj.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM
*/

/** \file    ksma_decal_proj.h
    \brief   ksma_decal_proj: builds an orthonormal tangent/bitangent frame from a surface
             normal and forward hint, then computes 4 world-space quad corner positions and
             UVs with normal bias for surface decals and projected ground shadows.

    Inputs:
      - `center`: world-space decal centre on the surface.
      - `normal`: surface normal (normalized internally; falls back to `+Y`).
      - `fwd_hint`: preferred forward/heading direction projected onto the tangent plane.
      - `half_w`, `half_h`: quad half-extents along tangent and bitangent (metres).
      - `normal_bias`: offset along `normal` to avoid z-fighting (typically `0.01f..0.03f`).
      - `out`: destination `ksma_decal_quad_t`, 4-byte aligned.
    Error bound: SH4ZAM `shz_inv_sqrtf` accuracy (`~2e-7` relative on host, FSRRA on SH-4).
    Budget: 0 KB VRAM, ~90 cycles per quad on SH-4.
    Alignment: 4-byte aligned output struct (no DMA/SQ requirement).

    Recommended:
      - Start with: `normal_bias = 0.015f` for ground decals, `0.02f` for wall decals.
      - Do: keep decals in `PVR_LIST_TR_POLY` with depth write disabled.
      - Do not: pass zero `normal_bias` when depth comparison is `PVR_DEPTHCMP_GEQUAL`.
*/

#ifndef KSMA_DECAL_PROJ_H
#define KSMA_DECAL_PROJ_H

#include <stdint.h>
#include <sh4zam/shz_scalar.h>
#include <sh4zam/shz_vector.h>

#include "ksma_cdefs.h"

#ifdef __cplusplus
extern "C" {
#endif

/** \brief Projected surface-aligned quad with orthonormal tangent frame and UVs. */
typedef struct ksma_decal_quad {
    shz_vec3_t pos[4];
    float u[4];
    float v[4];
    shz_vec3_t normal;
    shz_vec3_t tangent;
    shz_vec3_t bitangent;
} ksma_decal_quad_t;

/** \brief Safely normalize a 3D vector, falling back to `fallback` if near zero. */
SHZ_INLINE shz_vec3_t ksma_decal_norm_safe_(shz_vec3_t v, shz_vec3_t fallback) SHZ_NOEXCEPT {
    const float len2 = shz_vec3_magnitude_sqr(v);
    shz_vec3_t out = fallback;

    if (len2 > 1e-8f) {
        out = shz_vec3_scale(v, shz_inv_sqrtf(len2));
    }
    return out;
}

/** \brief Build an orthonormal tangent/bitangent/normal frame from `normal` and `fwd_hint`. */
SHZ_INLINE void ksma_decal_build_frame(shz_vec3_t normal,
                                       shz_vec3_t fwd_hint,
                                       shz_vec3_t *out_tangent,
                                       shz_vec3_t *out_bitangent,
                                       shz_vec3_t *out_normal) SHZ_NOEXCEPT {
    const shz_vec3_t n = ksma_decal_norm_safe_(normal, shz_vec3_init(0.0f, 1.0f, 0.0f));
    const float ndf = shz_vec3_dot(fwd_hint, n);
    shz_vec3_t proj = shz_vec3_sub(fwd_hint, shz_vec3_scale(n, ndf));
    shz_vec3_t t;
    shz_vec3_t b;

    if (shz_vec3_magnitude_sqr(proj) <= 1e-6f) {
        const shz_vec3_t alt = (shz_fabsf(n.x) < 0.9f)
            ? shz_vec3_init(1.0f, 0.0f, 0.0f)
            : shz_vec3_init(0.0f, 0.0f, 1.0f);
        const float nda = shz_vec3_dot(alt, n);

        proj = shz_vec3_sub(alt, shz_vec3_scale(n, nda));
    }
    t = ksma_decal_norm_safe_(proj, shz_vec3_init(1.0f, 0.0f, 0.0f));
    b = ksma_decal_norm_safe_(shz_vec3_cross(n, t), shz_vec3_init(0.0f, 0.0f, 1.0f));

    *out_normal = n;
    *out_tangent = t;
    *out_bitangent = b;
}

/** \brief Compute 4 CCW decal quad corners and UVs aligned to a surface normal. */
/* kosmos:node
   id: ksma.decal.project_quad
   title: Decal project quad
   call: ksma_decal_project_quad
   stage: step
   arg: center vec3 "Center"
   arg: normal vec3 "Normal"
   arg: fwd_hint vec3 "Forward hint"
   arg: half_w float "Half width" min=0 max=50 default=0.5 unit=m
   arg: half_h float "Half height" min=0 max=50 default=0.5 unit=m
   arg: normal_bias float "Normal bias" min=0 max=1 default=0.015 unit=m
   arg: out runtime
*/
SHZ_INLINE void ksma_decal_project_quad(shz_vec3_t center,
                                        shz_vec3_t normal,
                                        shz_vec3_t fwd_hint,
                                        float half_w,
                                        float half_h,
                                        float normal_bias,
                                        ksma_decal_quad_t *out) SHZ_NOEXCEPT {
    shz_vec3_t t;
    shz_vec3_t b;
    shz_vec3_t n;

    ksma_decal_build_frame(normal, fwd_hint, &t, &b, &n);
    const shz_vec3_t origin = shz_vec3_add(center, shz_vec3_scale(n, normal_bias));
    const shz_vec3_t tx = shz_vec3_scale(t, half_w);
    const shz_vec3_t by = shz_vec3_scale(b, half_h);

    out->pos[0] = shz_vec3_sub(shz_vec3_sub(origin, tx), by);
    out->pos[1] = shz_vec3_sub(shz_vec3_add(origin, tx), by);
    out->pos[2] = shz_vec3_add(shz_vec3_add(origin, tx), by);
    out->pos[3] = shz_vec3_add(shz_vec3_sub(origin, tx), by);

    out->u[0] = 0.0f;
    out->v[0] = 1.0f;
    out->u[1] = 1.0f;
    out->v[1] = 1.0f;
    out->u[2] = 1.0f;
    out->v[2] = 0.0f;
    out->u[3] = 0.0f;
    out->v[3] = 0.0f;

    out->normal = n;
    out->tangent = t;
    out->bitangent = b;
}

/** \brief Project a contact/blob shadow quad onto a ground plane along `light_dir`.
    \return Fade alpha in `[0, 1]`, or `0.0f` if caster is below `ground_y` or past `max_height`.
*/
/* kosmos:node
   id: ksma.decal.project_shadow
   title: Decal project shadow
   call: ksma_decal_project_shadow
   stage: pure
   arg: caster_pos vec3 "Caster pos"
   arg: ground_y float "Ground Y" default=0 unit=m
   arg: ground_normal vec3 "Ground normal"
   arg: light_dir_to_light vec3 "Light dir"
   arg: base_radius float "Base radius" min=0 max=20 default=0.6 unit=m
   arg: max_height float "Max height" min=0 max=50 default=4 unit=m
   arg: normal_bias float "Normal bias" min=0 max=1 default=0.015 unit=m
   arg: out runtime
   out: return float "Fade alpha"
*/
SHZ_INLINE float ksma_decal_project_shadow(shz_vec3_t caster_pos,
                                           float ground_y,
                                           shz_vec3_t ground_normal,
                                           shz_vec3_t light_dir_to_light,
                                           float base_radius,
                                           float max_height,
                                           float normal_bias,
                                           ksma_decal_quad_t *out) SHZ_NOEXCEPT {
    const float h = caster_pos.y - ground_y;

    if (h < 0.0f || max_height <= 1e-4f || h >= max_height) {
        return 0.0f;
    }

    const float ht = shz_clampf(h * shz_invf(max_height), 0.0f, 1.0f);
    const shz_vec3_t ldir = ksma_decal_norm_safe_(light_dir_to_light,
                                                  shz_vec3_init(0.0f, 1.0f, 0.0f));
    const float ly = shz_fmaxf(ldir.y, 0.2f);
    const float proj_scale = h * shz_invf(ly);
    const shz_vec3_t hit = shz_vec3_init(
        shz_fmaf(-ldir.x, proj_scale, caster_pos.x),
        ground_y,
        shz_fmaf(-ldir.z, proj_scale, caster_pos.z));
    const float r = base_radius * shz_fmaf(ht, 0.35f, 1.0f);

    ksma_decal_project_quad(hit, ground_normal, shz_vec3_init(0.0f, 0.0f, 1.0f),
                            r, r, normal_bias, out);
    return 1.0f - ht;
}

#ifdef __cplusplus
}
#endif

#endif /* KSMA_DECAL_PROJ_H */
