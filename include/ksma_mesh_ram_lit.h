/* KOSMOS Maths: a lit mesh stream projected, lit and sent 64 bits at a time

   ksma_mesh_ram_lit.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM
*/

/** \file    ksma_mesh_ram_lit.h
    \brief   ksma_mesh_ram.h's loop with a diffuse light worked out for every vertex in the same
             pass: one FTRV and one FSRRA for the position, one FIPR for the light, and the
             vertex written into a store queue with 8-byte stores.

    The light is ksma_mesh_send_lit's (ksma_mesh_lit.h), in its intensity form: for a vertex
    with object-space normal n and the object's light (ksma_mesh_light_make: l = 0.5 kd L, and
    the ambient term amb),
        d = n . l     s = |d| + (d + amb) = amb + max(n . kd L, 0)
    and s goes out as the vertex's base intensity, a float in word 6. The polygon header must
    use the PVR's intensity colour format (PVR_CLRFMT_INTENSITY): the face colour in the header
    is the light's colour, and it modulates the texture. Word 7, the offset intensity, is 0.

    Words sent for vertex i (as ksma_mesh_ram.h, with XMTRX = P View World from
    ksma_meshr_xmtrx_apply):
        word 0  KSMA_MESH_VERTEX, or KSMA_MESH_VERTEX_EOL when w_i's lowest bit is set
        word 1  X inv      word 2  Y inv      word 3  inv = FSRRA(W W)
        word 4  u          word 5  v          word 6  s          word 7  0

    The stream (32-bit words, on 32 bytes). For n vertices, 10 (n + 1) words, 40 bytes a vertex:
        vertex i, i <= n:  x_i y_i z_i w_i   0 nz_i   nx_i ny_i   u_i v_i
    w is 1.0f, or KSMA_MESHR_W_EOL on a strip's last vertex, as in ksma_mesh_ram.h. Vertex n is
    read, transformed and lit but not sent: the bake makes its position a copy of the last
    vertex's and its normal and u, v zero. The normal's first word must be 0: FIPR multiplies
    it by the ambient term and leaves it as the zero the intensity starts from.

    The loop holds two vertices: while vertex k gets its reciprocal and its stores, vertex
    k + 1 is loaded, transformed and lit. So each vertex's intensity and u, v wait in fr10, fr11
    and fr8, fr9 for one step, and are the first words stored in the next. Each vertex is
    written into its store queue in one go and sent at once. The light sits in fr12 .. fr15 as
    (lx, ly, amb, lz) for the whole loop and XMTRX is never reloaded.

    Call order: as ksma_mesh_ram.h. Load time: ksma_meshr_lit_words, then ksma_meshr_lit_bake.
    Each object: View x World in XMTRX, the sphere test (KSMA_MESH_FAST only), the light in
    the object's space (ksma_mesh_light_make with the light's direction turned into object
    space), ksma_meshr_xmtrx_apply, then ksma_meshr_lit_send_ta inside a direct list after the
    header. ksma_meshr_lit_send_ram writes the records into RAM instead, as
    ksma_meshr_send_ram does.

    FPSCR: any mode on entry; saved, PR, SZ and RM cleared, SZ set for the loop, and the
    caller's word given back. XMTRX: read, not changed. fr0 to fr15 are clobbered.
    Alignment: the stream on 32 bytes (8 is what the loads need), the light on 4, the
    store-queue address on 32.
    Reads: 40 (n + 1) bytes of stream, and PREF up to KSMA_MESHR_LIT_PREF_AHEAD vertices past it.

    Bit-identical: the SH-4 loop to ksma_meshr_lit_send_c on the same machine and XMTRX, all
    eight words (tests/sh4/mesh_ram_check.c). To ksma_mesh_send_lit in its intensity form:
    word 0, 4, 5 and 7 the same, s the same up to FIPR's rounding, x, y and depth within the
    bound of ksma_mesh_ram.h (tests/host/mesh_ram_test.c measures both).

    Version: v0.10
    The effect: a textured mesh lit by one coloured diffuse light and an ambient term, the
      light worked out as each vertex is sent.
    Use it for: dense lit meshes that need no clipping, sent every frame.
*/

