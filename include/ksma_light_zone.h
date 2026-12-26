/* KOSMOS Maths: AABB-culled multi-type light zone evaluator with temporal smoothing

   ksma_light_zone.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM
*/

/** \file    ksma_light_zone.h
    \brief   ksma_light_zone: game-agnostic AABB-culled directional, point, spot, capsule,
             and negative-sphere light zone evaluator with temporal smoothing and
             shadow-caster priority scoring.

    Inputs:
      - `lights`: array of `ksma_lz_light_t`, 4-byte aligned.
      - `light_count`: number of entries in `lights`.
      - `probe_pos`: world-space sample position (e.g. actor root or room probe).
      - `ambient_rgb`: base linear ambient RGB added before negative-sphere subtraction.
      - `out`: destination `ksma_lz_eval_t`, 4-byte aligned.
    Error bound: SH4ZAM reciprocal/inv_sqrt accuracy (`~2e-7` relative on host, FSRRA on SH-4).
    Budget: 0 KB VRAM, ~120-260 cycles per active light on SH-4; cull outside AABB in ~12 cycles.
    Alignment: 4-byte aligned structs (no DMA/SQ requirement).

    Recommended:
      - Start with: 8-32 zone lights per room, precompute `inv_r2 = 1.0f / (radius * radius)`
        at load time, and smooth actor results with `t = 0.15f..0.25f` per 30 Hz frame.
      - Do: populate `bounds` for every local light so distant rooms skip attenuation maths.
      - Do not: leave `cos_inner <= cos_outer` on spot lights; clamp inner >= outer.
*/

#ifndef KSMA_LIGHT_ZONE_H
#define KSMA_LIGHT_ZONE_H

#include <stdint.h>
#include <sh4zam/shz_scalar.h>
#include <sh4zam/shz_vector.h>

#include "ksma_cdefs.h"

