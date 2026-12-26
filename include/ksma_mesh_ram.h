/* KOSMOS Maths: a mesh stream projected and sent 64 bits at a time, to the TA or to RAM

   ksma_mesh_ram.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM
*/

/** \file    ksma_mesh_ram.h
    \brief   The fast path of ksma_mesh (a mesh wholly in front of the near plane and inside the
             guard band) rebuilt around 8-byte moves: each vertex is read as four pairs of words,
             transformed and projected by one FTRV and one FSRRA, and written as four pairs of
             words into a store queue, which sends it to the tile accelerator or to RAM.

    The idea. ksma_mesh moves every word of a vertex on its own: eight loads, eight stores and
    three register moves for each vertex, and the SH-4 does one load or store a cycle. Here:
    - The projection is folded into the matrix (ksma_meshr_xmtrx_apply). FTRV gives, in one
      step, screen x and screen y still to be divided by depth, and the depth itself. One FSRRA
      gives 1 / depth, which is the depth word the tile accelerator takes, and two multiplies
      finish x and y. No constant is held in a register, and no register is copied.
    - With FPSCR.SZ = 1 every FMOV moves a pair of words. The stream is laid out so that each
      pair a vertex needs is one 8-byte load, and the four pairs of the vertex sent are four
      8-byte stores: (command, x), (y, depth), (u, v), (argb, oargb).
    - The command word is written over the first word of the queue with one 32-bit store. A
      strip's last vertex is marked by the lowest bit of its w, read as an integer: w = 1.0f for
      a vertex, 1.0f with its lowest bit set for the last vertex of a strip (KSMA_MESHR_W_EOL).
      The w moves the translation by 2^-23 of itself on those vertices, far below a pixel.
    - Three vertices are in flight: while vertex k - 1 is stored and sent, vertex k gets its
      reciprocal and its two multiplies, and vertex k + 1 is transformed; vertex k + 2 is
      loaded. The loop is unrolled three times so the register sets take turns without moves.

    The stream (ksma_meshr_blk_t, 32-byte blocks on a multiple of 32). For a mesh of n vertices
    in send order (the order of its strips), n + 1 blocks:
        block -1 (the head):  x0 y0 z0 w0   x1 y1 z1 w1
        block j, 0 <= j < n:  u_j v_j argb_j oargb_j   x_(j+2) y_(j+2) z_(j+2) w_(j+2)
    Block j holds what vertex j sends besides its position, and the position of vertex j + 2,
    so one pointer walks the stream once, 32 bytes a vertex, and loads each vertex's position
    two vertices before it is sent. The positions of vertices n and n + 1 (in the last two
    blocks, or in the head for n = 1) are read and transformed but never sent: the bake makes
    them copies of the last vertex. ksma_meshr_bake writes the stream from a baked ksma_mesh_t.

    Words sent for vertex i, with (c, X, Y, W) = XMTRX (x_i, y_i, z_i, w_i):
        word 0  KSMA_MESH_VERTEX, or KSMA_MESH_VERTEX_EOL when w_i's lowest bit is set
        word 1  X inv      word 2  Y inv      word 3  inv = FSRRA(W W) = 1 / |W|
        words 4 to 7  u, v, argb, oargb as the block holds them
    c is not sent (its word is overwritten by the command). With XMTRX = P View World, P from
    ksma_meshr_xmtrx_apply, the words are cx + sx x / z, cy - sy y / z and zs / z, the view's
    projection (ksma_mesh_view_t), with x, y, z in view space.

    Call order:
    1. Load time: ksma_meshr_blocks (how many blocks a mesh needs), then ksma_meshr_bake from a
       mesh baked by ksma_mesh_bake (either form) into an array of that many blocks.
    2. Each object: load XMTRX with View x World as for ksma_mesh, test the mesh's sphere
       (ksma_mesh_classify: only KSMA_MESH_FAST meshes may be sent here), then
       ksma_meshr_xmtrx_apply(&view) to fold the projection in, then one of the senders.
       Objects that share one matrix (a static world) fold once and send each mesh.
    3. To the tile accelerator: ksma_meshr_send_ta inside a direct list, after the header, with
       the store-queue address KallistiOS keeps (pvr_dr_addr), as ksma_mesh_send.
       To RAM: sq = ksma_meshr_ram_begin(buffer) (Dreamcast; it takes KallistiOS's store-queue
       lock and points the queues at RAM), any number of ksma_meshr_send_ram(stream, n, &sq),
       then ksma_meshr_ram_end() before anything reads the buffer (a DMA to the tile
       accelerator). Each send writes n 32-byte records, one after another.
       To two RAM buffers at once (a vertex that two screen bands need): ksma_meshr_send_ram2
       with two addresses. Each vertex is transformed once, written into a store queue once and
       sent twice, one PREF for each buffer. The two write positions must sit on the same
       multiple of 64 plus the same 0 or 32 (address bit 5: it picks the queue), or the call
       sends the mesh twice, once to each buffer. Keep them in step by giving both buffers the
       same 64-byte phase, for example by sending a header twice into one of them.

    RAM buffers: on a multiple of 32, in main RAM, and not held in the operand cache: the store
    queues write around the cache, so a dirty cache line of the buffer written back later
    would overwrite the vertices. Purge the buffer from the cache once when it is allocated
    (dcache_purge_range), never write it through the cache, and invalidate the lines before the
    CPU reads it back (dcache_inval_range). ksma_meshr_ram_end waits until both queues have
    finished writing.

    The tile accelerator path: inside pvr_list_begin .. pvr_list_finish of a direct list,
    never a DMA list, exactly as ksma_mesh_send (its comment has the store-queue rules).

    FPSCR: any mode on entry; the asm saves the caller's FPSCR, clears PR, SZ and RM, sets SZ,
    and gives the caller's word back. XMTRX: read, not changed (ksma_meshr_xmtrx_apply changes
    it). Registers: fr0 to fr15 are clobbered.

    Alignment: the blocks on a multiple of 32 (8 is what the 8-byte loads need; 32 keeps one
    block in one cache line); the store-queue and RAM addresses on a multiple of 32.

    Reads: the n + 1 blocks of the stream, each once, and PREF reaches up to
    KSMA_MESHR_PREF_AHEAD blocks past the last (a prefetch never faults and reads nothing).

    Error bound, against the exact projection of the exact view-space point: FTRV's own
    ((largest product + |result|) 2^-23 for each of X, Y, W, per the manual), FSRRA's, and one
    rounding for each multiply; the w of a strip's last vertex adds 2^-23 of the translation.
    Against ksma_mesh_send_c on the same mesh and view the screen words differ in the last bits
    (the projection is folded into the matrix, and the centre is multiplied by the reciprocal
    instead of added after it): tests/host/mesh_ram_test.c measures the difference.

    Bit-identical: the SH-4 loop to ksma_meshr_send_c on the same machine and XMTRX, YES (the
    same FTRV, the same FSRRA of the same product, the same multiplies), all eight words of
    every vertex (tests/sh4/mesh_ram_check.c). To ksma_mesh_send: NO, see above.

    Cycles E: the strip loop of ksma_mesh is about 24 a vertex; this loop is 12 a vertex to the
    tile accelerator and to RAM, 13 to two RAM buffers (tests/sh4/mesh_ram_bench.c, the
    interpreter's model, every access a cache hit). The model knows nothing of the bus: the
    store queues cannot empty faster than the bus takes 32 bytes.

    Version: v0.10
    The effect: nothing on screen by itself. The same triangles as ksma_mesh's fast path.
    Use it for: dense static and moving meshes that need no clipping, sent every frame, and
    vertex lists built in RAM for a DMA to the tile accelerator.
*/

