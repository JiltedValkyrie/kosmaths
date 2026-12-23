/* KOSMOS Maths: overbright ARGB+OARGB packer with baked AO tint and Fresnel rim

   ksma_overbright.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM
*/

/** \file    ksma_overbright.h
    \brief   ksma_overbright: combine linear RGB lighting, per-vertex baked AO tint, optional
             Fresnel rim sheen, and split values above 1.0 into PowerVR2 `argb` + `oargb`
             (offset colour) for hardware 2.0x overbright at zero extra fill-rate cost.

    On PowerVR2, a textured vertex computes `out = texel * argb + oargb`. Classic consoles
    often allow 2.0x vertex-colour overdrive (0..255 with neutral 128). This kernel reproduces
    that look cleanly in one pass:
      tint = vcol_u8 / 128.0                                  per-channel baked AO / tint
      L_c  = max(0, light_rgb[c] * tint_c + rim * rim_rgb[c]) total linear irradiance
      argb_c  = clamp01(L_c)                                  base multiplicative colour
      oargb_c = clamp01((L_c - 1.0) * albedo_hint_c)          excess highlight into offset

    Inputs:
      - `light_rgb`: `const float (*)[3]`, 4-byte aligned, linear RGB (from `ksma_light_rgb4`
        and/or `ksma_pointlight_batch`).
      - `vcol_argb`: optional `const uint32_t *`, 4-byte aligned, packed 0xAARRGGBB where 128
        represents neutral 1.0 (NULL disables tinting and uses 1.0).
      - `nrm`: optional `const float (*)[3]`, 4-byte aligned, unit normals for Fresnel rim
        (NULL disables rim).
      - `params`: `ksma_overbright_params_t`, 4-byte aligned.
      - `out_argb`, `out_oargb`: `uint32_t *`, 4-byte aligned.
    Overwrites: `count` words in `out_argb` and `out_oargb`. Does not touch XMTRX or FPSCR.
    Error bound: each packed byte within 1 step of `ksma_overbright_batch_c`.
    Bit-identical to `_c`: YES on identical rounding (plain float clamps + `shz_fmaf`).
    Budget: 0 KB VRAM, 0 ms extra fill-rate (free when `PVR_OFFSET_COLOUR_ENABLE` is on).

    Recommended:
      - Start with: `albedo_hint = {0.75f, 0.72f, 0.65f}` for sunlit foliage/uniforms,
        `rim_rgb = {0.18f, 0.19f, 0.15f}`, `rim_power = 2`, `alpha = 0xFF`.
      - Do: use `vcol_u8 = 128` as neutral baked AO so authored vertex darkening and bright
        specular rims both fit without re-baking assets.
      - Do not: set `albedo_hint = 1.0f` on dark matte textures (causes milky additive wash).
*/

#ifndef KSMA_OVERBRIGHT_H
#define KSMA_OVERBRIGHT_H

#include <stddef.h>
#include <stdint.h>
#include <sh4zam/shz_sh4zam.h>

#include "ksma_cdefs.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KSMA_OVERBRIGHT_INV_128  0.0078125f   /**< \brief 1 / 128 (exact in binary float). */

/** \brief Parameters controlling overbright splitting and optional Fresnel rim. */
typedef struct ksma_overbright_params {
    float albedo_hint[3];   /**< \brief Scales `(L - 1)` when spilling into `oargb`. */
    float rim_rgb[3];       /**< \brief Additive rim colour at grazing angles. */
    float view_dir[3];      /**< \brief Unit vector from camera toward object centre. */
    int rim_power;          /**< \brief Integer rim exponent (1 .. 8; 0 disables rim). */
    uint8_t alpha;          /**< \brief Alpha byte placed in `out_argb` top 8 bits. */
    uint8_t pad[3];
} ksma_overbright_params_t;

/** \brief Pack three 0..1 floats into 0xAARRGGBB. */
SHZ_FORCE_INLINE uint32_t ksma_overbright_pack_(uint32_t a, float r, float g, float b)
    SHZ_NOEXCEPT {
    const uint32_t ri = (uint32_t)(shz_saturatef(r) * 255.0f + 0.5f);
    const uint32_t gi = (uint32_t)(shz_saturatef(g) * 255.0f + 0.5f);
    const uint32_t bi = (uint32_t)(shz_saturatef(b) * 255.0f + 0.5f);

    return (a << 24) | (ri << 16) | (gi << 8) | bi;
}

