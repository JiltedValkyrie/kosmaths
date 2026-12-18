/* KOSMOS Maths: a baked mesh sent with one light term for each vertex
   ksma_mesh_lit.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM, ksma_mesh.h
*/

/** \file    ksma_mesh_lit.h
    \brief   ksma_mesh_send_lit: the strip-ordered fast path of ksma_mesh_send with a diffuse
             light term worked out for each vertex from a stream of object-space normals, and
             ksma_screen_matrix, the matrix that folds the projection into XMTRX.

    HOW IT DIFFERS FROM ksma_mesh_send. ksma_mesh_send reads XMTRX as the model-to-view matrix
    and projects each vertex with a multiply and an add. This send reads XMTRX as the model-to-
    SCREEN matrix: Screen x View x World, with Screen from ksma_screen_matrix. One FTRV then
    gives X = sx x + cx z, Y = cy z - sy y and Z = z for a model-space point, and the send only
    multiplies X and Y by 1 / Z. That frees the registers the light needs. The words sent are
    within a few ulps of ksma_mesh_send's (X and Y are rounded once more); they are not bit for
    bit the same.

    So ksma_mesh_classify and the clipping path, which work in view space, must not be given
    this XMTRX. Load View x World, classify (and clip, if the mesh is CLIPPED) with it, then
    load Screen x View x World and call this send for a FAST mesh. A mesh takes one path for a
    whole frame, so no prop mixes the two projections.

    THE LIGHT. The caller makes the light once for each object (ksma_mesh_light_make): l =
    0.5 kd L, where L is the unit direction to the light in the object's own space and kd the
    diffuse strength, and the ambient term amb. For each vertex with normal n:
        d = n . l              one FIPR
        m = d + |d|            = 2 max(d, 0) = max(n . (kd L), 0), with no branch
        s = amb + m
    KSMA_MESH_LIT_INTENSITY sends s as a float in word 6, for a header in the PVR's intensity
    colour format (the face colour is in the header). KSMA_MESH_LIT_ARGB sends the record's
    colour with its red, green and blue scaled by s: f = min(FTRC(256 s), 256), c' = (c f) >> 8,
    alpha unchanged. Give amb + kd <= 1 and the clamp never acts.

    THE NORMALS. One float[4] (nx, ny, nz, 0) for each record, in the record order of the strip-
    ordered mesh, on 8 bytes. The indexed form is not supported.

    The routines are plain C on SH4ZAM; none is hand-scheduled assembly. The depth's reciprocal
    is always FSRRA, whatever KSMA_MESH_RECIP says: X and Y are multiplied by it directly, so
    FDIV would not give ksma_mesh_send's bits either. A vertex must lie in front of the eye
    (Z > 0); a build without NDEBUG stops on a failure. A mesh that fails the count check or is
    not strip-ordered sends nothing. On the SH-4 the send sets PR, SZ and RM to 0 for its maths
    and puts the caller's FPSCR back when it returns, once for the whole mesh. FR may be
    either value: SH4ZAM's XMTRX calls leave it flipped, and the send reads XMTRX as it finds it.

    Alignment: the light and the normals on 8 bytes, the RAM destination on 4, the store-queue
      address on 32.
    Cycles: not timed. No SH-4 interpreter check or console bench has run these routines yet;
      only the host test (SH4ZAM's software back end) has.

    Version: v0.10
    The effect: a mesh lit by one diffuse light, the light worked out as each vertex is sent.
    Use it for: unskinned props lit per vertex every frame, with no clipping.
*/

#ifndef KSMA_MESH_LIT_H
#define KSMA_MESH_LIT_H

#include <assert.h>
#include <stdint.h>
#include <sh4zam/shz_sh4zam.h>

#include "ksma_cdefs.h"
#include "ksma_mesh.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KSMA_MESH_LIT_INTENSITY 0   /**< \brief Word 6 is the float intensity s. */
#define KSMA_MESH_LIT_ARGB      1   /**< \brief Word 6 is the record's colour scaled by s. */

#define KSMA_MESH_LIT_ONE_Q8    256u         /**< \brief 1.0 in the colour scale's 8 bits. */
#define KSMA_MESH_LIT_Q8        256.0f       /**< \brief The scale's factor as a float. */
#define KSMA_MESH_LIT_RB_MASK   0x00ff00ffu  /**< \brief Red and blue, a lane of 16 bits each. */
#define KSMA_MESH_LIT_G_MASK    0x0000ff00u
#define KSMA_MESH_LIT_A_MASK    0xff000000u
#define KSMA_MESH_LIT_LANE_SHIFT 8u
#define KSMA_MESH_LIT_SQ_STEP   32u  /**< \brief Bytes of one sent vertex: a store queue. */

