/* KOSMOS Maths: a baked mesh sent with an ambient colour and two coloured lights for each vertex

   ksma_mesh_lit2.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM
*/

/** \file    ksma_mesh_lit2.h
    \brief   ksma_mesh_send_lit2: ksma_mesh_send_lit's strip-ordered fast path, with the colour of
             each vertex made from an ambient colour and two coloured directional lights, as a
             skinned figure is lit.

    THE LIGHT. For a vertex with normal n (object space, any length the caller chooses):
        d0 = max(n . l0, 0)        d1 = max(n . l1, 0)       one FIPR for both (shz_vec3_dot2)
        c  = amb + c0 d0 + c1 d1   for red, green and blue    two FMACs a channel
        byte = trunc(255 min(c, 1))
    The word sent is alpha | red << 16 | green << 8 | blue. The record's own colour word is NOT
    read: the colour comes from the light alone, and alpha is the light's. l0 and l1 are the
    directions to the lights in the OBJECT's space, scaled so that n . l is the cosine: for
    normals stored as signed bytes (-127 .. 127) give a scale of 1 / 127 to
    ksma_mesh_light2_make, for unit float normals a scale of 1. ksma_mesh_light2_make clamps
    amb, c0 and c1 to 0 and above, so every term is >= 0 and a channel never goes below 0.

    ksma_mesh_light_make (ksma_mesh_lit.h) takes a float[3] and a strength kd, because its one
    light is a single scalar term. This light takes shz_vec3_t directions and a separate scale,
    because the two lights carry their own colours and the scale belongs to the normals' format.

    WHAT THE SEND NEEDS. The same as ksma_mesh_send_lit (ksma_mesh_lit.h, included for its
    vertex put, its screen matrix and the store-queue step):
    - XMTRX holds Screen x View x World (ksma_screen_matrix).
    - The mesh is strip-ordered, and ksma_mesh_classify called it KSMA_MESH_FAST under View x
      World. A mesh that crosses the near plane or a guard plane must not come here: this send
      does not clip, and the clipping path does not light. The caller draws such a mesh another
      way. A mesh that fails the count check, or is not strip-ordered, sends nothing.
    - the bake guarantees send_count <= vtx_count, so the send reads only records that exist.
    - normals holds one float[4] (nx, ny, nz, 0) for each record, on 8 bytes.
    - FPSCR: FR must be 0 on entry, the state GCC's -m4-single code keeps; a debug build
      asserts it. The routine sets PR, SZ and RM to 0 itself, for its own maths, and puts the
      caller's FPSCR back when it returns. It does this once for the whole mesh.
    - The depth's reciprocal is FSRRA, whatever KSMA_MESH_RECIP says: the lit sends multiply
      X and Y by it directly, so FDIV would buy no matching bits with ksma_mesh_send.

    Inputs: amb, c0, c1 finite (negative values are clamped to 0 at make time); the normals and
      the light vectors finite. A NaN input gives an unspecified colour byte.
    Alignment: the light on 8 bytes, the normals on 8, the RAM destination on 4, the store-queue
      address on 32.
    Error bound: the float sum c is within a few ulps of the exact sum (one FIPR rounding for each
      dot product, one for each FMAC), so a byte differs from trunc(255 min(c, 1)) worked in
      double only when 255 c is that close to a whole number, and then by one. Measured over
      50,000 random byte normals, lights and colours (tests/host/meshlit2_test.c): 0 bytes.
    Bit-identical: the colour word equals ksma_mesh_lit2_argb_c's (the send calls it). x, y and
      depth are within the bound ksma_mesh_lit.h states against ksma_mesh_send.
    Cycles: not timed. No console timing exists for this routine. tests/sh4/meshlit2_check.c
      runs the SH-4 build in the interpreter (tests/sh4run). It checks the colour bytes against
      the double reference, the RAM send against the host's send, the store-queue transfers,
      and that FPSCR and XMTRX are unchanged.

    Version: v0.10
    The effect: a skinned figure lit by an ambient colour and two coloured lights, the colour
      worked out as each vertex is sent.
    Use it for: figures and weapons that are lit per vertex every frame, with no clipping.
*/