#ifndef KSMA_MESH_RAM_H
#define KSMA_MESH_RAM_H

#include "ksma_cdefs.h"
#include "ksma_mesh.h"   /* ksma_mesh_t, ksma_mesh_view_t, the command words, the FPSCR macros */

#ifdef _arch_dreamcast
#include <dc/sq.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

/** \brief w of a vertex: 1.0f. */
#define KSMA_MESHR_W 0x3f800000u

/** \brief w of a strip's last vertex: 1.0f with its lowest bit set. */
#define KSMA_MESHR_W_EOL 0x3f800001u

/** \brief The bit of w that marks a strip's last vertex, and how far it moves to reach the
    tile accelerator's end-of-strip bit (bit 28 of the command word). */
#define KSMA_MESHR_EOL_BIT   1u
#define KSMA_MESHR_EOL_SHIFT 28

/** \brief How many blocks ahead the loop prefetches. A build switch for the console bench. */
#ifndef KSMA_MESHR_PREF_AHEAD
#define KSMA_MESHR_PREF_AHEAD 4u
#endif

/** \brief Words in a block, bytes in a block. */
#define KSMA_MESHR_BLK_WORDS 8u
#define KSMA_MESHR_BLK_BYTES 32u

/** \brief One 32-byte block of the stream, on a multiple of 32 by its type. */
typedef struct ksma_meshr_blk {
    uint32_t w[KSMA_MESHR_BLK_WORDS];
} __attribute__((aligned(32))) ksma_meshr_blk_t;

