/* KOSMOS Maths: a baked mesh sent with an ambient colour and two coloured lights for each vertex
   ksma_mesh_lit2.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM, ksma_mesh.h, ksma_mesh_lit.h
*/

/** \file    ksma_mesh_lit2.h
    \brief   ksma_mesh_send_lit2: ksma_mesh_send_lit's strip-ordered fast path, with the colour of
             each vertex made from an ambient colour and two coloured directional lights, as a
             skinned figure is lit.

    THE LIGHT. For a vertex with normal n (object space, any length the caller chooses):
        d0 = max(n . l0, 0)        d1 = max(n . l1, 0)       one FIPR for both (shz_vec3_dot2)
        c  = amb + c0 d0 + c1 d1   for red, green and blue    two FMACs a channel
        byte = trunc(255 min(c, 1))
    The word sent is alpha | red << 16 | green << 8 | blue. l0 and l1 are the directions to the
    lights in the OBJECT's space, scaled so that n . l is the cosine: for normals stored as signed
    bytes (-127 .. 127) give a scale of 1 / 127 to ksma_mesh_light2_make. amb, c0 and c1 are >= 0;
    a channel is clamped at 1 and never below 0 (every term is >= 0).

    XMTRX, the projection and the normals stream are those of ksma_mesh_send_lit (see
    ksma_mesh_lit.h): XMTRX holds Screen x View x World, and normals holds one float[4]
    (nx, ny, nz, 0) for each record of the strip-ordered mesh, on 8 bytes.

    Inputs: amb, c0, c1 in [0, inf); the normals and the light vectors finite.
    Alignment: the light on 8 bytes (its type asks for it), the normals on 8.
    Error bound: each channel is within one step of 255 (one byte) of trunc(255 min(c, 1)) worked
      in double; the dot products round once (FIPR) where the reference rounds per term.
    Bit-identical to the same formula written in C with shz_vec3_dot2, shz_fmaxf and shz_fmaf
      (ksma_mesh_lit2_argb_c): YES (tests/host/meshlit2_test.c). To a double reference: NO.
*/

#ifndef KSMA_MESH_LIT2_H
#define KSMA_MESH_LIT2_H

#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <sh4zam/shz_sh4zam.h>

#include "ksma_mesh.h"
#include "ksma_mesh_lit.h"

#define KSMA_MESH_LIT2_BYTE   255.0f   /**< \brief A channel of 1 as a byte. */
#define KSMA_MESH_LIT2_RED    16u      /**< \brief Shift of the red byte in the colour word. */
#define KSMA_MESH_LIT2_GREEN  8u       /**< \brief Shift of the green byte. */

/** \brief Two coloured lights and an ambient colour, for one object, on 8 bytes. */
typedef struct ksma_mesh_light2 {
    shz_vec3_t l0;       /**< \brief The direction to light 0 in the object's space, scaled. */
    shz_vec3_t l1;       /**< \brief The same for light 1. */
    float amb[3];        /**< \brief The ambient colour: red, green, blue. */
    float c0[3];         /**< \brief Light 0's colour. */
    float c1[3];         /**< \brief Light 1's colour. */
    uint32_t alpha;      /**< \brief The alpha byte, already in bits 24 .. 31. */
    uint32_t spare[2];
} __attribute__((aligned(8))) ksma_mesh_light2_t;

/** \brief Fill a light. dir0 and dir1: the directions to the lights in the object's space;
    scale: what makes n . (scale dir) the cosine for the caller's normals (1 for unit normals,
    1 / 127 for signed bytes). The colours are copied as they are. */
SHZ_INLINE void ksma_mesh_light2_make(ksma_mesh_light2_t *out, shz_vec3_t dir0, shz_vec3_t dir1,
                                      float scale, const float amb[3], const float c0[3],
                                      const float c1[3], uint32_t alpha) SHZ_NOEXCEPT {
    unsigned k;

    out->l0 = shz_vec3_scale(dir0, scale);
    out->l1 = shz_vec3_scale(dir1, scale);
    for (k = 0u; k < 3u; k++) {
        out->amb[k] = amb[k];
        out->c0[k] = c0[k];
        out->c1[k] = c1[k];
    }
    out->alpha = alpha;
    out->spare[0] = 0u;
    out->spare[1] = 0u;
}

/** \brief One channel's byte: trunc(255 min(amb + c0 d0 + c1 d1, 1)). */
SHZ_FORCE_INLINE uint32_t ksma_mesh_lit2_byte_(float amb, float c0, float c1, float d0,
                                               float d1) SHZ_NOEXCEPT {
    const float c = shz_fmaf(c1, d1, shz_fmaf(c0, d0, amb));

    return (uint32_t)(shz_fminf(c, 1.0f) * KSMA_MESH_LIT2_BYTE);
}

/** \brief The colour word of one normal (n: x, y, z). Plain C on SH4ZAM; this is also the
    reference the send is tested against. */
SHZ_INLINE uint32_t ksma_mesh_lit2_argb_c(const float *n, const ksma_mesh_light2_t *light)
    SHZ_NOEXCEPT {
    const shz_vec2_t d = shz_vec3_dot2(shz_vec3_init(n[0], n[1], n[2]), light->l0, light->l1);
    const float d0 = shz_fmaxf(d.x, 0.0f);
    const float d1 = shz_fmaxf(d.y, 0.0f);

    return light->alpha
         | ksma_mesh_lit2_byte_(light->amb[0], light->c0[0], light->c1[0], d0, d1)
               << KSMA_MESH_LIT2_RED
         | ksma_mesh_lit2_byte_(light->amb[1], light->c0[1], light->c1[1], d0, d1)
               << KSMA_MESH_LIT2_GREEN
         | ksma_mesh_lit2_byte_(light->amb[2], light->c0[2], light->c1[2], d0, d1);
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
        a ^= 32u;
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
        a += 32u;
    }
    return a;
}

/** \brief Send a strip-ordered, FAST mesh lit by two lights. XMTRX holds the model-to-screen
    matrix (ksma_mesh_lit.h); `normals` is one float[4] for each record, on 8 bytes; `addr` is
    the destination, read and written back: with `ring` set the store-queue address, toggled
    by 32 and sent with PREF for each vertex; otherwise RAM, 32 bytes a vertex. Sends
    mesh->send_count vertices. */
SHZ_INLINE void ksma_mesh_send_lit2(const ksma_mesh_t *mesh, const ksma_mesh_view_t *view,
                                    const float (*normals)[4], const ksma_mesh_light2_t *light,
                                    uintptr_t *addr, int ring) SHZ_NOEXCEPT {
    const ksma_mesh_vtx_t *rec = mesh->vtx;
    uintptr_t a = *addr;
    uint32_t i;

    assert(mesh->form == KSMA_MESH_STRIPS);
    KSMA_ASSERT_ALIGNED(a, ring ? 32 : 4);
    KSMA_ASSERT_ALIGNED(normals, 8);
    KSMA_ASSERT_ALIGNED(light, 8);
    for (i = 0; i < mesh->send_count; i++) {
        a = ksma_mesh_put_lit2_(&rec[i], normals[i], view, light, a, ring);
    }
    *addr = a;
}

#endif /* KSMA_MESH_LIT2_H */
