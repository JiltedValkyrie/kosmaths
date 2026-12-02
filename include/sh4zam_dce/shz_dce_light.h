/* SH4ZAM-DCE: float vertex light terms (wrap lambert, rim darken, room occlusion, four coloured lights)
   shz_dce_light.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM
*/

/** \file    shz_dce_light.h
    \brief   Per-vertex light terms on float normals: a wrapped diffuse, an edge darken, soft corner occlusion from up to three planes,
             and four coloured lights in one FTRV a vertex. Each returns a float multiplier; the caller packs the colour.

    Every term is a number 0 .. 1 (the four-light form is an unclamped RGB) that the caller multiplies into a colour: the shapes of
    a lit toy or a shaded ball, not a physical light. Normals and directions are unit length; none of these routines normalises.
    No routine touches a colour byte. Each has a batch form over an array of normals (`const float (*)[3]`, 12 bytes a normal, any
    alignment of 4) and a plain-C reference with the `_c` suffix that the host test compares it against. No routine is assembly.

    WRAP. s = clamp01((N.L + w) / (1 + w)), N the normal, L the direction TO the light, w 0 .. 1: w = 0 is plain Lambert (a black
    back), w = 1 is s = 0.5 + 0.5 N.L, which never goes to black. The division is a reciprocal made once (shz_dce_light_wrap_make).
    shz_dce_light_wrap_shade adds an ambient floor: a + (1 - a) s.

    RIM. r = clamp01(-N.D), D the unit direction from the camera to the object's centre (one for a whole sphere); r is 1 facing
    the camera and 0 on the silhouette. factor = b + (1 - b) r^p: b is the darkest value (at the silhouette), p the width (1 is
    straight, over 1 keeps the middle bright and darkens only the edge). p of exactly 1 takes no power; a whole p
    from 2 to 16 is repeated multiplication (shz_powif); any other p goes through shz_powf, a log and an exponential of SH4ZAM's with
    an error of several hundredths (the test prints it for p = 3.5), so give a whole p where you can.

    ROOM OCCLUSION. For each plane k of up to three, with m_k the unit normal pointing into the room and h_k the distance of the
    point P from the plane (the plane is m_k.X = off_k, so h_k = max(m_k.P - off_k, 0)):
      occ = sum over k of  strength x 0.5 (1 - N.m_k) x exp(-h_k / lambda),   ao = 1 - depth x clamp01(occ).
    A surface facing a wall (N = -m_k) takes the wall's whole term; one facing away (N = m_k) takes none. lambda is the distance in
    which a wall's term falls to 1 / e. The result runs 1 - depth .. 1. The shape is the corners of a room, floor and two walls;
    an object in the room is not part of it. Points beyond a plane's far side clamp to h = 0.

    FOUR COLOURED LIGHTS. L = A + sum over i of  w_i c_i max(0, N.l_i), per channel: the four light directions are the rows of
    XMTRX (shz_dce_light_rgb4_make, loaded once per batch), the normal goes in as (nx, ny, nz, 0), one FTRV gives the four dots, the
    four are clamped at 0, and each of the three channels is one inner product of them with that channel's four weights (w_i c_i).
    Missing lights have a zero direction. The output is NOT clamped to 1 (the caller multiplies by a material and a gain, then
    clamps). A light that is the same for a whole mesh and never moves is made once, not here (wiki/methods/static-lights.md).

    Order and state: only shz_dce_light_rgb4_batch uses XMTRX: it loads the light matrix and leaves it there, so load your own
    matrix again afterwards. Everything else touches no XMTRX.
    Error: each term follows its formula in float; the exponential is SH4ZAM's shz_expf, whose documented relative error is up to 3.9 percent
    (exp(0) reads about 0.971 at run time), so the room occlusion is not the exact one (light_test prints the largest difference), and the
    FTRV and the inner products round once. The test holds each routine to the formula worked in double.
    Bit-identical to the plain-C reference: not promised for the FTRV form (the sum is rounded once, in a different order); the
    test prints the largest difference.

    The effect: smooth, cheap vertex shading that reads as lit, edge-darkened and corner-shadowed.
    Use it for: soft toy-like balls and blocks, a room's corners baked or per vertex, a few coloured lights on a character.
*/

#ifndef SHZ_DCE_LIGHT_H
#define SHZ_DCE_LIGHT_H

