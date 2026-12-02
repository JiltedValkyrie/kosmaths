/* SH4ZAM-DCE: packed vertex normals and a tiered vertex light (10-10-10 snorm word, octahedral decode, one light, four lights in one FTRV)

   shz_dce_normal.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM
*/

/** \file    shz_dce_normal.h
    \brief   A unit normal in one 32-bit word, and per-vertex directional light from it: the cheap tiers of a vertex light.

    SH4ZAM has no pack, unpack or octahedral call for normals (searched in its headers), so these are new.

    THE WORD. Three signed 10-bit components in one word, x in bits 0..9, y in 10..19, z in 20..29, bits 30..31 zero.
    A component is round(n * 511), so it runs -511 .. 511 (-512 is never written; a word that holds it is read as -512 / 511).
    Decoding needs no normalise: the word is read as three integers, and the 1 / 511 is folded into the light once
    (shz_dce_normal_fold), so a vertex costs three shift pairs, three int-to-float conversions and one inner product.
    Error: each component is within 1 / 1022 of the unit normal's, so the decoded vector is within sqrt(3) / 1022 = 0.0017 of it and
    the dot with a unit light is within 0.0017 (0.43 of 255). A lit byte is within 1 of the float N.L byte (the test checks every
    case it draws).

    THE TIERS. The caller picks one per mesh, never per vertex.
      T1  shz_dce_normal_lit1: ambient + sun x max(N.L, 0), one directional light, a byte 0 .. 255 a vertex.
      T2  shz_dce_normal_lit4: up to four directional lights, each its own byte max(N.L_k, 0) a vertex, in ONE FTRV a vertex: the
          four light vectors are the rows of XMTRX (shz_dce_normal_lights4_make, loaded once per batch), the normal goes in as
          (nx, ny, nz, 0). A light that is not used has a zero vector and gives 0. The caller mixes the four bytes with its
          lights' colours; it is a per-light weight, not a colour.
      T3  specular and Fresnel: not here (not until Gouraud specular is checked on a coarse mesh).
      T0  a baked byte through the colour tables is include/sh4zam_dce/shz_dce_colour.h, no normal at run time.

    THE OCTAHEDRAL FORM. shz_dce_vertex20_unpack (shz_dce_vertex.h) already carries two signed 16-bit normal components per vertex,
    "for instance an octahedral normal", and returns them as floats (nu, nv) = component x n_scale. shz_dce_normal_oct_decode takes
    those two floats (in -1 .. 1) to a unit vector, and shz_dce_normal_oct_encode makes them. A mesh that uses vertex20 reuses that field
    with this decode (about 0.003 degrees at 16 bits; one reciprocal square root a vertex) and does not need the word. The word is
    the plain-array form for meshes that do not use vertex20.

    Order and state: lit4 loads XMTRX once and leaves the light matrix in it: load your own matrix again afterwards. lit1 and the
    scalar routines touch no XMTRX. Nothing needs loading first for lit1.
    Alignment: the word array and the byte outputs need 4 bytes and 1 byte; lit4's output rows are 4 bytes and need 4.
    Every routine has a plain-C reference with the _c suffix. The host test checks each routine against its reference
    and against double precision.

    No routine here is SH-4 assembly; the compiler turns the SH4ZAM calls into FIPR and FTRV. Status and figures: wiki/status/maturity.md.
    The effect: nothing on screen but vertex light that reads the same as the float normal's within one grey level of 255.
    Use it for: smaller vertex normals (4 B, not 12) and a light that costs the loop little; per mesh, where a light moves.
    A light that does not move is made once (wiki/methods/static-lights.md), not here.
*/

#ifndef SHZ_DCE_NORMAL_H
#define SHZ_DCE_NORMAL_H

#include "shz_dce_cdefs.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SHZ_DCE_NORMAL_MAX 511                  /**< \brief The largest component, and the scale of the word. */

/** \brief A normal as three components 0 .. 1 of the word's scale, one word a vertex. */
typedef uint32_t shz_dce_normal_t;

/** \brief The word of a unit normal `n` (not checked to be unit: a component past -1 .. 1 is clamped). Rounded to nearest. */
SHZ_FORCE_INLINE shz_dce_normal_t shz_dce_normal_pack(const float n[3]) SHZ_NOEXCEPT {
    uint32_t w = 0u;
    unsigned i;

    for (i = 0u; i < 3u; i++) {
        const float s = shz_clampf(n[i], -1.0f, 1.0f) * (float)SHZ_DCE_NORMAL_MAX;
        const int32_t q = (int32_t)(s >= 0.0f ? s + 0.5f : s - 0.5f);

        w |= ((uint32_t)q & 0x3ffu) << (10u * i);
    }
    return w;
}