#ifndef KSMA_MESH_LIT2_H
#define KSMA_MESH_LIT2_H

#include <assert.h>
#include <stdint.h>
#include <sh4zam/shz_sh4zam.h>

#include "ksma_cdefs.h"
#include "ksma_mesh.h"
#include "ksma_mesh_lit.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KSMA_MESH_LIT2_BYTE        255.0f       /**< \brief A channel of 1 as a byte. */
#define KSMA_MESH_LIT2_RED         16u          /**< \brief Shift of the red byte. */
#define KSMA_MESH_LIT2_GREEN       8u           /**< \brief Shift of the green byte. */
#define KSMA_MESH_LIT2_ALPHA_MASK  0xff000000u  /**< \brief The alpha byte of a colour word. */

/** \brief Two coloured lights and an ambient colour, for one object, on 8 bytes. */
typedef struct ksma_mesh_light2 {
    shz_vec3_t l0;       /**< \brief The direction to light 0 in the object's space, scaled. */
    shz_vec3_t l1;       /**< \brief The same for light 1. */
    float amb[3];        /**< \brief The ambient colour: red, green, blue, each >= 0. */
    float c0[3];         /**< \brief Light 0's colour, each >= 0. */
    float c1[3];         /**< \brief Light 1's colour, each >= 0. */
    uint32_t alpha;      /**< \brief The alpha byte, in bits 24 .. 31; the rest 0. */
    uint32_t spare[2];
} __attribute__((aligned(8))) ksma_mesh_light2_t;

typedef char ksma_mesh_lit2_chk_light_[(sizeof(ksma_mesh_light2_t) == 72u
                                        && __alignof__(ksma_mesh_light2_t) == 8u) ? 1 : -1];

/** \brief Fill a light, once for each object a frame. dir0 and dir1: the directions to the
    lights in the object's space; scale: what makes n . (scale dir) the cosine for the caller's
    normals (1 for unit normals, 1 / 127 for signed bytes). amb, c0 and c1 are copied with
    negative values clamped to 0; alpha keeps its top byte only. Overwrites all of *out. */
SHZ_INLINE void ksma_mesh_light2_make(ksma_mesh_light2_t *out, shz_vec3_t dir0, shz_vec3_t dir1,
                                      float scale, const float amb[3], const float c0[3],
                                      const float c1[3], uint32_t alpha) SHZ_NOEXCEPT {
    unsigned k;

    const shz_vec3_t s0 = shz_vec3_scale(dir0, scale);
    const shz_vec3_t s1 = shz_vec3_scale(dir1, scale);

    /* Field by field: a whole-struct assignment would call memcpy on the SH-4. */
    out->l0.x = s0.x;
    out->l0.y = s0.y;
    out->l0.z = s0.z;
    out->l1.x = s1.x;
    out->l1.y = s1.y;
    out->l1.z = s1.z;
    for (k = 0u; k < 3u; k++) {
        out->amb[k] = shz_fmaxf(amb[k], 0.0f);
        out->c0[k] = shz_fmaxf(c0[k], 0.0f);
        out->c1[k] = shz_fmaxf(c1[k], 0.0f);
    }
    out->alpha = alpha & KSMA_MESH_LIT2_ALPHA_MASK;
    out->spare[0] = 0u;
    out->spare[1] = 0u;
}

/** \brief One channel's byte: trunc(255 min(amb + c0 d0 + c1 d1, 1)), every input >= 0. The
    float goes to int first: the SH-4's FTRC is a signed conversion. */
SHZ_FORCE_INLINE uint32_t ksma_mesh_lit2_byte_(float amb, float c0, float c1, float d0,
                                               float d1) SHZ_NOEXCEPT {
    const float c = shz_fmaf(c1, d1, shz_fmaf(c0, d0, amb));

    return (uint32_t)(int)(shz_fminf(c, 1.0f) * KSMA_MESH_LIT2_BYTE) & 0xffu;
}

/** \brief The colour word of one normal (n: x, y, z; n[3] is not read). Plain C on SH4ZAM; the
    send calls it for each vertex. */