#ifndef KSMA_MESH_RAM_LIT_H
#define KSMA_MESH_RAM_LIT_H

#include "ksma_mesh_ram.h"
#include "ksma_mesh_lit.h"   /* ksma_mesh_light_t, ksma_mesh_light_make */

#ifdef __cplusplus
extern "C" {
#endif

/** \brief How many vertices (40 bytes each) ahead the loop prefetches. A build switch. */
#ifndef KSMA_MESHR_LIT_PREF_AHEAD
#define KSMA_MESHR_LIT_PREF_AHEAD 4u
#endif

#define KSMA_MESHR_LIT_VTX_WORDS   10u
#define KSMA_MESHR_LIT_VTX_BYTES   40u

/** \brief Words a stream of n vertices takes: 10 (n + 1). 0 for n = 0. */
/* kosmos:node
   id: ksma.meshr_lit.words
   title: Lit stream words
   call: ksma_meshr_lit_words
   stage: pure
   arg: n int "Vertex count" min=0 default=0
   out: return int "Words"
   see: README.md
*/
SHZ_FORCE_INLINE uint32_t ksma_meshr_lit_words(uint32_t n) SHZ_NOEXCEPT {
    return n ? KSMA_MESHR_LIT_VTX_WORDS * (n + 1u) : 0u;
}

/** \brief Word index of vertex i's position (x y z w). */
SHZ_FORCE_INLINE uint32_t ksma_meshr_lit_pos_at(uint32_t i) SHZ_NOEXCEPT {
    return KSMA_MESHR_LIT_VTX_WORDS * i;
}

/** \brief Word index of vertex i's normal, stored as (0 nz nx ny). */
SHZ_FORCE_INLINE uint32_t ksma_meshr_lit_nrm_at(uint32_t i) SHZ_NOEXCEPT {
    return KSMA_MESHR_LIT_VTX_WORDS * i + 4u;
}

/** \brief Word index of vertex i's texture coordinates (u v). */
SHZ_FORCE_INLINE uint32_t ksma_meshr_lit_uv_at(uint32_t i) SHZ_NOEXCEPT {
    return KSMA_MESHR_LIT_VTX_WORDS * i + 8u;
}

/** \brief Writes vertex i: position, last (1 for a strip's last vertex), normal and texture
    coordinates. A stream of n vertices also needs ksma_meshr_lit_put_pad. Load time. */
SHZ_INLINE void ksma_meshr_lit_put(uint32_t *s, uint32_t i, const float pos[3], int last,
                                   const float nrm[3], float u, float v) SHZ_NOEXCEPT {
    uint32_t *const p = &s[ksma_meshr_lit_pos_at(i)];
    uint32_t *const q = &s[ksma_meshr_lit_nrm_at(i)];
    uint32_t *const t = &s[ksma_meshr_lit_uv_at(i)];

    p[0] = ksma_float_bits(pos[0]);
    p[1] = ksma_float_bits(pos[1]);
    p[2] = ksma_float_bits(pos[2]);
    p[3] = last ? KSMA_MESHR_W_EOL : KSMA_MESHR_W;
    q[0] = 0u;
    q[1] = ksma_float_bits(nrm[2]);
    q[2] = ksma_float_bits(nrm[0]);
    q[3] = ksma_float_bits(nrm[1]);
    t[0] = ksma_float_bits(u);
    t[1] = ksma_float_bits(v);
}

/** \brief Writes vertex n, read past the last of n vertices: vertex n - 1's position with
    w = 1.0f, and a zero normal and zero u, v. n >= 1. */
SHZ_INLINE void ksma_meshr_lit_put_pad(uint32_t *s, uint32_t n) SHZ_NOEXCEPT {
    const uint32_t *const last = &s[ksma_meshr_lit_pos_at(n - 1u)];
    uint32_t *const p = &s[ksma_meshr_lit_pos_at(n)];
    uint32_t k;

    p[0] = last[0];
    p[1] = last[1];
    p[2] = last[2];
    p[3] = KSMA_MESHR_W;
    for (k = 4u; k < KSMA_MESHR_LIT_VTX_WORDS; k++) {
        p[k] = 0u;
    }
}

/** \brief Bakes a mesh's vertices, in send order, with one normal (nx, ny, nz, any) for each
    record of the mesh, into a stream of cap words on 32 bytes. Either form. Returns the
    vertices written, or 0 (nothing written) when the mesh's counts are not good or cap is
    below ksma_meshr_lit_words(send_count). Load time. */
/* kosmos:node
   id: ksma.meshr_lit.bake
   title: Bake lit stream
   call: ksma_meshr_lit_bake
   stage: setup
   arg: s runtime
   arg: cap runtime
   arg: mesh runtime
   arg: normals runtime
   out: return int "Vertices baked"
   see: README.md
*/
SHZ_INLINE uint32_t ksma_meshr_lit_bake(uint32_t *SHZ_RESTRICT s, uint32_t cap,
                                        const ksma_mesh_t *SHZ_RESTRICT mesh,
                                        const float (*normals)[4]) SHZ_NOEXCEPT {
    const uint16_t *list = mesh->strips;
    const uint16_t *const end = list + mesh->strips_len;
    uint32_t i = 0u;

    if (!ksma_mesh_counts_ok_(mesh) || cap < ksma_meshr_lit_words(mesh->send_count)) {
        return 0u;
    }
    KSMA_ASSERT_ALIGNED(s, 32);
    while (list < end) {
        const uint32_t n = *list++;
        uint32_t k;

        for (k = 0u; k < n; k++) {
            const ksma_mesh_vtx_t *r = &mesh->vtx[list[k]];
            const float pos[3] = { r->x, r->y, r->z };

            ksma_meshr_lit_put(s, i, pos, k + 1u == n, normals[list[k]], r->u, r->v);
            i++;
        }
        list += n;
    }
    ksma_meshr_lit_put_pad(s, i);
    return i;
}

/** \brief Plain C: n vertices of the stream through XMTRX, lit by `light`, to `*addr`, as
    ksma_meshr_send_c (ring KSMA_MESHR_RING: the queues in turn; KSMA_MESHR_LINEAR: RAM after
    *addr). The reference of the SH-4 loop, summing s in the loop's order. n >= 1. */
SHZ_INLINE void ksma_meshr_lit_send_c(const uint32_t *s, uint32_t n,
                                      const ksma_mesh_light_t *light, uintptr_t *addr,
                                      int ring) SHZ_NOEXCEPT {
    const shz_alias_uint32_t *w = (const shz_alias_uint32_t *)s;
    uintptr_t a = *addr;
    uint32_t i;

    for (i = 0; i < n; i++) {
        const shz_alias_uint32_t *p = &w[ksma_meshr_lit_pos_at(i)];
        const shz_alias_uint32_t *q = &w[ksma_meshr_lit_nrm_at(i)];
        const shz_alias_uint32_t *t = &w[ksma_meshr_lit_uv_at(i)];
        const shz_vec4_t v = shz_xmtrx_transform_vec4(
            shz_vec4_init(ksma_bits_float(p[0]), ksma_bits_float(p[1]),
                          ksma_bits_float(p[2]), ksma_bits_float(p[3])));
        const float inv = shz_invf_fsrra(v.w);
        const float d = shz_dot8f(light->l[0], light->l[1], light->amb, light->l[2],
                                  ksma_bits_float(q[2]), ksma_bits_float(q[3]),
                                  ksma_bits_float(q[0]), ksma_bits_float(q[1]));
        const float lit = shz_fabsf(d) + (d + light->amb);
        const uint32_t eol = (p[3] & KSMA_MESHR_EOL_BIT) << KSMA_MESHR_EOL_SHIFT;
        shz_alias_uint32_t *o;

        a = ring ? (a ^ 32u) : (a + 32u);
        o = (shz_alias_uint32_t *)a;
        o[0] = KSMA_MESH_VERTEX | eol;
        o[1] = ksma_float_bits(v.y * inv);
        o[2] = ksma_float_bits(v.z * inv);
        o[3] = ksma_float_bits(inv);
        o[4] = t[0];
        o[5] = t[1];
        o[6] = ksma_float_bits(lit);
        o[7] = 0u;
        if (ring) {
            KSMA_STRIPS_SQ_FLUSH_(o);
        }
    }
    *addr = a;
}

#if KSMA_SH4

/* One step: vertex k (set C, command register RWC) gets its reciprocal and is stored and
   sent; vertex k + 1 (set L, RWL) is loaded, transformed, squared and lit.
   On entry fr10, fr11 hold vertex k's (s, 0) and fr8, fr9 its u, v, worked out in the step
   before; they are the first words stored, which frees fv8 for vertex k + 1's normal. The
   normal goes into fv8 as (nx, ny, 0, nz): FIPR fv12, fv8 leaves d in fr11 and 0 in fr10.
   Then fr10 = 0 + d, fr11 = d + amb, fr10 = |fr10|, fr10 += fr11, and fr11 is cleared in the
   branch's delay slot. The queue address is stepped to the top of vertex k's record (NEXT1,
   NEXT2 as in ksma_mesh_ram.h) and the record is stored downwards.
   Prefetch: two steps read 80 bytes and prefetch at 0, 32 and 64 bytes past the read point,
   then step 16 more, so no gap between two prefetches is over a 32-byte line. PF2 is the
   second prefetch of the first step (empty in the second) and ADV the step after it. */
#define KSMA_MESHR_LIT_STEP_(C1, C2, C3, C0P, C2P, RWC, LV, L0P, L2P, L3, RWL, M, PF2, ADV, \
                             B)                                                             \
    "fmov.d  @%[p]+, " L0P "\n\t"                       \
    "fsrra   " C3 "\n\t"                                \
    "mov.l   @(4, %[p]), " RWL "\n\t"                   \
    KSMA_MESHR_NEXT1_##M##_                             \
    "fmov.d  @%[p]+, " L2P "\n\t"                       \
    KSMA_MESHR_NEXT2_##M##_                             \
    "fmov.d  dr10, @-%[sq]\n\t"                         \
    "dt      %[n]\n\t"                                  \
    "fmov.d  @%[p]+, dr10\n\t"                          \
    "ftrv    xmtrx, " LV "\n\t"                         \
    "fmov.d  dr8, @-%[sq]\n\t"                          \
    "shld    %[rs], " RWL "\n\t"                        \
    "fmov.d  @%[p]+, dr8\n\t"                           \
    "or      %[rv], " RWL "\n\t"                        \
    "pref    @%[rp]\n\t"                                \
    "fipr    fv12, fv8\n\t"                             \
    "fmov.d  @%[p]+, dr8\n\t"                           \
    "fmul    " C3 ", " C2 "\n\t"                        \
    PF2                                                 \
    "fmul    " C3 ", " C1 "\n\t"                        \
    "add     " ADV ", %[rp]\n\t"                        \
    "fmul    " L3 ", " L3 "\n\t"                        \
    "fmov.d  " C2P ", @-%[sq]\n\t"                      \
    "fadd    fr11, fr10\n\t"                            \
    "fmov.d  " C0P ", @-%[sq]\n\t"                      \
    "fadd    fr14, fr11\n\t"                            \
    "mov.l   " RWC ", @%[sq]\n\t"                       \
    "fabs    fr10\n\t"                                  \
    "fadd    fr11, fr10\n\t"                            \
    "pref    @%[sq]\n\t"                                \
    B "\n\t"                                            \
    "fldi0   fr11\n\t"