/** \brief The diffuse light of one object: the half light vector and the ambient term. */
typedef struct ksma_mesh_light {
    float l[4];     /**< \brief 0.5 kd L in the object's space, then +0. */
    float amb;      /**< \brief The ambient term, >= 0. */
    float spare[3];
} __attribute__((aligned(8))) ksma_mesh_light_t;

typedef char ksma_mesh_lit_chk_light_[sizeof(ksma_mesh_light_t) == 32u ? 1 : -1];

/** \brief Make a light from the unit direction `dir` to the light in the object's space, the
    diffuse strength kd and the ambient term amb. */
SHZ_FORCE_INLINE void ksma_mesh_light_make(ksma_mesh_light_t *out, const float dir[3],
                                           float kd, float amb) SHZ_NOEXCEPT {
    const float half_kd = 0.5f * kd;

    out->l[0] = half_kd * dir[0];
    out->l[1] = half_kd * dir[1];
    out->l[2] = half_kd * dir[2];
    out->l[3] = 0.0f;
    out->amb = amb;
    out->spare[0] = 0.0f;
    out->spare[1] = 0.0f;
    out->spare[2] = 0.0f;
}

/** \brief The matrix that turns a view-space point into (X, Y, Z) with x = X / Z, y = Y / Z
    on the screen: X = sx x + cx z, Y = cy z - sy y, Z = z, W = 1. Made once for a camera.
    Load Screen x View x World with shz_xmtrx_load_4x4(screen_view) then
    shz_xmtrx_load_apply_4x4(&screen_view, &world), or make the product with
    shz_mat4x4_mult. */
SHZ_INLINE void ksma_screen_matrix(shz_mat4x4_t *m, const ksma_mesh_view_t *view) SHZ_NOEXCEPT {
    shz_mat4x4_init_zero(m);
    m->elem2D[0][0] = view->sx;
    m->elem2D[1][1] = -view->sy;
    m->elem2D[2][0] = view->cx;
    m->elem2D[2][1] = view->cy;
    m->elem2D[2][2] = 1.0f;
    m->elem2D[3][3] = 1.0f;
}

/** \brief The light term s = amb + max(n . kd L, 0) of one normal. */
SHZ_FORCE_INLINE float ksma_mesh_lit_term(const float *n, const ksma_mesh_light_t *light)
    SHZ_NOEXCEPT {
    const float d = shz_dot8f(n[0], n[1], n[2], 0.0f,
                              light->l[0], light->l[1], light->l[2], 0.0f);

    return light->amb + (d + shz_fabsf(d));
}

/** \brief A colour with its red, green and blue scaled by s (alpha kept): f = min(FTRC(256 s),
    256), each channel (c f) >> 8. Two multiplies for the three channels. */
SHZ_FORCE_INLINE uint32_t ksma_mesh_lit_scale(uint32_t argb, float s) SHZ_NOEXCEPT {
    const int raw = (int)(s * KSMA_MESH_LIT_Q8);
    const uint32_t f = (uint32_t)(raw < (int)KSMA_MESH_LIT_ONE_Q8 ? raw
                                                                  : (int)KSMA_MESH_LIT_ONE_Q8);
    const uint32_t rb = ((argb & KSMA_MESH_LIT_RB_MASK) * f) >> KSMA_MESH_LIT_LANE_SHIFT;
    const uint32_t g = ((argb & KSMA_MESH_LIT_G_MASK) * f) >> KSMA_MESH_LIT_LANE_SHIFT;

    return (argb & KSMA_MESH_LIT_A_MASK) | (rb & KSMA_MESH_LIT_RB_MASK)
           | (g & KSMA_MESH_LIT_G_MASK);
}

/** \brief Write one lit vertex to address a (ring: the store queues, toggled first; otherwise
    RAM, stepped after) and return the next address. p is the record's point already through
    XMTRX (Screen x View x World); argb is word 6, made by the caller. Shared by the lit sends. */