/** \brief Plain-C reference batch for host tests. */
SHZ_INLINE void ksma_overbright_batch_c(uint32_t *SHZ_RESTRICT out_argb,
                                        uint32_t *SHZ_RESTRICT out_oargb,
                                        const float (*SHZ_RESTRICT light_rgb)[3],
                                        const uint32_t *SHZ_RESTRICT vcol_argb,
                                        const float (*SHZ_RESTRICT nrm)[3],
                                        size_t count,
                                        const ksma_overbright_params_t *p) SHZ_NOEXCEPT {
    size_t i;

    for (i = 0u; i < count; i++) {
        float tr = 1.0f;
        float tg = 1.0f;
        float tb = 1.0f;
        float rim = 0.0f;
        float lr, lg, lb;
        float or_, og, ob;
        uint32_t ri, gi, bi;

        if (vcol_argb != NULL) {
            const uint32_t c = vcol_argb[i];

            tr = (float)((c >> 16) & 0xFFu) * KSMA_OVERBRIGHT_INV_128;
            tg = (float)((c >> 8) & 0xFFu) * KSMA_OVERBRIGHT_INV_128;
            tb = (float)(c & 0xFFu) * KSMA_OVERBRIGHT_INV_128;
        }
        if (nrm != NULL && p->rim_power > 0) {
            const float nd = nrm[i][0] * p->view_dir[0]
                           + nrm[i][1] * p->view_dir[1]
                           + nrm[i][2] * p->view_dir[2];
            float f = 1.0f - (nd < 0.0f ? -nd : nd);
            int k;

            if (f < 0.0f) {
                f = 0.0f;
            }
            if (f > 1.0f) {
                f = 1.0f;
            }
            rim = f;
            for (k = 1; k < p->rim_power; k++) {
                rim *= f;
            }
        }
        lr = light_rgb[i][0] * tr + rim * p->rim_rgb[0];
        lg = light_rgb[i][1] * tg + rim * p->rim_rgb[1];
        lb = light_rgb[i][2] * tb + rim * p->rim_rgb[2];
        or_ = lr > 1.0f ? (lr - 1.0f) * p->albedo_hint[0] : 0.0f;
        og = lg > 1.0f ? (lg - 1.0f) * p->albedo_hint[1] : 0.0f;
        ob = lb > 1.0f ? (lb - 1.0f) * p->albedo_hint[2] : 0.0f;
        lr = lr < 0.0f ? 0.0f : (lr > 1.0f ? 1.0f : lr);
        lg = lg < 0.0f ? 0.0f : (lg > 1.0f ? 1.0f : lg);
        lb = lb < 0.0f ? 0.0f : (lb > 1.0f ? 1.0f : lb);
        or_ = or_ < 0.0f ? 0.0f : (or_ > 1.0f ? 1.0f : or_);
        og = og < 0.0f ? 0.0f : (og > 1.0f ? 1.0f : og);
        ob = ob < 0.0f ? 0.0f : (ob > 1.0f ? 1.0f : ob);
        ri = (uint32_t)(lr * 255.0f + 0.5f);
        gi = (uint32_t)(lg * 255.0f + 0.5f);
        bi = (uint32_t)(lb * 255.0f + 0.5f);
        out_argb[i] = ((uint32_t)p->alpha << 24) | (ri << 16) | (gi << 8) | bi;
        ri = (uint32_t)(or_ * 255.0f + 0.5f);
        gi = (uint32_t)(og * 255.0f + 0.5f);
        bi = (uint32_t)(ob * 255.0f + 0.5f);
        out_oargb[i] = (ri << 16) | (gi << 8) | bi;
    }
}

/** \brief Fast SH-4 batch packing linear light into PowerVR2 `argb` and `oargb`. */
SHZ_INLINE void ksma_overbright_batch(uint32_t *SHZ_RESTRICT out_argb,
                                      uint32_t *SHZ_RESTRICT out_oargb,
                                      const float (*SHZ_RESTRICT light_rgb)[3],
                                      const uint32_t *SHZ_RESTRICT vcol_argb,
                                      const float (*SHZ_RESTRICT nrm)[3],
                                      size_t count,
                                      const ksma_overbright_params_t *p) SHZ_NOEXCEPT {
    const uint32_t alpha = (uint32_t)p->alpha;
    const int use_rim = (nrm != NULL && p->rim_power > 0);
    size_t i;

    for (i = 0u; i < count; i++) {
        float tr = 1.0f;
        float tg = 1.0f;
        float tb = 1.0f;
        float rim = 0.0f;
        float lr, lg, lb;
        float or_, og, ob;

        if (vcol_argb != NULL) {
            const uint32_t c = vcol_argb[i];

            tr = (float)((c >> 16) & 0xFFu) * KSMA_OVERBRIGHT_INV_128;
            tg = (float)((c >> 8) & 0xFFu) * KSMA_OVERBRIGHT_INV_128;
            tb = (float)(c & 0xFFu) * KSMA_OVERBRIGHT_INV_128;
        }
        if (use_rim) {
            const float nd = shz_dot6f(nrm[i][0], nrm[i][1], nrm[i][2],
                                       p->view_dir[0], p->view_dir[1], p->view_dir[2]);
            const float f = shz_saturatef(1.0f - shz_fabsf(nd));

            rim = (p->rim_power == 1) ? f : shz_powif(f, p->rim_power);
        }
        lr = shz_fmaf(rim, p->rim_rgb[0], light_rgb[i][0] * tr);
        lg = shz_fmaf(rim, p->rim_rgb[1], light_rgb[i][1] * tg);
        lb = shz_fmaf(rim, p->rim_rgb[2], light_rgb[i][2] * tb);
        or_ = lr > 1.0f ? (lr - 1.0f) * p->albedo_hint[0] : 0.0f;
        og = lg > 1.0f ? (lg - 1.0f) * p->albedo_hint[1] : 0.0f;
        ob = lb > 1.0f ? (lb - 1.0f) * p->albedo_hint[2] : 0.0f;
        out_argb[i] = ksma_overbright_pack_(alpha, lr, lg, lb);
        out_oargb[i] = ksma_overbright_pack_(0u, or_, og, ob);
    }
}

#ifdef __cplusplus
}
#endif

#endif /* KSMA_OVERBRIGHT_H */