#define KSMA_MESHR_LIT_PF2_  "add     #32, %[rp]\n\tpref    @%[rp]\n\t"

/* The whole loop: the light into fr12 .. fr15 as (lx, ly, amb, lz) (single moves, before SZ
   is set); vertex 0 loaded, transformed and squared into fv0, lit into fr10, fr11 and its
   u, v into fr8, fr9; then the steps four to a turn, so one branch in four is taken. */
#define KSMA_MESHR_LIT_ASM_(M)                                                   \
    KSMA_MESH_FP_ENTER_("%[rs]", "%[rv]")                                        \
    "fmov.s  @%[lt]+, fr12\n\t"                                                  \
    "fmov.s  @%[lt]+, fr13\n\t"                                                  \
    "fmov.s  @%[lt]+, fr15\n\t"                                                  \
    "add     #4, %[lt]\n\t"                                                      \
    "fmov.s  @%[lt], fr14\n\t"                                                   \
    "fschg\n\t"                                                                  \
    "fmov.d  @%[p]+, dr0\n\t"                                                    \
    "mov.l   @(4, %[p]), %[wa]\n\t"                                              \
    "fmov.d  @%[p]+, dr2\n\t"                                                    \
    "mov     #28, %[rs]\n\t"                                                     \
    "fmov.d  @%[p]+, dr10\n\t"                                                   \
    "mov     #-32, %[rv]\n\t"                                                    \
    "fmov.d  @%[p]+, dr8\n\t"                                                    \
    "ftrv    xmtrx, fv0\n\t"                                                     \
    "shll16  %[rv]\n\t"                                                          \
    "fipr    fv12, fv8\n\t"                                                      \
    "fmov.d  @%[p]+, dr8\n\t"                                                    \
    "shld    %[rs], %[wa]\n\t"                                                   \
    "shll8   %[rv]\n\t"                                                          \
    "or      %[rv], %[wa]\n\t"                                                   \
    "fadd    fr11, fr10\n\t"                                                     \
    "fadd    fr14, fr11\n\t"                                                     \
    "fmul    fr3, fr3\n\t"                                                       \
    "fabs    fr10\n\t"                                                           \
    "fadd    fr11, fr10\n\t"                                                     \
    "fldi0   fr11\n"                                                             \
    "1:\n\t"                                                                     \
    KSMA_MESHR_LIT_STEP_("fr1", "fr2", "fr3", "dr0", "dr2", "%[wa]",             \
                         "fv4", "dr4", "dr6", "fr7", "%[wb]", M,                 \
                         KSMA_MESHR_LIT_PF2_, "#32", "bt/s    9f")               \
    KSMA_MESHR_LIT_STEP_("fr5", "fr6", "fr7", "dr4", "dr6", "%[wb]",             \
                         "fv0", "dr0", "dr2", "fr3", "%[wa]", M,                 \
                         "", "#16", "bt/s    9f")                                \
    KSMA_MESHR_LIT_STEP_("fr1", "fr2", "fr3", "dr0", "dr2", "%[wa]",             \
                         "fv4", "dr4", "dr6", "fr7", "%[wb]", M,                 \
                         KSMA_MESHR_LIT_PF2_, "#32", "bt/s    9f")               \
    KSMA_MESHR_LIT_STEP_("fr5", "fr6", "fr7", "dr4", "dr6", "%[wb]",             \
                         "fv0", "dr0", "dr2", "fr3", "%[wa]", M,                 \
                         "", "#16", "bf/s    1b")                                \
    "9:\n\t"                                                                     \
    KSMA_MESH_FP_LEAVE_