SHZ_INLINE uint32_t ksma_mesh_lit2_argb_c(const float *n, const ksma_mesh_light2_t *light)
    SHZ_NOEXCEPT {
    const shz_vec2_t d = shz_vec3_dot2(shz_vec3_init(n[0], n[1], n[2]), light->l0, light->l1);
    const float d0 = shz_fmaxf(d.x, 0.0f);
    const float d1 = shz_fmaxf(d.y, 0.0f);
    const uint32_t r = ksma_mesh_lit2_byte_(light->amb[0], light->c0[0], light->c1[0], d0, d1);
    const uint32_t g = ksma_mesh_lit2_byte_(light->amb[1], light->c0[1], light->c1[1], d0, d1);
    const uint32_t b = ksma_mesh_lit2_byte_(light->amb[2], light->c0[2], light->c1[2], d0, d1);

    return light->alpha | r << KSMA_MESH_LIT2_RED | g << KSMA_MESH_LIT2_GREEN | b;
}

/** \brief Send one record lit by two lights to address a (ring: the store queues, toggled
    first; otherwise RAM, stepped after). Returns the next address. XMTRX holds
    Screen x View x World. */
SHZ_FORCE_INLINE uintptr_t ksma_mesh_put_lit2_(const ksma_mesh_vtx_t *rec, const float *n,
                                               const ksma_mesh_view_t *v,
                                               const ksma_mesh_light2_t *light, uintptr_t a,
                                               int ring) SHZ_NOEXCEPT {
    const shz_alias_uint32_t *rw = (const shz_alias_uint32_t *)rec;
    const shz_vec3_t p = shz_xmtrx_transform_point3(shz_vec3_init(rec->x, rec->y, rec->z));
    const float inv = shz_invf_fsrra(p.z);
    const uint32_t argb = ksma_mesh_lit2_argb_c(n, light);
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

/** \brief Send a strip-ordered, FAST mesh lit by two lights.
    Inputs: XMTRX holds Screen x View x World; `normals` is one float[4] for each record, on 8
    bytes; `light` on 8 bytes. `addr` is the destination, read and written back: with `ring`
    set the store-queue address, on 32, toggled by 32 and sent with PREF for each vertex;
    otherwise RAM on 4, 32 bytes a vertex. Sends mesh->send_count vertices, or nothing for a
    mesh that fails ksma_mesh_counts_ok_ or is not strip-ordered.
    Overwrites: the destination only; XMTRX and FPSCR are left as they were. */
SHZ_INLINE void ksma_mesh_send_lit2(const ksma_mesh_t *mesh, const ksma_mesh_view_t *view,
                                    const float (*normals)[4], const ksma_mesh_light2_t *light,
                                    uintptr_t *addr, int ring) SHZ_NOEXCEPT {
    const ksma_mesh_vtx_t *rec = mesh->vtx;
    uintptr_t a = *addr;
    uint32_t i;
#if KSMA_SH4
    uint32_t saved_fpscr;
#endif

    KSMA_ASSERT_ALIGNED(a, ring ? KSMA_MESH_LIT_SQ_STEP : 4u);
    KSMA_ASSERT_ALIGNED(normals, 8);
    KSMA_ASSERT_ALIGNED(light, 8);
    if (!ksma_mesh_counts_ok_(mesh) || mesh->form != KSMA_MESH_STRIPS) {
        return;
    }
#if KSMA_SH4
    saved_fpscr = ksma_mesh_lit_fpscr_get_();
    assert((saved_fpscr & KSMA_MESH_LIT_FPSCR_FR) == 0u);
    ksma_mesh_lit_fpscr_set_(saved_fpscr & ~KSMA_MESH_LIT_FPSCR_SET_ZERO);
#endif
    for (i = 0; i < mesh->send_count; i++) {
        a = ksma_mesh_put_lit2_(&rec[i], normals[i], view, light, a, ring);
    }
#if KSMA_SH4
    ksma_mesh_lit_fpscr_set_(saved_fpscr);
#endif
    *addr = a;
}

#ifdef __cplusplus
}
#endif

#endif /* KSMA_MESH_LIT2_H */