#include "shz_dce_cdefs.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The clamp and the three-term dot product are SH4ZAM's (shz_saturatef, shz_dot6f: FMAC by default, FIPR with SHZ_SH4_DOT_FIPR). The _c references below use
   their own plain forms, so they stay independent of them. */
SHZ_FORCE_INLINE float shz_dce_light_sat_(float x) SHZ_NOEXCEPT { return shz_saturatef(x); }

SHZ_FORCE_INLINE float shz_dce_light_dot3_(const float a[3], const float b[3]) SHZ_NOEXCEPT {
    return shz_dot6f(a[0], a[1], a[2], b[0], b[1], b[2]);
}

SHZ_FORCE_INLINE float shz_dce_light_ref_sat_(float x) SHZ_NOEXCEPT { return x < 0.0f ? 0.0f : x > 1.0f ? 1.0f : x; }

SHZ_FORCE_INLINE float shz_dce_light_ref_dot3_(const float a[3], const float b[3]) SHZ_NOEXCEPT {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

/* ---- wrap ---- */

/** \brief The wrap value and its reciprocal 1 / (1 + w), made once. */
typedef struct shz_dce_light_wrap {
    float w, inv;
} shz_dce_light_wrap_t;

/** \brief Make the wrap for `w` (0 .. 1; clamped). */
SHZ_FORCE_INLINE void shz_dce_light_wrap_make(shz_dce_light_wrap_t *p, float w) SHZ_NOEXCEPT {
    p->w = shz_dce_light_sat_(w);
    p->inv = shz_invf(1.0f + p->w);
}

/** \brief s = clamp01((d + w) / (1 + w)) from d = N.L. */
SHZ_FORCE_INLINE float shz_dce_light_wrap(const shz_dce_light_wrap_t *p, float d) SHZ_NOEXCEPT {
    return shz_dce_light_sat_((d + p->w) * p->inv);
}

/** \brief ambient + (1 - ambient) s, s the wrap of d = N.L. */
SHZ_FORCE_INLINE float shz_dce_light_wrap_shade(const shz_dce_light_wrap_t *p, float d, float ambient) SHZ_NOEXCEPT {
    return ambient + (1.0f - ambient) * shz_dce_light_wrap(p, d);
}

/** \brief Plain-C reference: out[i] = ambient + (1 - ambient) clamp01((N_i.L + w) / (1 + w)), with the C division. */
SHZ_INLINE void shz_dce_light_wrap_batch_c(float *SHZ_RESTRICT out, const float (*SHZ_RESTRICT nrm)[3], size_t count,
                                           const float light[3], float w, float ambient) SHZ_NOEXCEPT {
    size_t i;

    w = shz_dce_light_ref_sat_(w);
    for (i = 0u; i < count; i++)
        out[i] = ambient + (1.0f - ambient) * shz_dce_light_ref_sat_((shz_dce_light_ref_dot3_(nrm[i], light) + w) / (1.0f + w));
}

/** \brief The wrapped diffuse of `count` normals against one light direction (to the light), with an ambient floor. */
SHZ_INLINE void shz_dce_light_wrap_batch(float *SHZ_RESTRICT out, const float (*SHZ_RESTRICT nrm)[3], size_t count,
                                         const float light[3], float w, float ambient) SHZ_NOEXCEPT {
    shz_dce_light_wrap_t p;
    size_t i;

    shz_dce_light_wrap_make(&p, w);
    for (i = 0u; i < count; i++) out[i] = shz_dce_light_wrap_shade(&p, shz_dce_light_dot3_(nrm[i], light), ambient);
}

/* ---- rim ---- */

/** \brief The edge darken from d = N.D (D from the camera to the object's centre): b + (1 - b) clamp01(-d)^p. p of 1 takes no power. */
SHZ_FORCE_INLINE float shz_dce_light_rim(float d, float b, float p) SHZ_NOEXCEPT {
    float r = shz_dce_light_sat_(-d);

    if (p != 1.0f) {
        const int n = (int)p;

        if (r <= 0.0f) r = 0.0f;
        else r = (float)n == p && n >= 1 && n <= 16 ? shz_powif(r, n) : shz_powf(r, p);
    }
    return b + (1.0f - b) * r;
}

/** \brief Plain-C reference of the batch: the same formula with the C library's pow (host test only). */
SHZ_INLINE void shz_dce_light_rim_batch_c(float *SHZ_RESTRICT out, const float (*SHZ_RESTRICT nrm)[3], size_t count,
                                          const float dir[3], float b, float p) SHZ_NOEXCEPT {
    size_t i;

    for (i = 0u; i < count; i++) {
        float r = shz_dce_light_ref_sat_(-shz_dce_light_ref_dot3_(nrm[i], dir));

        if (p != 1.0f) r = r > 0.0f ? (float)__builtin_pow((double)r, (double)p) : 0.0f;
        out[i] = b + (1.0f - b) * r;
    }
}

/** \brief The edge darken of `count` normals against one camera-to-centre direction. */
SHZ_INLINE void shz_dce_light_rim_batch(float *SHZ_RESTRICT out, const float (*SHZ_RESTRICT nrm)[3], size_t count,
                                        const float dir[3], float b, float p) SHZ_NOEXCEPT {
    size_t i;

    for (i = 0u; i < count; i++) out[i] = shz_dce_light_rim(shz_dce_light_dot3_(nrm[i], dir), b, p);
}

/* ---- room occlusion ---- */

#define SHZ_DCE_LIGHT_ROOM_PLANES 3u        /**< \brief The most planes of a room. */

/** \brief Up to three planes (m.X = off, m pointing into the room) and the falloff constants. */
typedef struct shz_dce_light_room {
    unsigned count;
    float m[SHZ_DCE_LIGHT_ROOM_PLANES][3];
    float off[SHZ_DCE_LIGHT_ROOM_PLANES];
    float inv_lambda;                       /**< \brief 1 / lambda. */
    float strength;                         /**< \brief s: a wall's weight in occ. */
    float depth;                            /**< \brief k_d: how dark the deepest corner gets (ao runs 1 - depth .. 1). */
} shz_dce_light_room_t;

/** \brief Make the room from `count` (0 .. 3) planes `m[k].X = off[k]` (unit m pointing into the room), `lambda` > 0 metres. */
SHZ_INLINE void shz_dce_light_room_make(shz_dce_light_room_t *r, unsigned count, const float (*m)[3], const float *off,
                                        float lambda, float strength, float depth) SHZ_NOEXCEPT {
    unsigned k, j;

    r->count = count > SHZ_DCE_LIGHT_ROOM_PLANES ? SHZ_DCE_LIGHT_ROOM_PLANES : count;
    for (k = 0u; k < SHZ_DCE_LIGHT_ROOM_PLANES; k++) {
        for (j = 0u; j < 3u; j++) r->m[k][j] = k < r->count ? m[k][j] : 0.0f;
        r->off[k] = k < r->count ? off[k] : 0.0f;
    }
    r->inv_lambda = shz_invf(lambda);
    r->strength = strength;
    r->depth = depth;
}

/** \brief The occlusion multiplier at point `p` with unit normal `n`: 1 - depth clamp01(sum of the planes' terms). */
SHZ_FORCE_INLINE float shz_dce_light_room_ao(const shz_dce_light_room_t *r, const float p[3], const float n[3]) SHZ_NOEXCEPT {
    float occ = 0.0f;
    unsigned k;

    for (k = 0u; k < r->count; k++) {
        float h = shz_dce_light_dot3_(r->m[k], p) - r->off[k];

        if (h < 0.0f) h = 0.0f;
        occ += 0.5f * (1.0f - shz_dce_light_dot3_(n, r->m[k])) * shz_expf(-h * r->inv_lambda);
    }
    return 1.0f - r->depth * shz_dce_light_sat_(r->strength * occ);
}

/** \brief Plain-C reference of the batch: the formula with the C library's exp and divide (host test only). */
SHZ_INLINE void shz_dce_light_room_ao_batch_c(float *SHZ_RESTRICT out, const float (*SHZ_RESTRICT pos)[3], const float (*SHZ_RESTRICT nrm)[3],
                                              size_t count, const shz_dce_light_room_t *r) SHZ_NOEXCEPT {
    size_t i;
    unsigned k;

    for (i = 0u; i < count; i++) {
        float occ = 0.0f;

        for (k = 0u; k < r->count; k++) {
            float h = shz_dce_light_ref_dot3_(r->m[k], pos[i]) - r->off[k];

            if (h < 0.0f) h = 0.0f;
            occ += 0.5f * (1.0f - shz_dce_light_ref_dot3_(nrm[i], r->m[k])) * (float)__builtin_exp(-(double)h * (double)r->inv_lambda);
        }
        out[i] = 1.0f - r->depth * shz_dce_light_ref_sat_(r->strength * occ);
    }
}

/** \brief The occlusion multipliers of `count` points with their unit normals against one room. */
SHZ_INLINE void shz_dce_light_room_ao_batch(float *SHZ_RESTRICT out, const float (*SHZ_RESTRICT pos)[3], const float (*SHZ_RESTRICT nrm)[3],
                                            size_t count, const shz_dce_light_room_t *r) SHZ_NOEXCEPT {
    size_t i;

    for (i = 0u; i < count; i++) out[i] = shz_dce_light_room_ao(r, pos[i], nrm[i]);
}

/* ---- four coloured lights ---- */

/** \brief Four light directions as matrix rows, the weights w_i c_i of each channel, and an ambient RGB. */
typedef struct shz_dce_light_rgb4 {
    shz_mat4x4_t m;                         /* column j holds component j of the four lights */
    float wc[3][4];                         /* [channel][light] = w_i c_i[channel] */
    float amb[3];
} shz_dce_light_rgb4_t;

/** \brief Make the lights: `n` (0 .. 4) unit directions TO the lights, their colours `col` (0 .. 1 each), weights `w` (NULL: all 1) and
    the ambient RGB `amb`. Lights past `n` are zero lights and add nothing. */
SHZ_INLINE void shz_dce_light_rgb4_make(shz_dce_light_rgb4_t *L, unsigned n, const float (*dir)[3], const float (*col)[3], const float *w,
                                        const float amb[3]) SHZ_NOEXCEPT {
    unsigned i, j;

    for (j = 0u; j < 3u; j++)
        L->m.col[j] = shz_vec4_init(n > 0u ? dir[0][j] : 0.0f, n > 1u ? dir[1][j] : 0.0f, n > 2u ? dir[2][j] : 0.0f, n > 3u ? dir[3][j] : 0.0f);
    L->m.col[3] = shz_vec4_init(0.0f, 0.0f, 0.0f, 0.0f);
    for (j = 0u; j < 3u; j++) {
        for (i = 0u; i < 4u; i++) L->wc[j][i] = i < n ? (w ? w[i] : 1.0f) * col[i][j] : 0.0f;
        L->amb[j] = amb[j];
    }
}

/** \brief Plain-C reference: out[i] = A + sum of w_k c_k max(0, N_i.l_k), per channel, in plain float. */
SHZ_INLINE void shz_dce_light_rgb4_batch_c(float (*SHZ_RESTRICT out)[3], const float (*SHZ_RESTRICT nrm)[3], size_t count,
                                           const shz_dce_light_rgb4_t *L) SHZ_NOEXCEPT {
    size_t i;
    unsigned k, c;

    for (i = 0u; i < count; i++) {
        float d[4];

        for (k = 0u; k < 4u; k++) {
            d[k] = nrm[i][0] * L->m.col[0].e[k] + nrm[i][1] * L->m.col[1].e[k] + nrm[i][2] * L->m.col[2].e[k];
            if (d[k] < 0.0f) d[k] = 0.0f;
        }
        for (c = 0u; c < 3u; c++) out[i][c] = L->amb[c] + L->wc[c][0] * d[0] + L->wc[c][1] * d[1] + L->wc[c][2] * d[2] + L->wc[c][3] * d[3];
    }
}

/** \brief The coloured light of `count` normals: one FTRV a vertex. Loads XMTRX and leaves the light matrix in it. Unclamped. */
SHZ_INLINE void shz_dce_light_rgb4_batch(float (*SHZ_RESTRICT out)[3], const float (*SHZ_RESTRICT nrm)[3], size_t count,
                                         const shz_dce_light_rgb4_t *L) SHZ_NOEXCEPT {
    size_t i;
    unsigned c;

    shz_xmtrx_load_4x4(&L->m);
    for (i = 0u; i < count; i++) {
        shz_vec4_t d = shz_xmtrx_transform_vec4(shz_vec4_init(nrm[i][0], nrm[i][1], nrm[i][2], 0.0f));

        d.x = d.x > 0.0f ? d.x : 0.0f;
        d.y = d.y > 0.0f ? d.y : 0.0f;
        d.z = d.z > 0.0f ? d.z : 0.0f;
        d.w = d.w > 0.0f ? d.w : 0.0f;
        for (c = 0u; c < 3u; c++) out[i][c] = L->amb[c] + shz_dot8f(d.x, d.y, d.z, d.w, L->wc[c][0], L->wc[c][1], L->wc[c][2], L->wc[c][3]);
    }
}

#ifdef __cplusplus
}
#endif

#endif /* SHZ_DCE_LIGHT_H */