#define KSMA_MESHR_LIT_CLOBBERS_                                                 \
    "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7", "fr8", "fr9", "fr10", \
    "fr11", "fr12", "fr13", "fr14", "fr15", "t", "memory"

/** \brief The SH-4 loop to the tile accelerator's queues: the words of
    ksma_meshr_lit_send_c(s, n, light, addr, KSMA_MESHR_RING). `ahead`: prefetch distance in
    bytes. n >= 1. */
SHZ_INLINE void ksma_meshr_lit_send_ta_sh4(const uint32_t *s, uint32_t n,
                                           const ksma_mesh_light_t *light, uintptr_t *addr,
                                           uint32_t ahead) SHZ_NOEXCEPT {
    uintptr_t p = (uintptr_t)s;
    uintptr_t rp = p + ahead;
    uintptr_t sq = *addr;
    uintptr_t lt = (uintptr_t)light;
    uint32_t left = n;
    uint32_t k32 = 32u;
    uint32_t rs;
    uint32_t rv;
    uint32_t wa;
    uint32_t wb;

    __asm__ __volatile__(
        KSMA_MESHR_LIT_ASM_(RING)
        : [p] "+&r" (p), [rp] "+&r" (rp), [sq] "+&r" (sq), [n] "+&r" (left),
          [lt] "+&r" (lt), [rs] "=&r" (rs), [rv] "=&r" (rv), [wa] "=&r" (wa),
          [wb] "=&r" (wb)
        : [k32] "r" (k32)
        : KSMA_MESHR_LIT_CLOBBERS_);
    *addr = sq;
}