typedef char ksma_meshr_chk_blk_size_[sizeof(ksma_meshr_blk_t) == 32u ? 1 : -1];
typedef char ksma_meshr_chk_blk_align_[__alignof__(ksma_meshr_blk_t) == 32u ? 1 : -1];

/** \brief Blocks a stream of n vertices takes: n + 1. 0 for n = 0. */
/* kosmos:node
   id: ksma.meshr.blocks
   title: Static stream blocks
   call: ksma_meshr_blocks
   stage: pure
   arg: n int "Vertex count" min=0 default=0
   out: return int "Blocks"
   see: README.md
*/
SHZ_FORCE_INLINE uint32_t ksma_meshr_blocks(uint32_t n) SHZ_NOEXCEPT {
    return n ? n + 1u : 0u;
}

/** \brief Word index, from the start of the stream, of vertex i's position (x y z w). */
SHZ_FORCE_INLINE uint32_t ksma_meshr_pos_at(uint32_t i) SHZ_NOEXCEPT {
    return i ? (i - 1u) * KSMA_MESHR_BLK_WORDS + 4u : 0u;
}

/** \brief Word index of vertex i's carried words (u v argb oargb). */
SHZ_FORCE_INLINE uint32_t ksma_meshr_attr_at(uint32_t i) SHZ_NOEXCEPT {
    return (i + 1u) * KSMA_MESHR_BLK_WORDS;
}

/** \brief Writes vertex i into a stream: position (x, y, z), last (1 for a strip's last
    vertex), and the four carried words. Any order of i; a stream of n vertices also needs the
    positions of i = n and n + 1 (ksma_meshr_put_pad). Load time. */
SHZ_INLINE void ksma_meshr_put(ksma_meshr_blk_t *s, uint32_t i, float x, float y, float z,
                               int last, uint32_t u, uint32_t v, uint32_t argb,
                               uint32_t oargb) SHZ_NOEXCEPT {
    uint32_t *const w = &s[0].w[0];
    uint32_t *const p = &w[ksma_meshr_pos_at(i)];
    uint32_t *const a = &w[ksma_meshr_attr_at(i)];

    p[0] = ksma_float_bits(x);
    p[1] = ksma_float_bits(y);
    p[2] = ksma_float_bits(z);
    p[3] = last ? KSMA_MESHR_W_EOL : KSMA_MESHR_W;
    a[0] = u;
    a[1] = v;
    a[2] = argb;
    a[3] = oargb;
}

/** \brief Writes the positions read past the last of n vertices (i = n and n + 1) as copies of
    vertex n - 1's, with w = 1.0f. n >= 1. */
SHZ_INLINE void ksma_meshr_put_pad(ksma_meshr_blk_t *s, uint32_t n) SHZ_NOEXCEPT {
    uint32_t *const w = &s[0].w[0];
    const uint32_t *const last = &w[ksma_meshr_pos_at(n - 1u)];
    uint32_t k;

    for (k = n; k < n + 2u; k++) {
        uint32_t *const p = &w[ksma_meshr_pos_at(k)];

        p[0] = last[0];
        p[1] = last[1];
        p[2] = last[2];
        p[3] = KSMA_MESHR_W;
    }
}

/** \brief Bakes a mesh's vertices, in send order, into a stream: the strips one after another,
    each strip's last vertex marked, every vertex's u, v and argb as its record holds them and
    oargb as given. `mesh`: baked by ksma_mesh_bake or ksma_mesh_adopt, either form.
    `s`: cap blocks on a multiple of 32. Returns the vertices written (mesh->send_count), or 0
    when the mesh's counts are not good or cap < ksma_meshr_blocks(send_count); then nothing
    is written. Load time: one walk of the strip list. */
/* kosmos:node
   id: ksma.meshr.bake
   title: Bake static stream
   call: ksma_meshr_bake
   stage: setup
   arg: s runtime
   arg: cap runtime
   arg: mesh runtime
   arg: oargb int "Offset ARGB" default=0
   out: return int "Vertices baked"
   see: README.md
*/
SHZ_INLINE uint32_t ksma_meshr_bake(ksma_meshr_blk_t *SHZ_RESTRICT s, uint32_t cap,
                                    const ksma_mesh_t *SHZ_RESTRICT mesh,
                                    uint32_t oargb) SHZ_NOEXCEPT {
    const uint16_t *list = mesh->strips;
    const uint16_t *const end = list + mesh->strips_len;
    uint32_t i = 0u;

    if (!ksma_mesh_counts_ok_(mesh) || cap < ksma_meshr_blocks(mesh->send_count)) {
        return 0u;
    }
    KSMA_ASSERT_ALIGNED(s, 32);
    while (list < end) {
        const uint32_t n = *list++;
        uint32_t k;

        for (k = 0u; k < n; k++) {
            const ksma_mesh_vtx_t *r = &mesh->vtx[list[k]];
            const uint32_t u = ksma_float_bits(r->u);
            const uint32_t v = ksma_float_bits(r->v);

            ksma_meshr_put(s, i, r->x, r->y, r->z, k + 1u == n, u, v, r->argb, oargb);
            i++;
        }
        list += n;
    }
    ksma_meshr_put_pad(s, i);
    return i;
}