#ifdef __cplusplus
extern "C" {
#endif

/** \brief Light zone primitive types. */
typedef enum ksma_lz_type {
    KSMA_LZ_DIR = 0u,
    KSMA_LZ_POINT = 1u,
    KSMA_LZ_SPOT = 2u,
    KSMA_LZ_CAPSULE = 3u,
    KSMA_LZ_NEG_SPHERE = 4u
} ksma_lz_type_t;

/** \brief Light zone bit flags. */
#define KSMA_LZ_FLAG_SHADOW_CASTER (1u << 0)
#define KSMA_LZ_FLAG_ACTIVE        (1u << 1)

/** \brief Axis-aligned bounding box for light zone culling. */
typedef struct ksma_lz_aabb {
    shz_vec3_t min_p;
    shz_vec3_t max_p;
} ksma_lz_aabb_t;

/** \brief Light zone record supporting directional, point, spot, capsule, and negative sphere. */
typedef struct ksma_lz_light {
    uint32_t type;
    uint32_t flags;
    shz_vec3_t pos;
    shz_vec3_t end_pos;
    shz_vec3_t dir;
    shz_vec3_t rgb;
    float radius;
    float inv_r2;
    float cos_inner;
    float cos_outer;
    float shadow_bias;
    ksma_lz_aabb_t bounds;
} ksma_lz_light_t;

/** \brief Evaluated light zone summary at a single world-space probe point. */
typedef struct ksma_lz_eval {
    shz_vec3_t key_dir;
    shz_vec3_t key_rgb;
    shz_vec3_t fill_rgb;
    float shadow_score;
    int32_t shadow_idx;
    uint32_t active_count;
} ksma_lz_eval_t;

/** \brief Test whether point `p` lies inside `box` (inclusive). */
/* kosmos:node
   id: ksma.lz.aabb_contains
   title: Zone AABB contains
   call: ksma_lz_aabb_contains
   stage: pure
   arg: box runtime
   arg: p vec3 "Point"
   out: return bool "Inside"
*/
SHZ_INLINE int ksma_lz_aabb_contains(const ksma_lz_aabb_t *box, shz_vec3_t p) SHZ_NOEXCEPT {
    if (p.x < box->min_p.x || p.x > box->max_p.x) {
        return 0;
    }
    if (p.y < box->min_p.y || p.y > box->max_p.y) {
        return 0;
    }
    if (p.z < box->min_p.z || p.z > box->max_p.z) {
        return 0;
    }
    return 1;
}

/** \brief Test whether two AABBs overlap (inclusive). */
SHZ_INLINE int ksma_lz_aabb_intersects(const ksma_lz_aabb_t *a,
                                       const ksma_lz_aabb_t *b) SHZ_NOEXCEPT {
    if (a->max_p.x < b->min_p.x || a->min_p.x > b->max_p.x) {
        return 0;
    }
    if (a->max_p.y < b->min_p.y || a->min_p.y > b->max_p.y) {
        return 0;
    }
    if (a->max_p.z < b->min_p.z || a->min_p.z > b->max_p.z) {
        return 0;
    }
    return 1;
}

/** \brief Closest point on segment `[a, b]` to `p` using SH4ZAM vector ops. */
SHZ_INLINE shz_vec3_t ksma_lz_capsule_closest(shz_vec3_t a,
                                              shz_vec3_t b,
                                              shz_vec3_t p) SHZ_NOEXCEPT {
    const shz_vec3_t ab = shz_vec3_sub(b, a);
    const float len2 = shz_vec3_magnitude_sqr(ab);
    shz_vec3_t out = a;

    if (len2 > 1e-6f) {
        const float t = shz_clampf(shz_vec3_dot(shz_vec3_sub(p, a), ab) * shz_invf(len2),
                                   0.0f, 1.0f);
        out = shz_vec3_add(a, shz_vec3_scale(ab, t));
    }
    return out;
}

/** \brief Compute Rec.601 luma weight for an RGB vector. */
SHZ_INLINE float ksma_lz_luma_(shz_vec3_t rgb) SHZ_NOEXCEPT {
    return shz_fmaf(rgb.x, 0.299f, shz_fmaf(rgb.y, 0.587f, rgb.z * 0.114f));
}

/** \brief Compute shadow-caster priority score from contribution luma and distance. */
/* kosmos:node
   id: ksma.lz.shadow_priority
   title: Shadow priority
   call: ksma_lz_shadow_priority
   stage: pure
   arg: contrib_luma float "Luma" default=1
   arg: dist float "Distance" default=0 unit=m
   arg: inv_radius float "Inv radius" default=0.1
   arg: shadow_bias float "Bias" default=0
   out: return float "Priority"
*/
SHZ_INLINE float ksma_lz_shadow_priority(float contrib_luma,
                                         float dist,
                                         float inv_radius,
                                         float shadow_bias) SHZ_NOEXCEPT {
    const float dist_fade = shz_clampf(1.0f - dist * inv_radius, 0.0f, 1.0f);

    return shz_fmaf(contrib_luma, dist_fade, shadow_bias);
}

/** \brief Safely normalize a 3D vector, falling back to `fallback` if near zero. */
SHZ_INLINE shz_vec3_t ksma_lz_normalize_safe_(shz_vec3_t v, shz_vec3_t fallback) SHZ_NOEXCEPT {
    const float len2 = shz_vec3_magnitude_sqr(v);
    shz_vec3_t out = fallback;

    if (len2 > 1e-8f) {
        out = shz_vec3_scale(v, shz_inv_sqrtf(len2));
    }
    return out;
}

/** \brief Quadratic radial falloff clamped to `[0, 1]`. */
SHZ_INLINE float ksma_lz_radial_atten_(float dist2, float inv_r2) SHZ_NOEXCEPT {
    const float x = shz_clampf(1.0f - dist2 * inv_r2, 0.0f, 1.0f);

    return x * x;
}

/** \brief Evaluate all AABB-visible zone lights at `probe_pos`. */
/* kosmos:node
   id: ksma.lz.eval_zone
   title: Evaluate light zone
   call: ksma_lz_eval_zone
   stage: step
   arg: lights runtime
   arg: light_count int "Light count" default=0
   arg: probe_pos vec3 "Probe pos"
   arg: ambient_rgb vec3 "Ambient RGB"
   arg: out runtime
*/
SHZ_INLINE void ksma_lz_eval_zone(const ksma_lz_light_t *lights,
                                  uint32_t light_count,
                                  shz_vec3_t probe_pos,
                                  shz_vec3_t ambient_rgb,
                                  ksma_lz_eval_t *out) SHZ_NOEXCEPT {
    const shz_vec3_t up = shz_vec3_init(0.0f, 1.0f, 0.0f);
    shz_vec3_t dir_accum = shz_vec3_init(0.0f, 0.0f, 0.0f);
    shz_vec3_t key_accum = shz_vec3_init(0.0f, 0.0f, 0.0f);
    shz_vec3_t fill_accum = ambient_rgb;
    float best_score = -1.0f;
    int32_t best_idx = -1;
    uint32_t active = 0u;
    uint32_t i;

    for (i = 0u; i < light_count; i++) {
        const ksma_lz_light_t *l = &lights[i];
        float atten = 0.0f;
        shz_vec3_t to_light = up;
        float dist = 0.0f;

        if ((l->flags & KSMA_LZ_FLAG_ACTIVE) == 0u) {
            continue;
        }
        if (l->type != KSMA_LZ_DIR && l->bounds.max_p.x >= l->bounds.min_p.x) {
            if (!ksma_lz_aabb_contains(&l->bounds, probe_pos)) {
                continue;
            }
        }

        if (l->type == KSMA_LZ_DIR) {
            to_light = ksma_lz_normalize_safe_(l->dir, up);
            atten = 1.0f;
        } else if (l->type == KSMA_LZ_POINT) {
            const shz_vec3_t d = shz_vec3_sub(l->pos, probe_pos);
            const float d2 = shz_vec3_magnitude_sqr(d);

            atten = ksma_lz_radial_atten_(d2, l->inv_r2);
            if (atten > 1e-5f) {
                const float inv_d = (d2 > 1e-8f) ? shz_inv_sqrtf(d2) : 0.0f;

                dist = d2 * inv_d;
                to_light = (d2 > 1e-8f) ? shz_vec3_scale(d, inv_d) : up;
            }
        } else if (l->type == KSMA_LZ_SPOT) {
            const shz_vec3_t d = shz_vec3_sub(l->pos, probe_pos);
            const float d2 = shz_vec3_magnitude_sqr(d);
            const float rad_atten = ksma_lz_radial_atten_(d2, l->inv_r2);

            if (rad_atten > 1e-5f && d2 > 1e-8f) {
                const float inv_d = shz_inv_sqrtf(d2);
                const shz_vec3_t from_light = shz_vec3_scale(d, -inv_d);
                const float spot_cos = shz_vec3_dot(from_light, l->dir);
                const float denom = shz_fmaxf(l->cos_inner - l->cos_outer, 1e-4f);
                const float cone = shz_clampf((spot_cos - l->cos_outer) * shz_invf(denom),
                                              0.0f, 1.0f);

                atten = rad_atten * cone;
                dist = d2 * inv_d;
                to_light = shz_vec3_scale(d, inv_d);
            }
        } else if (l->type == KSMA_LZ_CAPSULE) {
            const shz_vec3_t closest = ksma_lz_capsule_closest(l->pos, l->end_pos, probe_pos);
            const shz_vec3_t d = shz_vec3_sub(closest, probe_pos);
            const float d2 = shz_vec3_magnitude_sqr(d);

            atten = ksma_lz_radial_atten_(d2, l->inv_r2);
            if (atten > 1e-5f) {
                const float inv_d = (d2 > 1e-8f) ? shz_inv_sqrtf(d2) : 0.0f;

                dist = d2 * inv_d;
                to_light = (d2 > 1e-8f) ? shz_vec3_scale(d, inv_d) : up;
            }
        } else if (l->type == KSMA_LZ_NEG_SPHERE) {
            const shz_vec3_t d = shz_vec3_sub(l->pos, probe_pos);
            const float d2 = shz_vec3_magnitude_sqr(d);

            atten = ksma_lz_radial_atten_(d2, l->inv_r2);
            if (atten > 1e-5f) {
                fill_accum = shz_vec3_sub(fill_accum, shz_vec3_scale(l->rgb, atten));
                active++;
            }
            continue;
        }

        if (atten <= 1e-5f) {
            continue;
        }

        const shz_vec3_t contrib = shz_vec3_scale(l->rgb, atten);
        const float luma = ksma_lz_luma_(contrib);

        active++;
        key_accum = shz_vec3_add(key_accum, contrib);
        dir_accum = shz_vec3_add(dir_accum, shz_vec3_scale(to_light, shz_fmaxf(luma, 0.0f)));

        if ((l->flags & KSMA_LZ_FLAG_SHADOW_CASTER) != 0u) {
            const float inv_r = (l->radius > 1e-4f) ? shz_invf(l->radius) : 0.0f;
            const float score = ksma_lz_shadow_priority(luma, dist, inv_r, l->shadow_bias);

            if (score > best_score) {
                best_score = score;
                best_idx = (int32_t)i;
            }
        }
    }

    out->key_dir = ksma_lz_normalize_safe_(dir_accum, up);
    out->key_rgb = shz_vec3_init(shz_fmaxf(key_accum.x, 0.0f),
                                 shz_fmaxf(key_accum.y, 0.0f),
                                 shz_fmaxf(key_accum.z, 0.0f));
    out->fill_rgb = shz_vec3_init(shz_fmaxf(fill_accum.x, 0.0f),
                                  shz_fmaxf(fill_accum.y, 0.0f),
                                  shz_fmaxf(fill_accum.z, 0.0f));
    out->shadow_score = (best_idx >= 0) ? best_score : 0.0f;
    out->shadow_idx = best_idx;
    out->active_count = active;
}

/** \brief Temporally smooth `state` toward `target` by factor `t` in `[0, 1]`. */
SHZ_INLINE void ksma_lz_smooth(ksma_lz_eval_t *state,
                               const ksma_lz_eval_t *target,
                               float t) SHZ_NOEXCEPT {
    const float k = shz_clampf(t, 0.0f, 1.0f);
    const shz_vec3_t blended_dir = shz_vec3_init(
        shz_lerpf(state->key_dir.x, target->key_dir.x, k),
        shz_lerpf(state->key_dir.y, target->key_dir.y, k),
        shz_lerpf(state->key_dir.z, target->key_dir.z, k));

    state->key_dir = ksma_lz_normalize_safe_(blended_dir, target->key_dir);
    state->key_rgb = shz_vec3_init(
        shz_lerpf(state->key_rgb.x, target->key_rgb.x, k),
        shz_lerpf(state->key_rgb.y, target->key_rgb.y, k),
        shz_lerpf(state->key_rgb.z, target->key_rgb.z, k));
    state->fill_rgb = shz_vec3_init(
        shz_lerpf(state->fill_rgb.x, target->fill_rgb.x, k),
        shz_lerpf(state->fill_rgb.y, target->fill_rgb.y, k),
        shz_lerpf(state->fill_rgb.z, target->fill_rgb.z, k));
    state->shadow_score = target->shadow_score;
    state->shadow_idx = target->shadow_idx;
    state->active_count = target->active_count;
}

#ifdef __cplusplus
}
#endif

#endif /* KSMA_LIGHT_ZONE_H */