/** \brief The SH-4 loop to RAM through the queues: the words of
    ksma_meshr_lit_send_c(s, n, light, addr, KSMA_MESHR_LINEAR) at the queue address. n >= 1. */
SHZ_INLINE void ksma_meshr_lit_send_ram_sh4(const uint32_t *s, uint32_t n,
                                            const ksma_mesh_light_t *light, uintptr_t *addr,
                                            uint32_t ahead) SHZ_NOEXCEPT {
    uintptr_t p = (uintptr_t)s;
    uintptr_t rp = p + ahead;
    uintptr_t sq = *addr;
    uintptr_t lt = (uintptr_t)light;
    uint32_t left = n;
    uint32_t rs;
    uint32_t rv;
    uint32_t wa;
    uint32_t wb;

    __asm__ __volatile__(
        KSMA_MESHR_LIT_ASM_(RAM)
        : [p] "+&r" (p), [rp] "+&r" (rp), [sq] "+&r" (sq), [n] "+&r" (left),
          [lt] "+&r" (lt), [rs] "=&r" (rs), [rv] "=&r" (rv), [wa] "=&r" (wa),
          [wb] "=&r" (wb)
        :
        : KSMA_MESHR_LIT_CLOBBERS_);
    *addr = sq;
}

#undef KSMA_MESHR_LIT_CLOBBERS_
#undef KSMA_MESHR_LIT_PF2_