/** \brief The projection folded into the matrix, P: with XMTRX = P M and (c, X, Y, W) =
    XMTRX p, X / W = cx + sx x / z, Y / W = cy - sy y / z and 1 / W = zs / z, where
    (x, y, z) = M p is the point in view space. Column-major, as shz_mat4x4_t. The view's sx,
    sy, cx, cy and zs are read; zs must be above 0. Row 0 (the command's lane) is zero. */
SHZ_INLINE void ksma_meshr_proj(shz_mat4x4_t *out, const ksma_mesh_view_t *view) SHZ_NOEXCEPT {
    const float k = shz_invf(view->zs);
    uint32_t i;

    for (i = 0u; i < 16u; i++) {
        out->elem[i] = 0.0f;
    }
    out->elem[0u * 4u + 1u] = view->sx * k;    /* row 1: X = sx x + cx z, over zs */
    out->elem[2u * 4u + 1u] = view->cx * k;
    out->elem[1u * 4u + 2u] = -view->sy * k;   /* row 2: Y = -sy y + cy z, over zs */
    out->elem[2u * 4u + 2u] = view->cy * k;
    out->elem[2u * 4u + 3u] = k;               /* row 3: W = z / zs */
}

/** \brief XMTRX = P XMTRX: folds the view's projection (ksma_meshr_proj) into the matrix the
    caller loaded (View x World, as for ksma_mesh_classify). Call it after the sphere test,
    which needs the matrix without the projection. Changes XMTRX. */
SHZ_INLINE void ksma_meshr_xmtrx_apply(const ksma_mesh_view_t *view) SHZ_NOEXCEPT {
    shz_mat4x4_t p;

    ksma_meshr_proj(&p, view);
    shz_xmtrx_apply_reverse_4x4(&p);
}

/** \name Where the senders write
    @{ */
#define KSMA_MESHR_RING   1   /**< \brief The tile accelerator: two queue addresses in turn. */
#define KSMA_MESHR_LINEAR 0   /**< \brief RAM: one record after another. */
/** @} */

/** \brief Plain C: n vertices of the stream through XMTRX, to `*addr` (read and written back).
    ring KSMA_MESHR_RING: the store queues, the address toggled by 32 before each vertex and
    sent with PREF, as ksma_mesh_send_c; `*addr` is the address of the last vertex sent.
    ring KSMA_MESHR_LINEAR: plain RAM; `*addr` is the address of the last record written, so
    the first record goes to *addr + 32. The reference of the SH-4 loop and the software back
    end. n >= 1; the stream on a multiple of 4, the address on 4 (32 for whole lines). */
SHZ_INLINE void ksma_meshr_send_c(const ksma_meshr_blk_t *s, uint32_t n, uintptr_t *addr,
                                  int ring) SHZ_NOEXCEPT {
    const shz_alias_uint32_t *w = (const shz_alias_uint32_t *)&s[0].w[0];
    uintptr_t a = *addr;
    uint32_t i;

    for (i = 0u; i < n; i++) {
        const shz_alias_uint32_t *p = &w[ksma_meshr_pos_at(i)];
        const shz_alias_uint32_t *c = &w[ksma_meshr_attr_at(i)];
        const shz_vec4_t q = shz_xmtrx_transform_vec4(
            shz_vec4_init(ksma_bits_float(p[0]), ksma_bits_float(p[1]),
                          ksma_bits_float(p[2]), ksma_bits_float(p[3])));
        const float inv = shz_invf_fsrra(q.w);
        const uint32_t eol = (p[3] & KSMA_MESHR_EOL_BIT) << KSMA_MESHR_EOL_SHIFT;
        shz_alias_uint32_t *o;

        a = ring ? (a ^ 32u) : (a + 32u);
        o = (shz_alias_uint32_t *)a;
        o[0] = KSMA_MESH_VERTEX | eol;
        o[1] = ksma_float_bits(q.y * inv);
        o[2] = ksma_float_bits(q.z * inv);
        o[3] = ksma_float_bits(inv);
        o[4] = c[0];
        o[5] = c[1];
        o[6] = c[2];
        o[7] = c[3];
        if (ring) {
            KSMA_STRIPS_SQ_FLUSH_(o);
        }
    }
    *addr = a;
}