/** \brief The three components of a word as signed integers -512 .. 511 (a sign extension each). */
SHZ_FORCE_INLINE int32_t shz_dce_normal_ix(shz_dce_normal_t w) SHZ_NOEXCEPT { return (int32_t)(w << 22) >> 22; }
SHZ_FORCE_INLINE int32_t shz_dce_normal_iy(shz_dce_normal_t w) SHZ_NOEXCEPT { return (int32_t)(w << 12) >> 22; }
SHZ_FORCE_INLINE int32_t shz_dce_normal_iz(shz_dce_normal_t w) SHZ_NOEXCEPT { return (int32_t)(w << 2) >> 22; }

/** \brief The unit normal a word holds, as floats (components / 511). Not renormalised: its length is 1 within 0.0017. */
SHZ_FORCE_INLINE void shz_dce_normal_unpack(shz_dce_normal_t w, float out[3]) SHZ_NOEXCEPT {
    const float k = 1.0f / (float)SHZ_DCE_NORMAL_MAX;

    out[0] = (float)shz_dce_normal_ix(w) * k;
    out[1] = (float)shz_dce_normal_iy(w) * k;
    out[2] = (float)shz_dce_normal_iz(w) * k;
}

/** \brief A light with the word's 1 / 511 folded in, for shz_dce_normal_dot_folded and the batch routines. */
SHZ_FORCE_INLINE void shz_dce_normal_fold(float out[3], const float light[3]) SHZ_NOEXCEPT {
    const float k = 1.0f / (float)SHZ_DCE_NORMAL_MAX;

    out[0] = light[0] * k;
    out[1] = light[1] * k;
    out[2] = light[2] * k;
}

/** \brief N.L of a word and a folded light (shz_dce_normal_fold of a unit light): three conversions and one inner product. */
SHZ_FORCE_INLINE float shz_dce_normal_dot_folded(shz_dce_normal_t w, const float folded[3]) SHZ_NOEXCEPT {
    return shz_vec3_dot(shz_vec3_init((float)shz_dce_normal_ix(w), (float)shz_dce_normal_iy(w), (float)shz_dce_normal_iz(w)),
                        shz_vec3_init(folded[0], folded[1], folded[2]));
}

/** \brief A lit byte: (ambient + sun x max(d, 0)) saturated to 0 .. 1, x 255, rounded. */
SHZ_FORCE_INLINE uint8_t shz_dce_normal_byte(float ambient, float sun, float d) SHZ_NOEXCEPT {
    const float l = shz_clampf(ambient + sun * (d > 0.0f ? d : 0.0f), 0.0f, 1.0f);

    return (uint8_t)(l * 255.0f + 0.5f);
}

/** \brief T1, plain-C reference: out[i] = byte(ambient, sun, N_i . light), `light` a unit vector (not folded). */
SHZ_INLINE void shz_dce_normal_lit1_c(uint8_t *SHZ_RESTRICT out, const shz_dce_normal_t *SHZ_RESTRICT nrm, size_t count,
                                      const float light[3], float ambient, float sun) SHZ_NOEXCEPT {
    float f[3];
    size_t i;

    shz_dce_normal_fold(f, light);
    for (i = 0u; i < count; i++) {
        const float d = (float)shz_dce_normal_ix(nrm[i]) * f[0] + (float)shz_dce_normal_iy(nrm[i]) * f[1] + (float)shz_dce_normal_iz(nrm[i]) * f[2];

        out[i] = shz_dce_normal_byte(ambient, sun, d);
    }
}

/** \brief T1: ambient + one directional light over a batch, the inner product through SH4ZAM (FIPR on the SH-4).
    Within 1 of 255 of lit1_c (an inner product rounds differently from the plain sum; usually equal). */
SHZ_INLINE void shz_dce_normal_lit1(uint8_t *SHZ_RESTRICT out, const shz_dce_normal_t *SHZ_RESTRICT nrm, size_t count,
                                    const float light[3], float ambient, float sun) SHZ_NOEXCEPT {
    float f[3];
    size_t i;

    shz_dce_normal_fold(f, light);
    for (i = 0u; i < count; i++) out[i] = shz_dce_normal_byte(ambient, sun, shz_dce_normal_dot_folded(nrm[i], f));
}

/** \brief Up to four directional lights as the rows of a matrix, the word's 1 / 511 folded in. */
typedef struct shz_dce_normal_lights4 {
    shz_mat4x4_t m;
} shz_dce_normal_lights4_t;