#endif /* KSMA_SH4 */

#define KSMA_MESHR_LIT_AHEAD_BYTES (KSMA_MESHR_LIT_PREF_AHEAD * KSMA_MESHR_LIT_VTX_BYTES)

/** \brief Sends n lit vertices to the tile accelerator, through XMTRX (folded with
    ksma_meshr_xmtrx_apply). Inside a direct list after an intensity-format header; `sq`: the
    store-queue address (pvr_dr_addr's value), read and written back. n 0 sends nothing. */
/* kosmos:node
   id: ksma.meshr_lit.send_ta
   title: Send lit stream to TA
   call: ksma_meshr_lit_send_ta
   stage: frame
   arg: s runtime
   arg: n runtime
   arg: light runtime
   arg: sq runtime
   see: README.md
*/
SHZ_INLINE void ksma_meshr_lit_send_ta(const uint32_t *s, uint32_t n,
                                       const ksma_mesh_light_t *light,
                                       uint32_t *sq) SHZ_NOEXCEPT {
    uintptr_t a = *sq;

    KSMA_ASSERT_ALIGNED(s, 8);
    KSMA_ASSERT_ALIGNED(a, 32);
    if (n == 0u) {
        return;
    }
#if KSMA_SH4
    ksma_meshr_lit_send_ta_sh4(s, n, light, &a, KSMA_MESHR_LIT_AHEAD_BYTES);
#else
    ksma_meshr_lit_send_c(s, n, light, &a, KSMA_MESHR_RING);
#endif
    *sq = (uint32_t)a;
}

/** \brief Writes n lit vertices as 32-byte records into RAM, as ksma_meshr_send_ram. n 0
    writes nothing. */
SHZ_INLINE void ksma_meshr_lit_send_ram(const uint32_t *s, uint32_t n,
                                        const ksma_mesh_light_t *light,
                                        uintptr_t *sq) SHZ_NOEXCEPT {
    uintptr_t a = *sq;

    KSMA_ASSERT_ALIGNED(s, 8);
    KSMA_ASSERT_ALIGNED(a, 32);
    if (n == 0u) {
        return;
    }
#if KSMA_SH4
    ksma_meshr_lit_send_ram_sh4(s, n, light, &a, KSMA_MESHR_LIT_AHEAD_BYTES);
#else
    ksma_meshr_lit_send_c(s, n, light, &a, KSMA_MESHR_LINEAR);
#endif
    *sq = a;
}

#ifdef __cplusplus
}
#endif

#endif /* KSMA_MESH_RAM_LIT_H */