/* ---- the SH-4 loop ------------------------------------------------------------------------- */

#if KSMA_SH4

/* The loop's pieces, as asm text. Three register sets take turns: fv0 with the command
   register wa, fv4 with wb, fv8 with wc. In a step, S is the set of vertex k - 1 (stored and
   sent, then loaded with vertex k + 2), C the set of vertex k (reciprocal and multiplies) and
   L the set of vertex k + 1 (transformed, its W squared, its command word finished).
   dr12 and dr14 carry vertex k's four other words from the block to the queue.
   NEXT1 and NEXT2 step the queue address to the top of vertex k's record: the ring toggles
   bit 5 and adds 32, RAM adds 64. SEND2 sends the queue a second time, to the second buffer.
   Each line of a step is placed so that a load or store issues beside an FPU, integer or
   branch instruction: 12 cycles a step in the model, one load or store in each. */

#define KSMA_MESHR_NEXT1_RING_ "xor     %[k32], %[sq]\n\t"
#define KSMA_MESHR_NEXT2_RING_ "add     #32, %[sq]\n\t"
#define KSMA_MESHR_NEXT1_RAM_  "add     #64, %[sq]\n\t"
#define KSMA_MESHR_NEXT2_RAM_  ""
#define KSMA_MESHR_SEND2_NONE_ ""
#define KSMA_MESHR_SEND2_TWO_  \
    "add     #32, %[sqb]\n\t"  \
    "pref    @%[sqb]\n\t"

/* Vertex k's four carried words, its command register's raw w (vertex k + 2), and the queue
   stepped to vertex k's record: the part of a step that does not touch S's old values. */
#define KSMA_MESHR_MID_(RWS, L3, RWL, C1, C2, C3, M)    \
    "fsrra   " C3 "\n\t"                                \
    "fmov.d  @%[p]+, dr12\n\t"                          \
    KSMA_MESHR_NEXT1_##M##_                             \
    "fmov.d  @%[p]+, dr14\n\t"                          \
    KSMA_MESHR_NEXT2_##M##_                             \
    "mov.l   @(12, %[p]), " RWS "\n\t"                  \
    "fmul    " L3 ", " L3 "\n\t"                        \
    "fmov.d  dr14, @-%[sq]\n\t"                         \
    "or      %[rv], " RWL "\n\t"                        \
    "fmov.d  dr12, @-%[sq]\n\t"                         \
    "fmul    " C3 ", " C2 "\n\t"

/* The tail of a step: vertex k + 2's position into S, vertex k's X, the branch B with the
   block prefetch in its delay slot. */
#define KSMA_MESHR_TAIL_(SD0, SD2, C1, C3, B)           \
    "fmov.d  @%[p]+, " SD0 "\n\t"                       \
    "fmul    " C3 ", " C1 "\n\t"                        \
    "fmov.d  @%[p]+, " SD2 "\n\t"                       \
    B "\n\t"                                            \
    "pref    @%[rp]\n\t"

/* A whole step. */
#define KSMA_MESHR_STEP_(SD0, SD2, RWS, LV, L3, RWL, C1, C2, C3, M, S2, B)   \
    "ftrv    xmtrx, " LV "\n\t"                         \
    "fmov.d  " SD2 ", @-%[sq]\n\t"                      \
    "add     #32, %[rp]\n\t"                            \
    "fmov.d  " SD0 ", @-%[sq]\n\t"                      \
    "dt      %[n]\n\t"                                  \
    "mov.l   " RWS ", @%[sq]\n\t"                       \
    "shld    %[rs], " RWL "\n\t"                        \
    "pref    @%[sq]\n\t"                                \
    KSMA_MESHR_SEND2_##S2##_                            \
    KSMA_MESHR_MID_(RWS, L3, RWL, C1, C2, C3, M)        \
    KSMA_MESHR_TAIL_(SD0, SD2, C1, C3, B)

/* The first step (k = 0): nothing to store yet. S is fv8, C fv0, L fv4. */
#define KSMA_MESHR_FIRST_(M)                            \
    "ftrv    xmtrx, fv4\n\t"                            \
    "add     #32, %[rp]\n\t"                            \
    "shld    %[rs], %[wb]\n\t"                          \
    KSMA_MESHR_MID_("%[wc]", "fr7", "%[wb]", "fr1", "fr2", "fr3", M)  \
    "fmov.d  @%[p]+, dr8\n\t"                           \
    "fmul    fr3, fr1\n\t"                              \
    "fmov.d  @%[p]+, dr10\n\t"                          \
    "pref    @%[rp]\n\t"