SHZ_FORCE_INLINE uintptr_t ksma_mesh_put_lit_word_(const ksma_mesh_vtx_t *rec, shz_vec3_t p,
                                                   const ksma_mesh_view_t *v, uint32_t argb,
                                                   uintptr_t a, int ring) SHZ_NOEXCEPT {
    const shz_alias_uint32_t *rw = (const shz_alias_uint32_t *)rec;
    const float inv = shz_invf_fsrra(p.z);
    ksma_strips_vtx_t *o;

#ifndef NDEBUG
    assert(p.z > 0.0f);
#endif
    if (ring) {
        a ^= KSMA_MESH_LIT_SQ_STEP;
    }
    o = (ksma_strips_vtx_t *)a;
    o->flags = rec->cmd;
    o->x = p.x * inv;
    o->y = p.y * inv;
    o->z = inv * v->zs;
    o->u = rw[3];
    o->v = rw[4];
    o->argb = argb;
    o->oargb = v->oargb;
    if (ring) {
        KSMA_STRIPS_SQ_FLUSH_(o);
    } else {
        a += KSMA_MESH_LIT_SQ_STEP;
    }
    return a;
}

/** \brief The checks every lit send makes before it sends: the alignments (debug builds),
    then the mesh's counts and its strip order. Returns 0 when the mesh must send nothing. */
SHZ_FORCE_INLINE int ksma_mesh_lit_ready_(const ksma_mesh_t *mesh, uintptr_t a,
                                          const float (*normals)[4], const void *light,
                                          int ring) SHZ_NOEXCEPT {
    KSMA_ASSERT_ALIGNED(a, ring ? KSMA_MESH_LIT_SQ_STEP : 4u);
    KSMA_ASSERT_ALIGNED(normals, 8);
    KSMA_ASSERT_ALIGNED(light, 8);
    /* Read only by the asserts: an NDEBUG build would call them unused. */
    (void)a;
    (void)normals;
    (void)light;
    (void)ring;
    return ksma_mesh_counts_ok_(mesh) && mesh->form == KSMA_MESH_STRIPS;
}

/** \brief Send one lit record to address a (ring: the store queues, toggled first; otherwise
    RAM, stepped after). Returns the next address. XMTRX holds Screen x View x World. */
SHZ_FORCE_INLINE uintptr_t ksma_mesh_put_lit_(const ksma_mesh_vtx_t *rec, const float *n,
                                              const ksma_mesh_view_t *v,
                                              const ksma_mesh_light_t *light, uintptr_t a,
                                              int ring, int mode) SHZ_NOEXCEPT {
    const shz_vec3_t p = shz_xmtrx_transform_point3(shz_vec3_init(rec->x, rec->y, rec->z));
    const float s = ksma_mesh_lit_term(n, light);
    uint32_t argb;

    if (mode == KSMA_MESH_LIT_ARGB) {
        argb = ksma_mesh_lit_scale(rec->argb, s);
    } else {
        argb = ksma_float_bits(s);
    }
    return ksma_mesh_put_lit_word_(rec, p, v, argb, a, ring);
}

/** \brief Send a strip-ordered, FAST mesh with a light term for each vertex. XMTRX holds the
    model-to-screen matrix (see above); `normals` is one float[4] for each record; `mode` is
    KSMA_MESH_LIT_INTENSITY or KSMA_MESH_LIT_ARGB. `addr` is the destination, read and written
    back: with `ring` set the store-queue address, toggled by 32 and sent with PREF for each
    vertex, as ksma_mesh_send does; otherwise RAM, 32 bytes a vertex. Sends mesh->send_count
    vertices. */
SHZ_INLINE void ksma_mesh_send_lit(const ksma_mesh_t *mesh, const ksma_mesh_view_t *view,
                                   const float (*normals)[4], const ksma_mesh_light_t *light,
                                   int mode, uintptr_t *addr, int ring) SHZ_NOEXCEPT {
    const ksma_mesh_vtx_t *rec = mesh->vtx;
    uintptr_t a = *addr;
    uint32_t i;
#if KSMA_SH4
    uint32_t saved_fpscr;
#endif

    if (!ksma_mesh_lit_ready_(mesh, a, normals, light, ring)) {
        return;
    }
#if KSMA_SH4
    saved_fpscr = ksma_fpscr_get();
    ksma_fpscr_set(saved_fpscr & ~KSMA_FPSCR_PR_SZ_RM);
#endif
    for (i = 0; i < mesh->send_count; i++) {
        a = ksma_mesh_put_lit_(&rec[i], normals[i], view, light, a, ring, mode);
    }
#if KSMA_SH4
    ksma_fpscr_set(saved_fpscr);
#endif
    *addr = a;
}

#ifdef __cplusplus
}
#endif

#endif /* KSMA_MESH_LIT_H */