/** \brief Make the light matrix from `n` (0 .. 4) unit light vectors; the rest are zero lights (they give a byte 0). */
SHZ_INLINE void shz_dce_normal_lights4_make(shz_dce_normal_lights4_t *L, const float (*light)[3], unsigned n) SHZ_NOEXCEPT {
    const float k = 1.0f / (float)SHZ_DCE_NORMAL_MAX;
    unsigned j;

    for (j = 0u; j < 3u; j++)           /* column j holds component j of the four lights: row k of the matrix is light k */
        L->m.col[j] = shz_vec4_init(n > 0u ? light[0][j] * k : 0.0f, n > 1u ? light[1][j] * k : 0.0f,
                                    n > 2u ? light[2][j] * k : 0.0f, n > 3u ? light[3][j] * k : 0.0f);
    L->m.col[3] = shz_vec4_init(0.0f, 0.0f, 0.0f, 0.0f);
}

/** \brief T2, plain-C reference: out[i][k] = byte of max(N_i . light_k, 0) x 255, for the four lights of `L`. */
SHZ_INLINE void shz_dce_normal_lit4_c(uint8_t (*SHZ_RESTRICT out)[4], const shz_dce_normal_t *SHZ_RESTRICT nrm, size_t count,
                                      const shz_dce_normal_lights4_t *L) SHZ_NOEXCEPT {
    size_t i;
    unsigned k;

    for (i = 0u; i < count; i++)
        for (k = 0u; k < 4u; k++) {
            const float d = (float)shz_dce_normal_ix(nrm[i]) * L->m.col[0].e[k] + (float)shz_dce_normal_iy(nrm[i]) * L->m.col[1].e[k]
                          + (float)shz_dce_normal_iz(nrm[i]) * L->m.col[2].e[k];

            out[i][k] = shz_dce_normal_byte(0.0f, 1.0f, d);
        }
}

/** \brief T2: four directional lights, one FTRV a vertex (the matrix loaded once). Loads XMTRX and leaves the light matrix in it.
    Within 1 of 255 of lit4_c. */
SHZ_INLINE void shz_dce_normal_lit4(uint8_t (*SHZ_RESTRICT out)[4], const shz_dce_normal_t *SHZ_RESTRICT nrm, size_t count,
                                    const shz_dce_normal_lights4_t *L) SHZ_NOEXCEPT {
    size_t i;

    shz_xmtrx_load_4x4(&L->m);
    for (i = 0u; i < count; i++) {
        const shz_vec4_t d = shz_xmtrx_transform_vec4(shz_vec4_init((float)shz_dce_normal_ix(nrm[i]), (float)shz_dce_normal_iy(nrm[i]),
                                                                    (float)shz_dce_normal_iz(nrm[i]), 0.0f));

        out[i][0] = shz_dce_normal_byte(0.0f, 1.0f, d.x);
        out[i][1] = shz_dce_normal_byte(0.0f, 1.0f, d.y);
        out[i][2] = shz_dce_normal_byte(0.0f, 1.0f, d.z);
        out[i][3] = shz_dce_normal_byte(0.0f, 1.0f, d.w);
    }
}

/** \brief Octahedral decode: (u, v) in -1 .. 1, as shz_dce_vertex20_unpack gives them (component x n_scale), to a unit vector.
    One reciprocal square root (FSRRA on the SH-4). The corner of the square folds over as the encode does. */
SHZ_INLINE void shz_dce_normal_oct_decode(float u, float v, float out[3]) SHZ_NOEXCEPT {
    float x = u, y = v;
    const float z = 1.0f - shz_fabsf(u) - shz_fabsf(v);
    float k;

    if (z < 0.0f) {
        x = (1.0f - shz_fabsf(v)) * (u >= 0.0f ? 1.0f : -1.0f);
        y = (1.0f - shz_fabsf(u)) * (v >= 0.0f ? 1.0f : -1.0f);
    }
    k = shz_inv_sqrtf(x * x + y * y + z * z);
    out[0] = x * k;
    out[1] = y * k;
    out[2] = z * k;
}

/** \brief Octahedral encode of a unit normal to (u, v) in -1 .. 1 (for making a vertex20 field: round(u x 32767)). */
SHZ_INLINE void shz_dce_normal_oct_encode(const float n[3], float *u, float *v) SHZ_NOEXCEPT {
    const float s = shz_invf(shz_fabsf(n[0]) + shz_fabsf(n[1]) + shz_fabsf(n[2]));     /* the sum is >= 1 for a unit normal */
    float x = n[0] * s, y = n[1] * s;

    if (n[2] < 0.0f) {
        const float ox = x, oy = y;

        x = (1.0f - shz_fabsf(oy)) * (ox >= 0.0f ? 1.0f : -1.0f);
        y = (1.0f - shz_fabsf(ox)) * (oy >= 0.0f ? 1.0f : -1.0f);
    }
    *u = x;
    *v = y;
}

#ifdef __cplusplus
}
#endif

#endif /* SHZ_DCE_NORMAL_H */