/* The last vertex: set SD's record finished and sent. */
#define KSMA_MESHR_LAST_(SD0, SD2, RWS, S2)             \
    "fmov.d  " SD2 ", @-%[sq]\n\t"                      \
    "fmov.d  " SD0 ", @-%[sq]\n\t"                      \
    "mov.l   " RWS ", @%[sq]\n\t"                       \
    "pref    @%[sq]\n\t"                                \
    KSMA_MESHR_SEND2_##S2##_

/* The whole loop. The head block gives vertices 0 and 1 (into fv0 and fv4, their raw w into
   wa and wb); vertex 0 is transformed and its W squared and command finished; then the first
   step, then n - 1 steps, three to a turn of the loop, and the last vertex from whichever set
   holds it. */
#define KSMA_MESHR_ASM_(M, S2)                                                   \
    KSMA_MESH_FP_ENTER_("%[rs]", "%[rv]")                                        \
    "fschg\n\t"                                                                  \
    "mov.l   @(12, %[p]), %[wa]\n\t"                                             \
    "fmov.d  @%[p]+, dr0\n\t"                                                    \
    "fmov.d  @%[p]+, dr2\n\t"                                                    \
    "mov.l   @(12, %[p]), %[wb]\n\t"                                             \
    "fmov.d  @%[p]+, dr4\n\t"                                                    \
    "mov     #28, %[rs]\n\t"                                                     \
    "fmov.d  @%[p]+, dr6\n\t"                                                    \
    "mov     #-32, %[rv]\n\t"                                                    \
    "ftrv    xmtrx, fv0\n\t"                                                     \
    "shll16  %[rv]\n\t"                                                          \
    "shld    %[rs], %[wa]\n\t"                                                   \
    "shll8   %[rv]\n\t"                                                          \
    "or      %[rv], %[wa]\n\t"                                                   \
    "fmul    fr3, fr3\n\t"                                                       \
    KSMA_MESHR_FIRST_(M)                                                         \
    "tst     %[n], %[n]\n\t"                                                     \
    "bt      4f\n"                                                               \
    "1:\n\t"                                                                     \
    KSMA_MESHR_STEP_("dr0", "dr2", "%[wa]", "fv8", "fr11", "%[wc]",              \
                     "fr5", "fr6", "fr7", M, S2, "bt/s    5f")                   \
    KSMA_MESHR_STEP_("dr4", "dr6", "%[wb]", "fv0", "fr3", "%[wa]",               \
                     "fr9", "fr10", "fr11", M, S2, "bt/s    6f")                 \
    KSMA_MESHR_STEP_("dr8", "dr10", "%[wc]", "fv4", "fr7", "%[wb]",              \
                     "fr1", "fr2", "fr3", M, S2, "bf/s    1b")                   \
    "4:\n\t"                                                                     \
    KSMA_MESHR_LAST_("dr0", "dr2", "%[wa]", S2)                                  \
    "bra     9f\n\t"                                                             \
    "nop\n"                                                                      \
    "5:\n\t"                                                                     \
    KSMA_MESHR_LAST_("dr4", "dr6", "%[wb]", S2)                                  \
    "bra     9f\n\t"                                                             \
    "nop\n"                                                                      \
    "6:\n\t"                                                                     \
    KSMA_MESHR_LAST_("dr8", "dr10", "%[wc]", S2)                                 \
    "9:\n\t"                                                                     \
    KSMA_MESH_FP_LEAVE_

#define KSMA_MESHR_CLOBBERS_                                                     \
    "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7", "fr8", "fr9", "fr10", \
    "fr11", "fr12", "fr13", "fr14", "fr15", "t", "memory"

/** \brief The SH-4 loop, to the tile accelerator's store queues: the words of
    ksma_meshr_send_c(s, n, addr, KSMA_MESHR_RING). `*addr`: KallistiOS's pvr_dr_addr (the
    queue last used), read and written back. `ahead`: the prefetch distance in bytes (32 a
    block). n >= 1; s on a multiple of 8 (32 for one block a line). */
SHZ_INLINE void ksma_meshr_send_ta_sh4(const ksma_meshr_blk_t *s, uint32_t n,
                                       uintptr_t *addr, uint32_t ahead) SHZ_NOEXCEPT {
    uintptr_t p = (uintptr_t)s;
    uintptr_t rp = p + ahead;
    uintptr_t sq = *addr;
    uint32_t left = n - 1u;
    uint32_t k32 = 32u;
    uint32_t rs;
    uint32_t rv;
    uint32_t wa;
    uint32_t wb;
    uint32_t wc;

    __asm__ __volatile__(
        KSMA_MESHR_ASM_(RING, NONE)
        : [p] "+&r" (p), [rp] "+&r" (rp), [sq] "+&r" (sq), [n] "+&r" (left),
          [rs] "=&r" (rs), [rv] "=&r" (rv), [wa] "=&r" (wa), [wb] "=&r" (wb), [wc] "=&r" (wc)
        : [k32] "r" (k32)
        : KSMA_MESHR_CLOBBERS_);
    *addr = sq;
}

/** \brief The SH-4 loop, to RAM through the store queues: the words of
    ksma_meshr_send_c(s, n, addr, KSMA_MESHR_LINEAR) at the queue address. `*addr`: the queue
    address (0xe0000000 + the RAM address's low 26 bits, with QACR0 and QACR1 naming the RAM's
    area) of the last record written; the first goes 32 bytes after it. Read and written
    back. n >= 1. */
SHZ_INLINE void ksma_meshr_send_ram_sh4(const ksma_meshr_blk_t *s, uint32_t n,
                                        uintptr_t *addr, uint32_t ahead) SHZ_NOEXCEPT {
    uintptr_t p = (uintptr_t)s;
    uintptr_t rp = p + ahead;
    uintptr_t sq = *addr;
    uint32_t left = n - 1u;
    uint32_t rs;
    uint32_t rv;
    uint32_t wa;
    uint32_t wb;
    uint32_t wc;

    __asm__ __volatile__(
        KSMA_MESHR_ASM_(RAM, NONE)
        : [p] "+&r" (p), [rp] "+&r" (rp), [sq] "+&r" (sq), [n] "+&r" (left),
          [rs] "=&r" (rs), [rv] "=&r" (rv), [wa] "=&r" (wa), [wb] "=&r" (wb), [wc] "=&r" (wc)
        :
        : KSMA_MESHR_CLOBBERS_);
    *addr = sq;
}

/** \brief The SH-4 loop to two RAM buffers: each vertex transformed once, written into a queue
    once and sent twice, to *addr + 32 k and to *addr_b + 32 k. Both addresses as for
    ksma_meshr_send_ram_sh4, read and written back, with the same bit 5. n >= 1. */
SHZ_INLINE void ksma_meshr_send_ram2_sh4(const ksma_meshr_blk_t *s, uint32_t n,
                                         uintptr_t *addr, uintptr_t *addr_b,
                                         uint32_t ahead) SHZ_NOEXCEPT {
    uintptr_t p = (uintptr_t)s;
    uintptr_t rp = p + ahead;
    uintptr_t sq = *addr;
    uintptr_t sqb = *addr_b;
    uint32_t left = n - 1u;
    uint32_t rs;
    uint32_t rv;
    uint32_t wa;
    uint32_t wb;
    uint32_t wc;

    __asm__ __volatile__(
        KSMA_MESHR_ASM_(RAM, TWO)
        : [p] "+&r" (p), [rp] "+&r" (rp), [sq] "+&r" (sq), [sqb] "+&r" (sqb),
          [n] "+&r" (left), [rs] "=&r" (rs), [rv] "=&r" (rv), [wa] "=&r" (wa),
          [wb] "=&r" (wb), [wc] "=&r" (wc)
        :
        : KSMA_MESHR_CLOBBERS_);
    *addr = sq;
    *addr_b = sqb;
}

#undef KSMA_MESHR_CLOBBERS_

#endif /* KSMA_SH4 */

/* ---- the calls ----------------------------------------------------------------------------- */

/** \brief Sends n vertices of the stream to the tile accelerator, through XMTRX (folded with
    ksma_meshr_xmtrx_apply). Inside a direct list, after the polygon header; `sq` is the
    store-queue address (pvr_dr_addr's value), read and written back. Only for a mesh
    ksma_mesh_classify called KSMA_MESH_FAST under the matrix before the fold. n 0 sends
    nothing. */
/* kosmos:node
   id: ksma.meshr.send_ta
   title: Send static stream to TA
   call: ksma_meshr_send_ta
   stage: frame
   arg: s runtime
   arg: n runtime
   arg: sq runtime
   see: README.md
*/
SHZ_INLINE void ksma_meshr_send_ta(const ksma_meshr_blk_t *s, uint32_t n,
                                   uint32_t *sq) SHZ_NOEXCEPT {
    uintptr_t a = *sq;

    KSMA_ASSERT_ALIGNED(s, 32);
    KSMA_ASSERT_ALIGNED(a, 32);
    if (n == 0u) {
        return;
    }
#if KSMA_SH4
    ksma_meshr_send_ta_sh4(s, n, &a, KSMA_MESHR_PREF_AHEAD * KSMA_MESHR_BLK_BYTES);
#else
    ksma_meshr_send_c(s, n, &a, KSMA_MESHR_RING);
#endif
    *sq = (uint32_t)a;
}

/** \brief Writes n vertices of the stream as 32-byte records into RAM, through XMTRX (folded).
    `sq`: from ksma_meshr_ram_begin or the last send, read and written back (on the SH-4 a
    store-queue address, elsewhere the RAM address itself; either way the last record written).
    n 0 writes nothing. */
SHZ_INLINE void ksma_meshr_send_ram(const ksma_meshr_blk_t *s, uint32_t n,
                                    uintptr_t *sq) SHZ_NOEXCEPT {
    uintptr_t a = *sq;

    KSMA_ASSERT_ALIGNED(s, 32);
    KSMA_ASSERT_ALIGNED(a, 32);
    if (n == 0u) {
        return;
    }
#if KSMA_SH4
    ksma_meshr_send_ram_sh4(s, n, &a, KSMA_MESHR_PREF_AHEAD * KSMA_MESHR_BLK_BYTES);
#else
    ksma_meshr_send_c(s, n, &a, KSMA_MESHR_LINEAR);
#endif
    *sq = a;
}

/** \brief ksma_meshr_send_ram to two buffers at once (two screen bands): every vertex is
    transformed once and written to both. When the two addresses differ in bit 5 the stream is
    sent twice, once to each (the same words, twice the work). n 0 writes nothing. */
SHZ_INLINE void ksma_meshr_send_ram2(const ksma_meshr_blk_t *s, uint32_t n, uintptr_t *sqa,
                                     uintptr_t *sqb) SHZ_NOEXCEPT {
    uintptr_t a = *sqa;
    uintptr_t b = *sqb;

    KSMA_ASSERT_ALIGNED(s, 32);
    KSMA_ASSERT_ALIGNED(a, 32);
    KSMA_ASSERT_ALIGNED(b, 32);
    if (n == 0u) {
        return;
    }
#if KSMA_SH4
    if (((a ^ b) & 32u) == 0u) {
        ksma_meshr_send_ram2_sh4(s, n, &a, &b, KSMA_MESHR_PREF_AHEAD * KSMA_MESHR_BLK_BYTES);
    } else {
        ksma_meshr_send_ram_sh4(s, n, &a, KSMA_MESHR_PREF_AHEAD * KSMA_MESHR_BLK_BYTES);
        ksma_meshr_send_ram_sh4(s, n, &b, KSMA_MESHR_PREF_AHEAD * KSMA_MESHR_BLK_BYTES);
    }
#else
    ksma_meshr_send_c(s, n, &a, KSMA_MESHR_LINEAR);
    ksma_meshr_send_c(s, n, &b, KSMA_MESHR_LINEAR);
#endif
    *sqa = a;
    *sqb = b;
}

#ifdef _arch_dreamcast
/** \brief The queue address of a RAM address, as the senders take it: the last record
    "written" before `dst`, so the first send writes at dst. dst on a multiple of 32, in the
    RAM area the queues are pointed at (ksma_meshr_ram_begin). */
SHZ_FORCE_INLINE uintptr_t ksma_meshr_ram_addr(const void *dst) SHZ_NOEXCEPT {
    return (MEM_AREA_SQ_BASE | ((uintptr_t)dst & 0x03ffffe0u)) - 32u;
}

/** \brief Takes KallistiOS's store-queue lock and points both queues at the RAM area of `dst`
    (sq_lock); returns the address ksma_meshr_send_ram takes to write from dst on. Another
    buffer in the same 64 MB area gets its address from ksma_meshr_ram_addr. Pair with
    ksma_meshr_ram_end. No KallistiOS store-queue user (pvr_prim in a direct list,
    sq_cpy) may run between the two. */
SHZ_INLINE uintptr_t ksma_meshr_ram_begin(void *dst) SHZ_NOEXCEPT {
    KSMA_ASSERT_ALIGNED(dst, 32);
    (void)sq_lock(dst);
    return ksma_meshr_ram_addr(dst);
}

/** \brief Waits until both queues have finished writing, then gives the lock back (sq_wait,
    sq_unlock). The records are then in RAM for a DMA. */
SHZ_INLINE void ksma_meshr_ram_end(void) SHZ_NOEXCEPT {
    sq_wait();
    sq_unlock();
}
#endif /* _arch_dreamcast */

#ifdef __cplusplus
}
#endif

#endif /* KSMA_MESH_RAM_H */
