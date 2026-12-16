/* KOSMOS Maths: a mesh sent to the tile accelerator in one pass when it needs no clipping

   ksma_mesh.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM
*/

/** \file    ksma_mesh.h
    \brief   A mesh baked once at load time into 32-byte vertex records and a strip list, with a
             bounding sphere and a pointer to a polygon header, ready for a fast send path that
             needs no clipping and for the clipping path the library already has.

    This part of the header holds the types, the bake, ksma_mesh_adopt (an indexed mesh over
    the caller's own arrays, without a copy), the sphere test (ksma_mesh_classify),
    which picks a mesh's path from its bounding sphere: culled, the fast path, or the clipping
    path, the fast path's send loops in plain C (ksma_mesh_send_c) and on the SH-4
    (ksma_mesh_send_strips_sh4, ksma_mesh_send_indexed_sh4), ksma_mesh_send, which picks the
    loop, and ksma_mesh_draw, the one call that draws a mesh: sphere test, budget check,
    header, then the fast path or the clipping path.

    The vertex sent, for each record, with p the record's position through XMTRX:
        word 0  the command: the record's own (strip-ordered form), or KSMA_MESH_VERTEX and
                KSMA_MESH_VERTEX_EOL on each strip's last (indexed form)
        x = fma(inv, p.x sx, cx)   the product p.x sx rounded, then one fused multiply-add
        y = fma(p.y sy, -inv, cy)  the product p.y sy rounded, then one fused multiply-add
        z = inv zs
        u, v, argb as the record holds them, then the view's oargb
    inv is FSRRA(p.z p.z) in the default build and the correctly rounded 1 / p.z in the
    KSMA_MESH_RECIP_FDIV build.

    Bit-identical: in the FSRRA build the words are those ksma_project_vertices_c and
    ksma_strips_walk_c (no culling, no clip codes) send for the same mesh, bit for bit, in the
    same order, in both forms, when the caller's rounding mode (FPSCR.RM) is 0, round to
    nearest, as KallistiOS starts. The SH-4 loops always round to nearest and give the
    caller's FPSCR back; the clipping path and the C loops round as the caller set. The FDIV
    build: each screen x and y within
    2^-23 (1 + 2^-22) |p.x sx inv| + 2^-24 |x| of cx + p.x sx / p.z worked out exactly (the
    same for y); depth within 2^-23 (1 + 2^-22) |zs inv|.

    The vertex record (ksma_mesh_vtx_t), 32 bytes, aligned to 32 by its type:
        floats 0..2   x, y, z in model space
        words  3..4   u, v, carried as they are
        word   5      argb
        word   6      the tile accelerator's command: KSMA_MESH_VERTEX, or
                      KSMA_MESH_VERTEX_EOL on the last vertex of a strip
        word   7      spare, written 0
    It is the source layout ksma_project_vertices reads at a stride of 32 (x y z, then words 3
    and 4 carried, word 5 copied out), so the clipping path reads the same array and the mesh
    needs no second copy.
    In the KSMA_MESH_INDEXED form, the send loops and the clipping path read only words 0 to 5
    of a record and never read or write words 6 and 7, so a caller that adopts its own records
    (ksma_mesh_adopt) may keep data of its own there. The KSMA_MESH_STRIPS form reads word 6 as
    each vertex's command.

    The strip list: strips one after another, each a 16-bit count n (3 or more), then n 16-bit
    record indices: the index list ksma_strips walks.

    Winding. A strip is sent in the order it is stored. The tile accelerator reads triangle 0
    as (v0, v1, v2) and swaps the first two corners of each odd triangle before it draws it:
    triangle 1 is (v2, v1, v3), triangle 2 is (v2, v3, v4), triangle 3 is (v4, v3, v5), and so
    on. A strip of consistently wound triangles therefore keeps one winding all along. A header
    whose culling is PVR_CULLING_CW makes the chip drop the triangles that run clockwise in the
    picture and keep the counter-clockwise ones, with x to the right and y up as the viewer
    sees it. The y word in the vertex sent to the chip is measured down the screen
    (cy - y sy / z), but the rule is about the picture, not about those words. So a strip must
    be stored so that its even triangles, in the order sent, run counter-clockwise in the
    picture when they face the eye. Example, five vertices on the screen
    v0 (0,0), v1 (1,0), v2 (0,1), v3 (1,1), v4 (0,2): triangle 0 (v0 v1 v2), triangle 1 (v2 v1
    v3, swapped) and triangle 2 (v2 v3 v4) all run counter-clockwise, so all three face the eye
    and are kept; the same strip stored in the opposite vertex order (v4 v3 v2 v1 v0) runs
    clockwise in every triangle, and all of them are dropped. The same holds for the indexed
    form: its strip list is the order sent. The facing test of the CPU cull
    (ksma_mesh_set_clip) is the same rule in view space (x right, y up, z away): a triangle
    (a, b, c) faces the eye when a . (b x c) > 0, with each odd triangle taken swapped, as the
    chip takes it. The clipping path keeps every triangle's winding even when it drops a
    triangle in the middle of a strip: a triangle that would start a run on an odd place is sent
    on its own, swapped. The matrix must not mirror the mesh, or every facing reverses.

    RECOMMENDED PATH for objects that move: props (crates, barrels, pickups) and characters,
    and for the objects of a world, all through the same send. Bake every mesh once at load
    time, then each frame, for each object:
      1. Test the object's bounding sphere against the view first (ksma_planes6 does a batch)
         and do no setup for an object that is out of view.
      2. Load XMTRX with View x World for that object (one matrix load), then
         ksma_mesh_classify: culled, the fast path, or the clipping path.
      3. Send a polygon header once for each material, not once for each object that shares it.
      4. Fast path: ksma_mesh_send. It is the scheduled SH-4 loop; do not write a send loop of
         your own and do not run the vertices through a second pass in RAM.
    Lit objects: write the lit colours straight into the records with ksma_light2_pass
    (ksma_light2_pass.h), load XMTRX again (the pass uses it), then ksma_mesh_send. This needs
    no copy of the mesh. The records are rewritten before each send, so objects that share a
    mesh must be sent one at a time and the send must finish before the next object's light
    pass. ksma_mesh_send sends the records' colour words as they are, so a lit object needs
    its pass first.
    Skinned characters: bake one mesh for each bone's own triangles and send it with that
    bone's matrix. Triangles that join two bones go in a separate mesh whose vertices are
    skinned each frame, ksma_seam_pair for the vertices on two bones, and then sent with the
    figure's matrix (ksma_seam.h, ksma_seam_pair.h).
    Distant characters: use a lower detail mesh, light only the nearest few and give the rest
    a single flat colour, and leave out held items once the character is a few pixels tall.

    Two forms, chosen per mesh when it is baked:
    - KSMA_MESH_STRIPS (the default): the records in the order they are sent, a vertex shared
      by two strips stored twice, each record's command word set. The fast path reads the
      records straight through, one loop for the whole mesh, with no loop per strip and no
      branch at a strip's end. Its strip list counts the records in order (0, 1, 2 ...), for
      the clipping path. Choose it when speed matters more than RAM: it is the faster form.
    - KSMA_MESH_INDEXED: each vertex once, plus the source's strip list. The fast path walks
      the strips and reads each vertex by its index, ending each strip with the end-of-strip
      command, so a shared vertex is read and transformed once per strip that uses it. The
      command word of a record is not read. Choose it when RAM is short: less memory, slower.
    Both forms send the same words to the tile accelerator for the same mesh.

    The bounding sphere holds every vertex of the mesh: the centre is the middle of the box
    round the vertices, and the radius is the largest distance to it, grown by a relative
    2^-16 and by 2^-20 of the mesh's size, so the rounding of the centre and of the distances
    can never leave a vertex outside.

    Order: ksma_mesh_bake_size (how many records and strip entries the bake writes), then
    ksma_mesh_bake into arrays of those sizes, once at load time. The baked mesh points at
    those arrays, so they must outlive it.

    Alignment: the records on a multiple of 32 (their type sees to it); the strip lists on a
    multiple of 2; the header on a multiple of 4 (it is read a word at a time).

    Bit-identical: the header is sent as its words are; nothing is rounded but the sphere.

    Version: v0.11
    The effect: nothing on screen by itself. The mesh layout the fast send path reads.
    Use it for: world geometry and unskinned models stored as triangle strips, drawn with one
      matrix each.
*/

#ifndef KSMA_MESH_H
#define KSMA_MESH_H

#include <assert.h>
#include <float.h>
#include <stddef.h>

#include "ksma_cdefs.h"
#include "ksma_project.h"  /* ksma_project_vertices: the clipping path's projection */
#include "ksma_xform.h"    /* ksma_clip_t: the view volume by its slopes */
#include "ksma_strips.h"   /* ksma_strips_vtx_t, the vertex as sent; ksma_vertex_fmaf */

#ifdef __cplusplus
extern "C" {
#endif

/** \name Mesh forms
    @{ */
#define KSMA_MESH_STRIPS  0u   /**< \brief Records in send order, shared vertices repeated. */
#define KSMA_MESH_INDEXED 1u   /**< \brief Each vertex once, read through the strip list. */
/** @} */

/** \name Tile accelerator commands in a record's word 6
    @{ */
#define KSMA_MESH_VERTEX     0xe0000000u   /**< \brief PVR_CMD_VERTEX: a vertex of a strip. */
#define KSMA_MESH_VERTEX_EOL 0xf0000000u   /**< \brief PVR_CMD_VERTEX_EOL: a strip's last. */
/** @} */

#define KSMA_MESH_STRIP_MIN   3u        /**< \brief The fewest vertices a strip may hold. */
#define KSMA_MESH_INDEX_MAX   65535u    /**< \brief The most records a 16-bit index reaches. */
#define KSMA_MESH_HDR_WORDS   8u        /**< \brief A polygon header: 32 bytes. */
#define KSMA_MESH_RADIUS_GROW 0x1.0001p+0f  /**< \brief 1 + 2^-16. */
#define KSMA_MESH_RADIUS_SIZE 0x1p-20f      /**< \brief 2^-20 of the mesh's size. */

/** \brief One vertex: position in model space, texture coordinates, colour and the command the
    tile accelerator gets for it. 32 bytes, aligned to 32 by its type. */
typedef struct ksma_mesh_vtx {
    float x;
    float y;
    float z;
    float u;
    float v;
    uint32_t argb;
    uint32_t cmd;
    uint32_t spare;
} __attribute__((aligned(32))) ksma_mesh_vtx_t;

typedef char ksma_mesh_chk_vtx_size_[sizeof(ksma_mesh_vtx_t) == 32u ? 1 : -1];
typedef char ksma_mesh_chk_vtx_align_[__alignof__(ksma_mesh_vtx_t) == 32u ? 1 : -1];
typedef char ksma_mesh_chk_vtx_u_[offsetof(ksma_mesh_vtx_t, u) == 12u ? 1 : -1];
typedef char ksma_mesh_chk_vtx_argb_[offsetof(ksma_mesh_vtx_t, argb) == 20u ? 1 : -1];
typedef char ksma_mesh_chk_vtx_cmd_[offsetof(ksma_mesh_vtx_t, cmd) == 24u ? 1 : -1];

/** \brief The bit of ksma_mesh_t::flags that makes the clipping path drop the triangles that
    face away on the CPU, so they are not sent. Set by ksma_mesh_set_clip. */
#define KSMA_MESH_FLAG_CPU_CULL 1u

/** \brief A compiled polygon header (KallistiOS's pvr_poly_hdr_t, or any 32 bytes the tile
    accelerator takes as one), aligned to 32. A header a mesh points at needs 4-byte alignment
    at least (it is read a word at a time), and 32 is fine. */
typedef struct ksma_mesh_hdr {
    uint32_t w[KSMA_MESH_HDR_WORDS];
} __attribute__((aligned(32))) ksma_mesh_hdr_t;

/** \brief A baked mesh. Filled by ksma_mesh_bake or ksma_mesh_adopt; the caller reads it, never
    writes it. */
typedef struct ksma_mesh {
    /** \brief The header sent before the mesh's first vertex, on the fast path, and on the
        clipping path unless hdr_clip is set. Shared, not copied: see ksma_mesh_bake. */
    const uint32_t *hdr;
    /** \brief The header the clipping path sends (eight words), or NULL for hdr
        (ksma_mesh_set_clip). */
    const uint32_t *hdr_clip;
    uint32_t flags;               /**< \brief KSMA_MESH_FLAG_ bits (ksma_mesh_set_clip). */
    const ksma_mesh_vtx_t *vtx;   /**< \brief The records. */
    const uint16_t *strips;       /**< \brief The strip list, indices into vtx. */
    uint32_t vtx_count;           /**< \brief Records in vtx. */
    uint32_t strips_len;          /**< \brief 16-bit entries in the strip list. */
    uint32_t send_count;          /**< \brief Vertices one draw sends: the strips' counts summed. */
    uint32_t strip_count;         /**< \brief Strips in the list. */
    uint32_t form;                /**< \brief KSMA_MESH_STRIPS or KSMA_MESH_INDEXED. */
    float centre[3];              /**< \brief The bounding sphere's centre, model space. */
    float radius;                 /**< \brief The bounding sphere's radius. */
} ksma_mesh_t;

/** \brief What a camera gives every mesh it draws: the projection (screen x = cx + x sx / z,
    screen y = cy - y sy / z, depth word = zs / z), the offset colour of every vertex, and the
    view volume by its slopes, near and far. The caller fills the first seven fields and scale
    once per camera, then calls ksma_mesh_view_set, which fills the four plane factors.
    sx and sy must be equal (square pixels): the clipping path projects with one focal length,
    ksma_project's, and ksma_mesh_view_set asserts it. */
typedef struct ksma_mesh_view {
    float sx;
    float sy;
    float cx;
    float cy;
    float zs;
    uint32_t oargb;
    ksma_clip_t clip;
    float side_nx;    /**< \brief 1 / sqrt(1 + kx kx): turns x - kx z into a distance. */
    float side_ny;    /**< \brief 1 / sqrt(1 + ky ky). */
    float guard_nx;   /**< \brief 1 / sqrt(1 + gkx gkx). */
    float guard_ny;   /**< \brief 1 / sqrt(1 + gky gky). */
    /** \brief The caller's: how much the matrix in XMTRX stretches a distance at most, at
        every ksma_mesh_draw under this view, for its sphere test. It must never be below the
        true stretch of the whole matrix (camera times the mesh's own model matrix): a value
        too small shrinks the sphere, and a mesh that crosses the near plane or the guard band
        can then take the fast path, or a mesh in view can be culled. 1 when every matrix is a
        turn and a move only (the rounding of a rotation stays inside KSMA_MESH_MARGIN). A mesh
        with a scaled model matrix needs a view whose scale is at least that scale, or 0. 0
        bounds it from XMTRX at each draw: safe for any matrix, but up to sqrt(3) too large,
        so more meshes take the clipping path. */
    float scale;
} ksma_mesh_view_t;

/** \brief The mesh to bake: each vertex once (its cmd and spare words are not read) and the
    strip list over it, in the layout above. */
typedef struct ksma_mesh_src {
    const ksma_mesh_vtx_t *vtx;
    uint32_t vtx_count;
    const uint16_t *strips;
    uint32_t strips_len;
} ksma_mesh_src_t;

/** \brief What ksma_mesh_validate returns: 0 for a source that ksma_mesh_bake and
    ksma_mesh_adopt accept, or the first fault found. */
enum {
    KSMA_MESH_VALID = 0,         /**< \brief No fault. */
    KSMA_MESH_ERR_NULL,          /**< \brief The records or the strip list is NULL. */
    KSMA_MESH_ERR_ALIGN,         /**< \brief The records are not on a multiple of 32, or the
                                      strip list not on a multiple of 2. */
    KSMA_MESH_ERR_VTX_COUNT,     /**< \brief No records, or more than a 16-bit index reaches
                                      (KSMA_MESH_INDEX_MAX + 1). */
    KSMA_MESH_ERR_LIST_EMPTY,    /**< \brief The strip list has no entries. */
    KSMA_MESH_ERR_STRIP_SHORT,   /**< \brief A strip has fewer than KSMA_MESH_STRIP_MIN
                                      vertices. */
    KSMA_MESH_ERR_STRIP_END,     /**< \brief A strip runs past the end of the list. */
    KSMA_MESH_ERR_INDEX          /**< \brief An index is not below the record count. */
};

/** \brief Checks the source and walks its strip list. Returns KSMA_MESH_VALID when the records
    and the list are on their alignments, the record count is 1 to KSMA_MESH_INDEX_MAX + 1, every
    strip has at least KSMA_MESH_STRIP_MIN vertices, ends inside the list, and indexes records
    below vtx_count, and the list ends exactly at strips_len; then *send gets the vertices sent
    and *strips the strip count. Otherwise the first fault, *send and *strips then undefined. */
SHZ_INLINE int ksma_mesh_check_(const ksma_mesh_src_t *src, uint32_t *send,
                                uint32_t *strips) SHZ_NOEXCEPT {
    uint32_t at = 0u;

    *send = 0u;
    *strips = 0u;
    if (!src->strips || !src->vtx) {
        return KSMA_MESH_ERR_NULL;
    }
    if (!KSMA_IS_ALIGNED(src->vtx, 32) || !KSMA_IS_ALIGNED(src->strips, 2)) {
        return KSMA_MESH_ERR_ALIGN;
    }
    if (src->vtx_count == 0u || src->vtx_count > KSMA_MESH_INDEX_MAX + 1u) {
        return KSMA_MESH_ERR_VTX_COUNT;
    }
    if (src->strips_len == 0u) {
        return KSMA_MESH_ERR_LIST_EMPTY;
    }
    while (at < src->strips_len) {
        const uint32_t n = src->strips[at];
        uint32_t k;

        if (n < KSMA_MESH_STRIP_MIN) {
            return KSMA_MESH_ERR_STRIP_SHORT;
        }
        if (n > src->strips_len - at - 1u) {
            return KSMA_MESH_ERR_STRIP_END;
        }
        for (k = 1u; k <= n; k++) {
            if (src->strips[at + k] >= src->vtx_count) {
                return KSMA_MESH_ERR_INDEX;
            }
        }
        *send += n;
        *strips += 1u;
        at += n + 1u;
    }
    return KSMA_MESH_VALID;
}

/** \brief 1 when ksma_mesh_check_ finds the source valid; *send and *strips as there. */
SHZ_INLINE int ksma_mesh_walk_(const ksma_mesh_src_t *src, uint32_t *send,
                               uint32_t *strips) SHZ_NOEXCEPT {
    return ksma_mesh_check_(src, send, strips) == KSMA_MESH_VALID;
}

/** \brief Checks records and a strip list before a mesh is built from them, the checks of
    ksma_mesh_bake and ksma_mesh_adopt on their source (the header, the capacities and the
    sphere are checked by those calls). `vtx`: vtx_count records on a multiple of 32; `strips`:
    strips_len 16-bit entries on a multiple of 2, each strip a count of at least
    KSMA_MESH_STRIP_MIN then that many indices below vtx_count. Returns 0 (KSMA_MESH_VALID) for a
    good source, or a KSMA_MESH_ERR_ code naming the first fault. Load time: one walk of the
    list, reading no record. */
SHZ_INLINE int ksma_mesh_validate(const ksma_mesh_vtx_t *vtx, uint32_t vtx_count,
                                  const uint16_t *strips, uint32_t strips_len) SHZ_NOEXCEPT {
    ksma_mesh_src_t src;
    uint32_t send;
    uint32_t strip_n;

    src.vtx = vtx;
    src.vtx_count = vtx_count;
    src.strips = strips;
    src.strips_len = strips_len;
    return ksma_mesh_check_(&src, &send, &strip_n);
}

/** \brief How many records and 16-bit strip entries ksma_mesh_bake writes for `src` in `form`.
    Returns 1 and sets both when the source is a valid strip mesh that the form can hold (for
    KSMA_MESH_STRIPS, no more than KSMA_MESH_INDEX_MAX vertices sent); 0 otherwise. */
SHZ_INLINE int ksma_mesh_bake_size(const ksma_mesh_src_t *src, uint32_t form, uint32_t *vtx_n,
                                   uint32_t *strips_n) SHZ_NOEXCEPT {
    uint32_t send;
    uint32_t strips;

    if (!ksma_mesh_walk_(src, &send, &strips)) {
        return 0;
    }
    if (form == KSMA_MESH_STRIPS) {
        if (send > KSMA_MESH_INDEX_MAX) {
            return 0;
        }
        *vtx_n = send;
    } else if (form == KSMA_MESH_INDEXED) {
        *vtx_n = src->vtx_count;
    } else {
        return 0;
    }
    *strips_n = src->strips_len;
    return 1;
}

/** \brief Copies one record's position, texture coordinates and colour, and sets its command. */
SHZ_FORCE_INLINE void ksma_mesh_copy_vtx_(ksma_mesh_vtx_t *SHZ_RESTRICT dst,
                                          const ksma_mesh_vtx_t *SHZ_RESTRICT src,
                                          uint32_t cmd) SHZ_NOEXCEPT {
    dst->x = src->x;
    dst->y = src->y;
    dst->z = src->z;
    dst->u = src->u;
    dst->v = src->v;
    dst->argb = src->argb;
    dst->cmd = cmd;
    dst->spare = 0u;
}

/** \brief The strip form: each strip's vertices in send order, the last with the end-of-strip
    command, and a strip list that counts the records in order. */
SHZ_INLINE void ksma_mesh_bake_strips_(ksma_mesh_vtx_t *SHZ_RESTRICT vtx,
                                       uint16_t *SHZ_RESTRICT strips,
                                       const ksma_mesh_src_t *src) SHZ_NOEXCEPT {
    uint32_t at = 0u;
    uint32_t out = 0u;

    while (at < src->strips_len) {
        const uint32_t n = src->strips[at];
        uint32_t k;

        strips[at] = (uint16_t)n;
        for (k = 1u; k <= n; k++) {
            const uint32_t cmd = k == n ? KSMA_MESH_VERTEX_EOL : KSMA_MESH_VERTEX;

            ksma_mesh_copy_vtx_(&vtx[out], &src->vtx[src->strips[at + k]], cmd);
            strips[at + k] = (uint16_t)out;
            out++;
        }
        at += n + 1u;
    }
}

/** \brief The indexed form: each vertex once, and the source's strip list as it is. */
SHZ_INLINE void ksma_mesh_bake_indexed_(ksma_mesh_vtx_t *SHZ_RESTRICT vtx,
                                        uint16_t *SHZ_RESTRICT strips,
                                        const ksma_mesh_src_t *src) SHZ_NOEXCEPT {
    uint32_t i;

    for (i = 0u; i < src->vtx_count; i++) {
        ksma_mesh_copy_vtx_(&vtx[i], &src->vtx[i], KSMA_MESH_VERTEX);
    }
    shz_memcpy2(strips, src->strips, src->strips_len * sizeof(uint16_t));
}

/** \brief The bounding sphere of the records: the middle of their box, and the largest
    distance to it, grown as the file comment says. */
SHZ_INLINE void ksma_mesh_sphere_(ksma_mesh_t *mesh) SHZ_NOEXCEPT {
    const ksma_mesh_vtx_t *v = mesh->vtx;
    float lo[3] = { v[0].x, v[0].y, v[0].z };
    float hi[3] = { v[0].x, v[0].y, v[0].z };
    float far2 = 0.0f;
    float size;
    uint32_t i;
    uint32_t k;

    for (i = 1u; i < mesh->vtx_count; i++) {
        const float p[3] = { v[i].x, v[i].y, v[i].z };

        for (k = 0u; k < 3u; k++) {
            lo[k] = shz_fminf(lo[k], p[k]);
            hi[k] = shz_fmaxf(hi[k], p[k]);
        }
    }
    for (k = 0u; k < 3u; k++) {
        mesh->centre[k] = (lo[k] + hi[k]) * 0.5f;
    }
    for (i = 0u; i < mesh->vtx_count; i++) {
        const float dx = v[i].x - mesh->centre[0];
        const float dy = v[i].y - mesh->centre[1];
        const float dz = v[i].z - mesh->centre[2];

        far2 = shz_fmaxf(far2, shz_mag_sqr3f(dx, dy, dz));
    }
    size = shz_fmaxf(shz_fmaxf(shz_fabsf(lo[0]), shz_fabsf(hi[0])),
                     shz_fmaxf(shz_fabsf(lo[1]), shz_fabsf(hi[1])));
    size = shz_fmaxf(size, shz_fmaxf(shz_fabsf(lo[2]), shz_fabsf(hi[2])));
    mesh->radius = (shz_sqrtf(far2) + size * KSMA_MESH_RADIUS_SIZE) * KSMA_MESH_RADIUS_GROW;
}

/** \brief Bakes `src` into `vtx` (vtx_cap records, on a multiple of 32 by their type) and
    `strips` (strips_cap entries, on a multiple of 2) in `form`, and fills `mesh` to point at
    them, with the bounding sphere and the 32-byte polygon header `hdr`, which the mesh points
    at and does not copy (see "The header" below).
    The capacities must be at least what ksma_mesh_bake_size gives. Returns 1 when baked; 0
    when the source is not a valid strip mesh for the form, a capacity is too small, a
    pointer is NULL or `hdr` is not on a multiple of 4, and then nothing is written. The
    source is checked as ksma_mesh_validate does, so its records must be on a multiple of 32
    and its strip list on a multiple of 2.
    Load time only: it walks the list twice. */
SHZ_INLINE int ksma_mesh_bake(ksma_mesh_t *SHZ_RESTRICT mesh, ksma_mesh_vtx_t *SHZ_RESTRICT vtx,
                              uint32_t vtx_cap, uint16_t *SHZ_RESTRICT strips,
                              uint32_t strips_cap, const ksma_mesh_src_t *src, uint32_t form,
                              const void *hdr) SHZ_NOEXCEPT {
    uint32_t vtx_n;
    uint32_t strips_n;

    if (!mesh || !vtx || !strips || !src || !hdr || !KSMA_IS_ALIGNED(hdr, 4)
        || !ksma_mesh_bake_size(src, form, &vtx_n, &strips_n)
        || vtx_n > vtx_cap || strips_n > strips_cap) {
        return 0;
    }
    KSMA_ASSERT_ALIGNED(vtx, 32);
    KSMA_ASSERT_ALIGNED(strips, 2);
    if (form == KSMA_MESH_STRIPS) {
        ksma_mesh_bake_strips_(vtx, strips, src);
    } else {
        ksma_mesh_bake_indexed_(vtx, strips, src);
    }
    mesh->hdr = (const uint32_t *)hdr;
    mesh->hdr_clip = NULL;
    mesh->flags = 0u;
    mesh->vtx = vtx;
    mesh->strips = strips;
    mesh->vtx_count = vtx_n;
    mesh->strips_len = strips_n;
    (void)ksma_mesh_walk_(src, &mesh->send_count, &mesh->strip_count);
    mesh->form = form;
    ksma_mesh_sphere_(mesh);
    return 1;
}

/** \brief A float's exponent bits: all set is inf or NaN. */
#define KSMA_MESH_EXP_MASK 0x7f800000u

/** \brief 1 when a bounding sphere given as {cx, cy, cz, r} is usable: every value finite and
    the radius not negative. The test reads the bits, so -ffast-math cannot drop it. */
SHZ_INLINE int ksma_mesh_sphere_ok_(const float *sphere) SHZ_NOEXCEPT {
    const shz_alias_uint32_t *bits = (const shz_alias_uint32_t *)sphere;
    uint32_t k;

    for (k = 0u; k < 4u; k++) {
        if ((bits[k] & KSMA_MESH_EXP_MASK) == KSMA_MESH_EXP_MASK) {
            return 0;
        }
    }
    return sphere[3] >= 0.0f;
}

/** \brief Makes `mesh` an indexed mesh over the caller's own records and strip list, without
    copying them: the indexed form of ksma_mesh_bake, for a caller that already holds its
    vertices in the record layout.

    `vtx`: vtx_count records (1 to KSMA_MESH_INDEX_MAX + 1), on a multiple of 32. Words 0 to 5
    must hold x y z, u v and argb. Words 6 and 7 are the caller's: the indexed send and the
    clipping path never read or write them (see the record layout above). `strips`: the strip
    list (strips_len entries, on a multiple of 2), each strip at least KSMA_MESH_STRIP_MIN long
    and every index below vtx_count, as ksma_mesh_bake checks. `hdr`: the 32-byte polygon
    header, pointed at and not copied (see "The header" below). `sphere`: NULL to work out the
    bounding sphere from the records as ksma_mesh_bake does, or {cx, cy, cz, r} in model space,
    taken as given; it must hold every record, grown as the file comment says, or the sphere
    test can send a mesh that crosses the near plane down the fast path.

    The mesh points at the caller's arrays: they must outlive the mesh and must not be moved,
    and their words 0 to 5 and the strip list must not change while the mesh is drawn (change
    them, then adopt again). Returns 1 when done; 0, with nothing written to `mesh`, when a
    pointer is NULL or misaligned, a count is out of range, the strip list is not valid, or
    `sphere` is not finite or has a negative radius. Load time: one walk of the strip list,
    and with `sphere` NULL two passes over the records. */
SHZ_INLINE int ksma_mesh_adopt(ksma_mesh_t *SHZ_RESTRICT mesh, const ksma_mesh_vtx_t *vtx,
                               uint32_t vtx_count, const uint16_t *strips, uint32_t strips_len,
                               const void *hdr, const float *sphere) SHZ_NOEXCEPT {
    ksma_mesh_src_t src;
    uint32_t send;
    uint32_t strip_n;
    uint32_t i;

    if (!mesh || !hdr || !KSMA_IS_ALIGNED(hdr, 4)
        || (sphere && !ksma_mesh_sphere_ok_(sphere))) {
        return 0;
    }
    src.vtx = vtx;
    src.vtx_count = vtx_count;
    src.strips = strips;
    src.strips_len = strips_len;
    if (ksma_mesh_check_(&src, &send, &strip_n) != KSMA_MESH_VALID) {
        return 0;
    }
    mesh->hdr = (const uint32_t *)hdr;
    mesh->hdr_clip = NULL;
    mesh->flags = 0u;
    mesh->vtx = vtx;
    mesh->strips = strips;
    mesh->vtx_count = vtx_count;
    mesh->strips_len = strips_len;
    mesh->send_count = send;
    mesh->strip_count = strip_n;
    mesh->form = KSMA_MESH_INDEXED;
    if (!sphere) {
        ksma_mesh_sphere_(mesh);
        return 1;
    }
    for (i = 0u; i < 3u; i++) {
        mesh->centre[i] = sphere[i];
    }
    mesh->radius = sphere[3];
    return 1;
}

/** \brief The header.

    The header `hdr` given to ksma_mesh_bake or ksma_mesh_adopt is shared, not copied: meshes
    of one material can point at one header, and a header costs one word in each mesh. It must
    stay valid, at the same address, from the bake or adopt until after the mesh's last draw,
    and must not change while a frame is being drawn. It may be rewritten between scenes, for
    example after the texture it names was evicted and uploaded again to a new address: every
    mesh that points at it then sends the new header. It must be on a multiple of 4 (it is read
    a word at a time); a multiple of 32 is fine.

    ksma_mesh_set_clip gives a mesh its own header and facing test for the clipping path:
    `hdr_clip` is sent there instead of `hdr` (NULL: `hdr` again), and `cpu_cull` 1 makes the
    clipping path drop the triangles that face away on the CPU, so they are never sent (0: it
    sends them all, and the header's cull mode is left to drop them, which works because every
    triangle sent winds as its source does). A mesh whose surfaces are one-sided can use a
    header with culling CW on the fast path and NONE on the clipped path with `cpu_cull` 1; a
    two-sided mesh uses headers with culling NONE and `cpu_cull` 0. `hdr_clip` has the same
    life as `hdr`. The CPU cull is the clipping path's only: the fast path never tests facing,
    so a flagged mesh's back faces go out on the fast path and its header's culling mode (CW)
    drops them there. Call it after bake or adopt, before the first draw; it is cheap.
    Returns 1; returns 0 and changes nothing when `mesh` is NULL or `hdr_clip` is not on a
    multiple of 4 (checked in every build, since a misaligned header hangs the SH-4). */
SHZ_INLINE int ksma_mesh_set_clip(ksma_mesh_t *mesh, const void *hdr_clip,
                                  int cpu_cull) SHZ_NOEXCEPT {
    if (!mesh || (hdr_clip && !KSMA_IS_ALIGNED(hdr_clip, 4))) {
        return 0;
    }
    mesh->hdr_clip = (const uint32_t *)hdr_clip;
    mesh->flags = cpu_cull ? (mesh->flags | KSMA_MESH_FLAG_CPU_CULL)
                           : (mesh->flags & ~KSMA_MESH_FLAG_CPU_CULL);
    return 1;
}

/** \brief 1 when the mesh's counts are ones ksma_mesh_bake can give: at least one strip, and
    at least KSMA_MESH_STRIP_MIN vertices sent for each. The send loops and ksma_mesh_draw send
    nothing for a mesh that fails it, since their counts would run past the arrays. Each strip's
    own count is checked by the bake alone, so a mesh's strip list and counts must not be
    changed after it. */
SHZ_FORCE_INLINE int ksma_mesh_counts_ok_(const ksma_mesh_t *mesh) SHZ_NOEXCEPT {
    return mesh->strip_count != 0u
           && (uint64_t)mesh->send_count
                  >= (uint64_t)KSMA_MESH_STRIP_MIN * mesh->strip_count;
}

/** \brief 1 makes ksma_mesh_draw prefetch a mesh's first KSMA_MESH_PREF_AHEAD records before
    the sphere test, so they arrive while the test runs and the header goes out: the strip
    loop's own prefetch starts at record AHEAD, so these are the records it never fetches.
    0 (the default) does not. A culled mesh's prefetch is wasted. A build switch for the
    console bench; the default changes only on its numbers. */
#ifndef KSMA_MESH_PREF_HEAD
#define KSMA_MESH_PREF_HEAD 0
#endif

/** \brief How far ahead the SH-4 strip loop prefetches records: record k + KSMA_MESH_PREF_AHEAD
    while vertex k is sent, 3 (the default), 4 or 5. A build switch for the console bench; the
    default changes only on its numbers. */
#ifndef KSMA_MESH_PREF_AHEAD
#define KSMA_MESH_PREF_AHEAD 3
#endif

/** \brief The first records of the mesh fetched into the cache: at most KSMA_MESH_PREF_AHEAD,
    never past vtx_count. */
SHZ_FORCE_INLINE void ksma_mesh_pref_head_(const ksma_mesh_t *mesh) SHZ_NOEXCEPT {
    uint32_t n = KSMA_MESH_PREF_AHEAD;
    uint32_t i;

    if (mesh->vtx_count < n) {
        n = mesh->vtx_count;
    }

    for (i = 0u; i < n; i++) {
        SHZ_PREFETCH(&mesh->vtx[i]);
    }
}

/* ---- the sphere test ------------------------------------------------------------------------ */

/** \name What ksma_mesh_classify decides
    @{ */
#define KSMA_MESH_CULLED  0   /**< \brief Wholly outside the view: nothing to draw. */
#define KSMA_MESH_FAST    1   /**< \brief Wholly past the near plane and inside the guard band. */
#define KSMA_MESH_CLIPPED 2   /**< \brief Crosses the near plane or the guard band. */
#define KSMA_MESH_NO_ROOM 3   /**< \brief ksma_mesh_draw only: the vertex budget is too small. */
/** \brief ksma_mesh_draw only: the mesh could not be drawn whole. Its counts fail
    ksma_mesh_counts_ok_ or the scratch is smaller than its records (nothing sent), or the
    clipping path's walk ran out of room inside the mesh, which the bound in
    ksma_mesh_fallback_need rules out (part of the mesh sent, its vertices taken off the
    budget). Calling again does not help: it is a caller's error to fix. */
#define KSMA_MESH_REFUSED 4
/** @} */

/** \brief The sphere test's margin: the view-space radius grows by this share of
    (radius + |x| + |y| + |z| of the view-space centre) before any plane is compared. 2^-12. */
#define KSMA_MESH_MARGIN 0x1p-12f

/** \brief The factor that turns x - k z into the distance from the plane x = k z. */
SHZ_FORCE_INLINE float ksma_mesh_plane_norm_(float k) SHZ_NOEXCEPT {
    return shz_invf(shz_sqrtf(shz_fmaf(k, k, 1.0f)));
}

/** \brief Fills the view's four plane factors from its slopes. Once per camera, after the
    slopes are set. Asserts sx == sy (the clipping path has one focal length) and a near plane
    above 0 and finite (a NaN fails both compares). */
SHZ_INLINE void ksma_mesh_view_set(ksma_mesh_view_t *view) SHZ_NOEXCEPT {
    assert(view->sx == view->sy);
    assert(view->clip.near_z > 0.0f && view->clip.near_z <= FLT_MAX);
    view->side_nx = ksma_mesh_plane_norm_(view->clip.kx);
    view->side_ny = ksma_mesh_plane_norm_(view->clip.ky);
    view->guard_nx = ksma_mesh_plane_norm_(view->clip.gkx);
    view->guard_ny = ksma_mesh_plane_norm_(view->clip.gky);
}

/** \brief A bound on how much XMTRX stretches a distance: the square root of the sum of the
    squared lengths of its first three columns. It is never below the true stretch, whatever
    the 3x3 part holds (turns, scales in either order, shears). It can be up to sqrt(3) above
    it (a plain turn gives 1.73), which only sends more meshes down the clipped path. A caller
    that knows its matrix's stretch passes it to ksma_mesh_classify instead. Reads XMTRX, does
    not change it. */
SHZ_INLINE float ksma_mesh_xmtrx_scale(void) SHZ_NOEXCEPT {
    const shz_vec4_t c0 = shz_xmtrx_read_col(0);
    const shz_vec4_t c1 = shz_xmtrx_read_col(1);
    const shz_vec4_t c2 = shz_xmtrx_read_col(2);
    const float l0 = shz_mag_sqr3f(c0.x, c0.y, c0.z);
    const float l1 = shz_mag_sqr3f(c1.x, c1.y, c1.z);
    const float l2 = shz_mag_sqr3f(c2.x, c2.y, c2.z);

    return shz_sqrtf(l0 + l1 + l2);
}

/** \brief How far the point (x, z) lies outside the pair of planes x = k z and x = -k z, as a
    distance: positive outside one of them, negative inside both. */
SHZ_FORCE_INLINE float ksma_mesh_outside_(float x, float z, float k, float norm) SHZ_NOEXCEPT {
    return (shz_fabsf(x) - k * z) * norm;
}

/** \brief Which path a mesh takes, from its bounding sphere and the matrix in XMTRX (model to
    view space, z the depth). `scale` is how much the matrix stretches a distance at most; a
    caller whose matrices never scale passes 1. 0 asks this call to bound it from XMTRX
    (ksma_mesh_xmtrx_scale), which is safe for any matrix but can be up to sqrt(3) too large.
    The sphere is grown by KSMA_MESH_MARGIN first, so the test is safe rather than exact: a
    sphere that comes within the rounding of the centre's transform, the plane factors or the
    compares of a plane is taken as touching it. Then, with the grown radius R:
    - KSMA_MESH_CULLED when z + R < near, z - R > far, or the sphere lies wholly outside a side
      plane (|x| - kx z, or |y| - ky z, times its factor, over R);
    - KSMA_MESH_FAST when z - R > near and the sphere lies wholly inside both guard band pairs
      (|x| - gkx z, and |y| - gky z, times their factors, under -R);
    - KSMA_MESH_CLIPPED otherwise.
    A sphere that touches the near plane or a guard plane is never FAST. Reads XMTRX, does not
    change it. The view must have been through ksma_mesh_view_set. */
SHZ_INLINE int ksma_mesh_classify(const ksma_mesh_t *mesh, const ksma_mesh_view_t *view,
                                  float scale) SHZ_NOEXCEPT {
    const ksma_clip_t *k = &view->clip;
    const shz_vec3_t c = shz_xmtrx_transform_point3(
        shz_vec3_init(mesh->centre[0], mesh->centre[1], mesh->centre[2]));
    const float stretch = scale > 0.0f ? scale : ksma_mesh_xmtrx_scale();
    const float r = mesh->radius * stretch;
    const float size = r + shz_fabsf(c.x) + shz_fabsf(c.y) + shz_fabsf(c.z);
    const float grown = shz_fmaf(size, KSMA_MESH_MARGIN, r);
    const float side_x = ksma_mesh_outside_(c.x, c.z, k->kx, view->side_nx);
    const float side_y = ksma_mesh_outside_(c.y, c.z, k->ky, view->side_ny);
    const float guard_x = ksma_mesh_outside_(c.x, c.z, k->gkx, view->guard_nx);
    const float guard_y = ksma_mesh_outside_(c.y, c.z, k->gky, view->guard_ny);

    if (c.z + grown < k->near_z || c.z - grown > k->far_z
        || side_x > grown || side_y > grown) {
        return KSMA_MESH_CULLED;
    }
    if (c.z - grown > k->near_z && guard_x < -grown && guard_y < -grown) {
        return KSMA_MESH_FAST;
    }
    return KSMA_MESH_CLIPPED;
}

/* ---- the send loops, plain C -------------------------------------------------------------- */

/** \name The depth's reciprocal, chosen at build time with -DKSMA_MESH_RECIP=...
    FSRRA is the default: it is what ksma_project and ksma_strips use, so a mesh sent by the
    fast path gets the same screen words, bit for bit, as when the clipping path sends it, and
    a mesh that moves between the paths does not jump. It also costs fewer cycles on paper.
    FDIV gives the correctly rounded 1 / z, which is not the bits the clipping path gives. The
    default changes only if the console bench shows FDIV faster.
    @{ */
#define KSMA_MESH_RECIP_FSRRA 0   /**< \brief inv = FSRRA(z z), the clipping path's bits. */
#define KSMA_MESH_RECIP_FDIV  1   /**< \brief inv = 1 / z, correctly rounded. */
#ifndef KSMA_MESH_RECIP
#define KSMA_MESH_RECIP KSMA_MESH_RECIP_FSRRA
#endif
/** @} */

/** \brief 1 / z, correctly rounded: the SH-4's FDIV instruction (which needs FPSCR.PR = 0, the
    C setting), or the host's IEEE division. SH4ZAM's shz_divf and shz_invf are FSRRA
    approximations, so they cannot stand in for it. "Correctly rounded" holds in round to
    nearest (FPSCR.RM = 0), which KallistiOS sets at start (FPSCR 0x00040000) and new threads
    inherit. This C routine uses the caller's RM; the SH-4 send loops set RM = 0 themselves. */
SHZ_FORCE_INLINE float ksma_mesh_fdiv_recipf(float z) SHZ_NOEXCEPT {
#if KSMA_SH4
    float r = 1.0f;

    asm("fdiv %1, %0" : "+f" (r) : "f" (z));
    return r;
#else
    return 1.0f / z;
#endif
}

/** \brief The depth's reciprocal by one method: FDIV when fdiv is set, otherwise FSRRA(z z). */
SHZ_FORCE_INLINE float ksma_mesh_recip_(float z, int fdiv) SHZ_NOEXCEPT {
    return fdiv ? ksma_mesh_fdiv_recipf(z) : shz_invf_fsrra(z);
}

/** \brief Send one record to address a (ring: the store queues, toggled first; otherwise RAM,
    stepped after) with the command word cmd. Returns the next address. The arithmetic is
    ksma_strips_put_c's, step for step, on the point XMTRX makes of the record. The point must
    lie in front of the eye: FSRRA(z z) is 1 / |z|, so a point behind would be sent with its
    screen position mirrored. A build without NDEBUG checks z > 0 for every vertex, at the cost
    of a compare and a branch each, and stops on a failure; build with -DNDEBUG to time it. */
SHZ_FORCE_INLINE uintptr_t ksma_mesh_put_(const ksma_mesh_vtx_t *rec, const ksma_mesh_view_t *v,
                                          uintptr_t a, int ring, uint32_t cmd,
                                          int fdiv) SHZ_NOEXCEPT {
    const shz_alias_uint32_t *rw = (const shz_alias_uint32_t *)rec;
    const shz_vec3_t p = shz_xmtrx_transform_point3(shz_vec3_init(rec->x, rec->y, rec->z));
    const float inv = ksma_mesh_recip_(p.z, fdiv);
    const float px = p.x * v->sx;
    const float py = p.y * v->sy;
    ksma_strips_vtx_t *o;

#ifndef NDEBUG
    assert(p.z > 0.0f);
#endif
    if (ring) {
        a ^= 32u;
    }
    o = (ksma_strips_vtx_t *)a;
    o->flags = cmd;
    o->x = ksma_vertex_fmaf(inv, px, v->cx);
    o->y = ksma_vertex_fmaf(py, -inv, v->cy);
    o->z = inv * v->zs;
    o->u = rw[3];
    o->v = rw[4];
    o->argb = rw[5];
    o->oargb = v->oargb;
    if (ring) {
        KSMA_STRIPS_SQ_FLUSH_(o);
    } else {
        a += 32u;
    }
    return a;
}

/** \brief The strip-ordered form with the reciprocal chosen by fdiv: every record in order,
    each with its own command word. Only for a mesh ksma_mesh_classify called KSMA_MESH_FAST. */
SHZ_INLINE void ksma_mesh_send_strips_with_(const ksma_mesh_t *mesh, const ksma_mesh_view_t *v,
                                            uintptr_t *addr, int ring, int fdiv) SHZ_NOEXCEPT {
    const ksma_mesh_vtx_t *rec = mesh->vtx;
    uintptr_t a = *addr;
    uint32_t i;

    for (i = 0; i < mesh->send_count; i++) {
        a = ksma_mesh_put_(&rec[i], v, a, ring, rec[i].cmd, fdiv);
    }
    *addr = a;
}

/** \brief The indexed form with the reciprocal chosen by fdiv: each strip's records read by
    their indices, the last of each strip sent with the end-of-strip command. Only for a mesh
    ksma_mesh_classify called KSMA_MESH_FAST. */
SHZ_INLINE void ksma_mesh_send_indexed_with_(const ksma_mesh_t *mesh, const ksma_mesh_view_t *v,
                                             uintptr_t *addr, int ring, int fdiv) SHZ_NOEXCEPT {
    const uint16_t *p = mesh->strips;
    const uint16_t *const end = p + mesh->strips_len;
    uintptr_t a = *addr;

    while (p < end) {
        const uint32_t n = *p++;
        uint32_t k;

        for (k = 0; k + 1u < n; k++) {
            a = ksma_mesh_put_(&mesh->vtx[p[k]], v, a, ring, KSMA_MESH_VERTEX, fdiv);
        }
        a = ksma_mesh_put_(&mesh->vtx[p[k]], v, a, ring, KSMA_MESH_VERTEX_EOL, fdiv);
        p += n;
    }
    *addr = a;
}

/** \brief Send a baked mesh's vertices in plain C, in its own form, with the build's reciprocal
    (KSMA_MESH_RECIP), using the matrix in XMTRX. The reference the SH-4 loops are tested
    against, and the software back end. `addr`: the destination, read and written back; with
    `ring` set it is the store-queue address (&pvr_dr_addr's value), toggled by 32 and sent
    with PREF for each vertex, as ksma_strips_send does; otherwise RAM, one vertex after
    another (on a multiple of 4; 32 for whole cache lines). Only for a mesh ksma_mesh_classify
    called KSMA_MESH_FAST under the same XMTRX: no vertex is clipped, and every vertex must be
    in front of the eye, because FSRRA(z z) is 1 / |z| and a vertex behind would come out
    mirrored on screen. A build without NDEBUG stops on z <= 0, with a compare and a branch per
    vertex; timings are taken with -DNDEBUG. Sends mesh->send_count vertices. */
SHZ_INLINE void ksma_mesh_send_c(const ksma_mesh_t *mesh, const ksma_mesh_view_t *view,
                                 uintptr_t *addr, int ring) SHZ_NOEXCEPT {
    const int fdiv = KSMA_MESH_RECIP == KSMA_MESH_RECIP_FDIV;

    KSMA_ASSERT_ALIGNED(*addr, ring ? 32 : 4);
    if (mesh->form == KSMA_MESH_INDEXED) {
        ksma_mesh_send_indexed_with_(mesh, view, addr, ring, fdiv);
    } else {
        ksma_mesh_send_strips_with_(mesh, view, addr, ring, fdiv);
    }
}

/* ---- the send loops, SH-4 ------------------------------------------------------------------ */

/* The SH-4 loop reads the projection straight from the view, in this order. */
typedef char ksma_mesh_chk_view_[(offsetof(ksma_mesh_view_t, sy) == 4u
                                  && offsetof(ksma_mesh_view_t, cx) == 8u
                                  && offsetof(ksma_mesh_view_t, cy) == 12u
                                  && offsetof(ksma_mesh_view_t, zs) == 16u
                                  && offsetof(ksma_mesh_view_t, oargb) == 20u) ? 1 : -1];

#if KSMA_SH4
/* Save the caller's FPSCR on the stack, then clear PR (bit 19), SZ (bit 20) and RM (bits 0
   and 1): single precision, 32-bit FMOV, round to nearest, so FDIV gives the correctly rounded
   1 / z whatever the caller set. DN stays the caller's. T and U are scratch registers. */
#define KSMA_MESH_FP_ENTER_(T, U) \
    "sts.l   fpscr, @-r15\n\t" \
    "sts     fpscr, " T "\n\t" \
    "mov     #24, " U "\n\t" \
    "shll16  " U "\n\t" \
    "add     #3, " U "\n\t" \
    "or      " U ", " T "\n\t" \
    "xor     " U ", " T "\n\t" \
    "lds     " T ", fpscr\n\t"
/* Give the caller's FPSCR back. */
#define KSMA_MESH_FP_LEAVE_ "lds.l   @r15+, fpscr\n\t"

/* The prefetch distance in bytes, 32 KSMA_MESH_PREF_AHEAD, is built once before the loop in
   the view pointer's register (dead once the view is read) as KSMA_MESH_PREF_K8_ shifted left
   by 2: MOV takes an immediate up to 127, too small for 128 or 160. So every distance costs
   the loop body one ADD. KSMA_MESH_PREF_K2_ is AHEAD - 1, the count the loop compares
   against. */
#if KSMA_MESH_PREF_AHEAD == 3
#define KSMA_MESH_PREF_K8_ "24"
#define KSMA_MESH_PREF_K2_ "2"
#elif KSMA_MESH_PREF_AHEAD == 4
#define KSMA_MESH_PREF_K8_ "32"
#define KSMA_MESH_PREF_K2_ "3"
#elif KSMA_MESH_PREF_AHEAD == 5
#define KSMA_MESH_PREF_K8_ "40"
#define KSMA_MESH_PREF_K2_ "4"
#else
#error "KSMA_MESH_PREF_AHEAD: 3, 4 or 5"
#endif

/* The pipelined strip loop's pieces. Three vertices are in flight: vertex k is finished and
   stored while vertex k + 1 gets its reciprocal and vertex k + 2 is loaded and FTRV'd, so a
   step's result is not needed until a turn later. The current record is at rc; rn walks the
   record loaded.
   R names the reciprocal: FSRRA or FDIV. */

/* Load the record at rn (x y z) into R0..R2, w = 1 into R3, and start its FTRV. */
#define KSMA_MESH_LOAD_(R0, R1, R2, R3, V) \
    "fmov.s  @%[rn]+, " R0 "\n\t" \
    "fmov.s  @%[rn]+, " R1 "\n\t" \
    "fmov.s  @%[rn], " R2 "\n\t" \
    "fldi1   " R3 "\n\t" \
    "ftrv    xmtrx, " V "\n\t"

/* The reciprocal of a depth N2 straight into fr0, outside the loop's body. */
#define KSMA_MESH_INV_FSRRA_(N2) \
    "fmov    " N2 ", fr0\n\t" \
    "fmul    " N2 ", fr0\n\t" \
    "fsrra   fr0\n\t"
#define KSMA_MESH_INV_FDIV_(N2) \
    "fldi1   fr0\n\t" \
    "fdiv    " N2 ", fr0\n\t"

/* The reciprocal of the next depth N2 inside the loop's body, in pieces placed apart.
   FSRRA: z z into fr0 late in the body (SQR after TAKE), then FSRRA at the end (ROOT); the
   next body's FMACs come after its integer words.
   FDIV: 1 / z starts at the top of the body (EARLY) into the next vertex's w register N3,
   which is free after its FTRV, and is copied into fr0 late in the body (TAKE), with the
   current vertex's work between. Whether the FPU's other steps can issue while the divide
   runs is up to the hardware; the console bench measures it. */
#define KSMA_MESH_EARLY_FSRRA_(N2, N3) ""
#define KSMA_MESH_EARLY_FDIV_(N2, N3) \
    "fldi1   " N3 "\n\t" \
    "fdiv    " N2 ", " N3 "\n\t"
#define KSMA_MESH_TAKE_FSRRA_(N2, N3) "fmov    " N2 ", fr0\n\t"
#define KSMA_MESH_TAKE_FDIV_(N2, N3) "fmov    " N3 ", fr0\n\t"
#define KSMA_MESH_SQR_FSRRA_(N2) "fmul    " N2 ", fr0\n\t"
#define KSMA_MESH_SQR_FDIV_(N2) ""
#define KSMA_MESH_ROOT_FSRRA_ "fsrra   fr0\n\t"
#define KSMA_MESH_ROOT_FDIV_ ""

/* After a vertex's FTRV: its reciprocal into fr0, x sx and y (-sy) in place. */
#define KSMA_MESH_MID_(N0, N1, N2, R) \
    KSMA_MESH_INV_##R##_(N2) \
    "fmul    fr12, " N0 "\n\t" \
    "fmul    fr13, " N1 "\n\t"

/* Finish the current vertex and send it: x = FMAC(inv, x sx, cx), y = FMAC(inv, y (-sy), cy),
   z = inv zs; the queue address toggled by 32; the eight words stored from the top down with
   pre-decrement; PREF sends the half. Then rc steps to the next record. */
#define KSMA_MESH_FIN_(C0, C1) \
    "mov.l   @(20, %[rc]), %[wa]\n\t" \
    "fmov    fr14, fr1\n\t" \
    "mov.l   @(16, %[rc]), %[wv]\n\t" \
    "fmac    fr0, " C0 ", fr1\n\t" \
    "fmov    fr15, fr2\n\t" \
    "fmac    fr0, " C1 ", fr2\n\t" \
    "xor     %[k32], %[sq]\n\t" \
    "fmul    fr3, fr0\n\t" \
    "add     #32, %[sq]\n\t" \
    "mov.l   %[oargb], @-%[sq]\n\t" \
    "mov.l   @(12, %[rc]), %[wu]\n\t" \
    "mov.l   %[wa], @-%[sq]\n\t" \
    "mov.l   @(24, %[rc]), %[wc]\n\t" \
    "mov.l   %[wv], @-%[sq]\n\t" \
    "mov.l   %[wu], @-%[sq]\n\t" \
    "fmov.s  fr0, @-%[sq]\n\t" \
    "fmov.s  fr2, @-%[sq]\n\t" \
    "fmov.s  fr1, @-%[sq]\n\t" \
    "mov.l   %[wc], @-%[sq]\n\t" \
    "pref    @%[sq]\n\t" \
    "add     #32, %[rc]\n\t"

/* The loop's body: KSMA_MESH_FIN_ of the current vertex (C), the reciprocal and KSMA_MESH_MID_'s
   products of the next (N), and KSMA_MESH_LOAD_ of the one after (record k + 2) into the
   current vertex's registers once its x sx and y (-sy) are used. The integer words go first,
   and the steps are ordered so an FPU, integer or branch step issues beside each load or
   store. PREF fetches record k + KSMA_MESH_PREF_AHEAD when it exists (n >= AHEAD - 1, n
   counting the vertices left after the next two; k2 holds AHEAD - 1). DT counts n down, and
   the T bit it leaves is the loop's test.
   Why PREF never passes the last record, for N = send_count records: n starts at N - 2 and
   drops by one per body, so at vertex k's CMP/HS n = N - 2 - k. wc = rc + 32 AHEAD
   (the ADD of k, which holds 32 AHEAD), the address of record k + AHEAD. PREF
   runs only when N - 2 - k >= AHEAD - 1, that is k + AHEAD <= N - 1. */
#define KSMA_MESH_BODY_(C0, C1, C2, C3, CV, N0, N1, N2, N3, R) \
    "mov.l   @(20, %[rc]), %[wa]\n\t" \
    "mov     %[rc], %[rn]\n\t" \
    KSMA_MESH_EARLY_##R##_(N2, N3) \
    "mov.l   @(16, %[rc]), %[wv]\n\t" \
    "add     #64, %[rn]\n\t" \
    "mov.l   @(12, %[rc]), %[wu]\n\t" \
    "xor     %[k32], %[sq]\n\t" \
    "fmov    fr14, fr1\n\t" \
    "add     #32, %[sq]\n\t" \
    "mov.l   %[oargb], @-%[sq]\n\t" \
    "mov     %[rc], %[wc]\n\t" \
    "fmov    fr15, fr2\n\t" \
    "fmac    fr0, " C0 ", fr1\n\t" \
    "mov.l   %[wa], @-%[sq]\n\t" \
    "fmac    fr0, " C1 ", fr2\n\t" \
    "mov.l   @(24, %[rc]), %[wa]\n\t" \
    "add     %[k], %[wc]\n\t" \
    "mov.l   %[wv], @-%[sq]\n\t" \
    "fmul    fr3, fr0\n\t" \
    "fmov.s  @%[rn]+, " C0 "\n\t" \
    "cmp/hs  %[k2], %[n]\n\t" \
    "mov.l   %[wu], @-%[sq]\n\t" \
    "add     #32, %[rc]\n\t" \
    "fmov.s  @%[rn]+, " C1 "\n\t" \
    "fmov.s  @%[rn], " C2 "\n\t" \
    "bf      7f\n\t" \
    "pref    @%[wc]\n" \
    "7:\n\t" \
    "fldi1   " C3 "\n\t" \
    "dt      %[n]\n\t" \
    "fmov.s  fr0, @-%[sq]\n\t" \
    "ftrv    xmtrx, " CV "\n\t" \
    KSMA_MESH_TAKE_##R##_(N2, N3) \
    "fmov.s  fr2, @-%[sq]\n\t" \
    KSMA_MESH_SQR_##R##_(N2) \
    "fmov.s  fr1, @-%[sq]\n\t" \
    "fmul    fr12, " N0 "\n\t" \
    "mov.l   %[wa], @-%[sq]\n\t" \
    "fmul    fr13, " N1 "\n\t" \
    "pref    @%[sq]\n\t" \
    KSMA_MESH_ROOT_##R##_

/* The whole strip loop for reciprocal R, as one asm string. */
#define KSMA_MESH_STRIPS_ASM_(R) \
    KSMA_MESH_FP_ENTER_("%[k32]", "%[wu]") \
    "fmov.s  @%[k]+, fr12\n\t" \
    "fmov.s  @%[k]+, fr13\n\t" \
    "fneg    fr13\n\t" \
    "fmov.s  @%[k]+, fr14\n\t" \
    "fmov.s  @%[k]+, fr15\n\t" \
    "fmov.s  @%[k]+, fr3\n\t" \
    "mov.l   @%[k], %[oargb]\n\t" \
    "mov     #" KSMA_MESH_PREF_K8_ ", %[k]\n\t" \
    "shll2   %[k]\n\t" \
    "mov     #32, %[k32]\n\t" \
    "mov     %[rc], %[rn]\n\t" \
    KSMA_MESH_LOAD_("fr8", "fr9", "fr10", "fr11", "fv8") \
    "mov     #1, %[wu]\n\t" \
    "cmp/eq  %[wu], %[n]\n\t" \
    "bf      5f\n\t" \
    KSMA_MESH_MID_("fr8", "fr9", "fr10", R) \
    KSMA_MESH_FIN_("fr8", "fr9") \
    "bra     9f\n\t" \
    "nop\n" \
    "5:\n\t" \
    "add     #24, %[rn]\n\t" \
    KSMA_MESH_LOAD_("fr4", "fr5", "fr6", "fr7", "fv4") \
    KSMA_MESH_MID_("fr8", "fr9", "fr10", R) \
    "add     #-2, %[n]\n\t" \
    "mov     #" KSMA_MESH_PREF_K2_ ", %[k2]\n" \
    "1:\n\t" \
    "tst     %[n], %[n]\n\t" \
    "bt      2f\n\t" \
    KSMA_MESH_BODY_("fr8", "fr9", "fr10", "fr11", "fv8", "fr4", "fr5", "fr6", "fr7", R) \
    "bt      3f\n\t" \
    KSMA_MESH_BODY_("fr4", "fr5", "fr6", "fr7", "fv4", "fr8", "fr9", "fr10", "fr11", R) \
    "bf      1b\n" \
    "2:\n\t" \
    KSMA_MESH_FIN_("fr8", "fr9") \
    KSMA_MESH_MID_("fr4", "fr5", "fr6", R) \
    KSMA_MESH_FIN_("fr4", "fr5") \
    "bra     9f\n\t" \
    "nop\n" \
    "3:\n\t" \
    KSMA_MESH_FIN_("fr4", "fr5") \
    KSMA_MESH_MID_("fr8", "fr9", "fr10", R) \
    KSMA_MESH_FIN_("fr8", "fr9") \
    "9:\n\t" \
    KSMA_MESH_FP_LEAVE_

/* The strip loop's operands and clobbers. */
#define KSMA_MESH_STRIPS_OPS_ \
    : [rc] "+&r" (rc), [k] "+&r" (k), [n] "+&r" (n), [sq] "+&r" (sq), [k32] "=&r" (k32), \
      [k2] "=&r" (k2), [rn] "=&r" (rn), [oargb] "=&r" (oargb), [wu] "=&r" (wu), \
      [wv] "=&r" (wv), [wa] "=&r" (wa), [wc] "=&r" (wc) \
    : \
    : "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7", "fr8", "fr9", "fr10", \
      "fr11", "fr12", "fr13", "fr14", "fr15", "t", "memory"

/** \brief The strip-ordered form on the SH-4, to the store queues, with the reciprocal chosen
    by fdiv: the same words as ksma_mesh_send_strips_with_(mesh, view, addr, 1, fdiv).
    Three vertices in flight, in two register sets (fv8 and fv4) that take turns: while
    vertex k is finished and stored, vertex k + 1 gets its reciprocal and vertex k + 2 is
    loaded into k's registers and its FTRV starts. Each result is used one vertex after it was
    started, with other work placed between. The loop is unrolled twice so the sets swap
    without moves; the last two vertices are finished outside it, where each reciprocal is
    used right after it is started.
    Each vertex: x y z FTRV'd with w = 1 (FLDI1); inv = FSRRA(z z), or with fdiv set
    inv = FDIV(1, z), started at the top of the body before; u, v, argb and the command word
    read by displacement from the record; x = FMAC(inv, x sx, cx) and
    y = FMAC(inv, y (-sy), cy), which is fma(y sy, -inv, cy) exactly, since y (-sy) is
    -(y sy); z = inv zs. The queue address is toggled by 32, the eight words stored from the
    top down with pre-decrement, then PREF sends the half.
    Prefetch: while vertex k is sent, PREF fetches record k + KSMA_MESH_PREF_AHEAD when it
    exists. Reads exactly the run's records, nothing past the last.
    Registers: fr12 sx, fr13 -sy, fr14 cx, fr15 cy, fr3 zs for the whole run; fv8 and fv4 the
    vertices, the w register of the next one taking FDIV's result; fr0 inv, then the depth;
    fr1 x; fr2 y. FPSCR as KSMA_MESH_FP_ENTER_ says (FDIV needs PR = 0); every FMOV is
    32-bit. send_count >= 1. */
SHZ_INLINE void ksma_mesh_send_strips_sh4_with_(const ksma_mesh_t *mesh,
                                                const ksma_mesh_view_t *view, uintptr_t *addr,
                                                int fdiv) SHZ_NOEXCEPT {
    const ksma_mesh_vtx_t *rc = mesh->vtx;
    const float *k = &view->sx;
    uint32_t n = mesh->send_count;
    uintptr_t sq = *addr;
    uint32_t k32;
    uint32_t k2;
    uint32_t rn;
    uint32_t oargb;
    uint32_t wu;
    uint32_t wv;
    uint32_t wa;
    uint32_t wc;

    if (fdiv) {
        __asm__ __volatile__(KSMA_MESH_STRIPS_ASM_(FDIV) KSMA_MESH_STRIPS_OPS_);
    } else {
        __asm__ __volatile__(KSMA_MESH_STRIPS_ASM_(FSRRA) KSMA_MESH_STRIPS_OPS_);
    }
    *addr = sq;
}

/** \brief The strip-ordered form on the SH-4 with the build's reciprocal (KSMA_MESH_RECIP). */
SHZ_INLINE void ksma_mesh_send_strips_sh4(const ksma_mesh_t *mesh, const ksma_mesh_view_t *view,
                                          uintptr_t *addr) SHZ_NOEXCEPT {
    if (!ksma_mesh_counts_ok_(mesh)) {
        return;
    }
    ksma_mesh_send_strips_sh4_with_(mesh, view, addr,
                                    KSMA_MESH_RECIP == KSMA_MESH_RECIP_FDIV);
}

/* One vertex of the indexed loop, one at a time: the next 16-bit index read from the strip
   list at p, its record at base + 32 index loaded (x y z, then u v argb by post-increment),
   FTRV'd, its reciprocal R into fr0, x, y and depth made as in the strip loop, the queue
   address toggled, the eight words stored from the top down with the command word CMD, and
   PREF sends the half. */
#define KSMA_MESH_IX_VTX_(CMD, R) \
    "mov.w   @%[p]+, %[ix]\n\t" \
    "extu.w  %[ix], %[ix]\n\t" \
    "shll2   %[ix]\n\t" \
    "shll2   %[ix]\n\t" \
    "shll    %[ix]\n\t" \
    "add     %[base], %[ix]\n\t" \
    "fmov.s  @%[ix]+, fr8\n\t" \
    "fmov.s  @%[ix]+, fr9\n\t" \
    "fmov.s  @%[ix]+, fr10\n\t" \
    "fldi1   fr11\n\t" \
    "ftrv    xmtrx, fv8\n\t" \
    "mov.l   @%[ix]+, %[wu]\n\t" \
    "mov.l   @%[ix]+, %[wv]\n\t" \
    "mov.l   @%[ix], %[wa]\n\t" \
    "xor     %[k32], %[sq]\n\t" \
    "add     #32, %[sq]\n\t" \
    KSMA_MESH_INV_##R##_("fr10") \
    "fmul    fr12, fr8\n\t" \
    "fmul    fr13, fr9\n\t" \
    "fmov    fr14, fr1\n\t" \
    "fmac    fr0, fr8, fr1\n\t" \
    "fmov    fr15, fr2\n\t" \
    "fmac    fr0, fr9, fr2\n\t" \
    "fmul    fr3, fr0\n\t" \
    "mov.l   %[oargb], @-%[sq]\n\t" \
    "mov.l   %[wa], @-%[sq]\n\t" \
    "mov.l   %[wv], @-%[sq]\n\t" \
    "mov.l   %[wu], @-%[sq]\n\t" \
    "fmov.s  fr0, @-%[sq]\n\t" \
    "fmov.s  fr2, @-%[sq]\n\t" \
    "fmov.s  fr1, @-%[sq]\n\t" \
    "mov.l   " CMD ", @-%[sq]\n\t" \
    "pref    @%[sq]\n\t"

/* The whole indexed loop for reciprocal R, as one asm string. k walks the view's projection,
   then holds KSMA_MESH_VERTEX; eol holds KSMA_MESH_VERTEX_EOL. For each strip: its count n,
   then n - 1 vertices with KSMA_MESH_VERTEX and the last with KSMA_MESH_VERTEX_EOL. */
#define KSMA_MESH_INDEXED_ASM_(R) \
    KSMA_MESH_FP_ENTER_("%[k32]", "%[wu]") \
    "fmov.s  @%[k]+, fr12\n\t" \
    "fmov.s  @%[k]+, fr13\n\t" \
    "fneg    fr13\n\t" \
    "fmov.s  @%[k]+, fr14\n\t" \
    "fmov.s  @%[k]+, fr15\n\t" \
    "fmov.s  @%[k]+, fr3\n\t" \
    "mov.l   @%[k], %[oargb]\n\t" \
    "mov     #32, %[k32]\n\t" \
    "mov     #-32, %[k]\n\t" \
    "shll16  %[k]\n\t" \
    "shll8   %[k]\n\t" \
    "mov     #-16, %[eol]\n\t" \
    "shll16  %[eol]\n\t" \
    "shll8   %[eol]\n" \
    "1:\n\t" \
    "mov.w   @%[p]+, %[n]\n\t" \
    "extu.w  %[n], %[n]\n\t" \
    "add     #-1, %[n]\n" \
    "2:\n\t" \
    KSMA_MESH_IX_VTX_("%[k]", R) \
    "dt      %[n]\n\t" \
    "bf      2b\n\t" \
    KSMA_MESH_IX_VTX_("%[eol]", R) \
    "dt      %[strips]\n\t" \
    "bf      1b\n\t" \
    KSMA_MESH_FP_LEAVE_

/* The indexed loop's operands and clobbers. */
#define KSMA_MESH_INDEXED_OPS_ \
    : [p] "+&r" (p), [k] "+&r" (k), [strips] "+&r" (strips), [sq] "+&r" (sq), \
      [n] "=&r" (n), [ix] "=&r" (ix), [k32] "=&r" (k32), [eol] "=&r" (eol), \
      [oargb] "=&r" (oargb), [wu] "=&r" (wu), [wv] "=&r" (wv), [wa] "=&r" (wa) \
    : [base] "r" (base) \
    : "fr0", "fr1", "fr2", "fr3", "fr8", "fr9", "fr10", "fr11", "fr12", "fr13", "fr14", \
      "fr15", "t", "memory"

/** \brief The indexed form on the SH-4, to the store queues, with the reciprocal chosen by
    fdiv: the same words as ksma_mesh_send_indexed_with_(mesh, view, addr, 1, fdiv).
    One vertex at a time: for each strip of the list, each 16-bit index is read in turn and
    its record loaded at vtx + 32 index; the strip's last vertex is sent with
    KSMA_MESH_VERTEX_EOL and the others with KSMA_MESH_VERTEX (the records' command words are
    not read). The arithmetic is the strip loop's. Reads the strip list's entries once each,
    in order, and of each record only its first 24 bytes. The indices are not checked here:
    ksma_mesh_bake refused any index past the last record and any strip of fewer than three,
    so the mesh's strip list and counts must not be changed after the bake.
    Registers: fr12 sx, fr13 -sy, fr14 cx, fr15 cy, fr3 zs for the whole run; fv8 the
    vertex; fr0 inv, then the depth; fr1 x; fr2 y. FPSCR as KSMA_MESH_FP_ENTER_ says (FDIV
    needs PR = 0); every FMOV is 32-bit. strip_count >= 1. */
SHZ_INLINE void ksma_mesh_send_indexed_sh4_with_(const ksma_mesh_t *mesh,
                                                 const ksma_mesh_view_t *view, uintptr_t *addr,
                                                 int fdiv) SHZ_NOEXCEPT {
    const uint16_t *p = mesh->strips;
    const ksma_mesh_vtx_t *base = mesh->vtx;
    uintptr_t k = (uintptr_t)&view->sx;
    uint32_t strips = mesh->strip_count;
    uintptr_t sq = *addr;
    uint32_t n;
    uint32_t ix;
    uint32_t k32;
    uint32_t eol;
    uint32_t oargb;
    uint32_t wu;
    uint32_t wv;
    uint32_t wa;

    if (fdiv) {
        __asm__ __volatile__(KSMA_MESH_INDEXED_ASM_(FDIV) KSMA_MESH_INDEXED_OPS_);
    } else {
        __asm__ __volatile__(KSMA_MESH_INDEXED_ASM_(FSRRA) KSMA_MESH_INDEXED_OPS_);
    }
    *addr = sq;
}

/** \brief The indexed form on the SH-4 with the build's reciprocal (KSMA_MESH_RECIP). */
SHZ_INLINE void ksma_mesh_send_indexed_sh4(const ksma_mesh_t *mesh, const ksma_mesh_view_t *view,
                                           uintptr_t *addr) SHZ_NOEXCEPT {
    if (!ksma_mesh_counts_ok_(mesh)) {
        return;
    }
    ksma_mesh_send_indexed_sh4_with_(mesh, view, addr,
                                     KSMA_MESH_RECIP == KSMA_MESH_RECIP_FDIV);
}
#endif

/** \brief Send a baked mesh's vertices to the store queues, using the matrix in XMTRX and the
    build's reciprocal: the SH-4 loop of the mesh's form on the SH-4, ksma_mesh_send_c
    elsewhere. `addr`: the store-queue address (&pvr_dr_addr's value, on 32), read and
    written back. Only for a mesh ksma_mesh_classify called KSMA_MESH_FAST under the same
    XMTRX; the SH-4 loop does not check z > 0. Call inside a direct list, after the header. */
SHZ_INLINE void ksma_mesh_send(const ksma_mesh_t *mesh, const ksma_mesh_view_t *view,
                               uintptr_t *addr) SHZ_NOEXCEPT {
    KSMA_ASSERT_ALIGNED(*addr, 32);
    KSMA_ASSERT_ALIGNED(mesh->vtx, 32);
    if (!ksma_mesh_counts_ok_(mesh)) {
        return;
    }
#if KSMA_SH4
    if (mesh->form == KSMA_MESH_INDEXED) {
        ksma_mesh_send_indexed_sh4(mesh, view, addr);
    } else {
        ksma_mesh_send_strips_sh4(mesh, view, addr);
    }
#else
    ksma_mesh_send_c(mesh, view, addr, 1);
#endif
}

/* ---- the call that draws a mesh ----------------------------------------------------------- */

/** \brief The clipping path's work area, for the largest mesh it will draw: for each record, a
    32-byte view-space record (xf, on 32), a clip code (codes) and a colour word (argb, on 4).
    The caller allocates the three arrays once (memalign(32, ...) for xf) and fills cap with the
    records each holds. ksma_mesh_draw never allocates. */
typedef struct ksma_mesh_scratch {
    float *xf;         /**< \brief cap records of 8 floats, on 32. */
    uint8_t *codes;    /**< \brief cap clip codes. */
    uint32_t *argb;    /**< \brief cap colour words, on 4. */
    uint32_t cap;      /**< \brief Records each array holds. */
} ksma_mesh_scratch_t;

/** \name How ksma_mesh_draw_with picks the path
    @{ */
#define KSMA_MESH_DRAW_AUTO     0   /**< \brief As ksma_mesh_classify says. */
#define KSMA_MESH_DRAW_FALLBACK 1   /**< \brief A FAST mesh goes by the clipping path instead. */
/** @} */

/** \brief The clipping path's walk stops when its budget is not above this many vertices. */
#define KSMA_MESH_WALK_RESERVE 2u

/** \brief The most budget the walk takes at one call above its reserve (ksma_strips' limit). */
#ifndef KSMA_MESH_WALK_MOST   /* a test may make it smaller, so the walk is topped up often */
#define KSMA_MESH_WALK_MOST 32768u
#endif

/** \brief The most vertices the clipping path sends for one triangle of the strip list. */
#ifndef KSMA_MESH_TRI_MOST   /* a test makes it too small, to run the walk out of room */
#define KSMA_MESH_TRI_MOST 6u
#endif

/** \brief The budget the clipping path needs for a mesh: KSMA_MESH_TRI_MOST vertices for each
    triangle of the strip list (send_count - 2 strip_count of them), plus the walk's reserve.
    A mesh with no strips or under 3 vertices a strip gets UINT32_MAX, as does a need too big
    for 32 bits, so no budget passes it.

    Why 6 is enough for every triangle, whatever the codes. Each triangle of the list meets
    exactly one of the walk's three cases (ksma_strips.h), and the vertices it costs are the
    ones taken off the budget, which are exactly the vertices written:
    1. Rejected (its three codes share near or one guard side): 0 vertices.
    2. Drawn whole: 1 vertex when it carries a run on, 3 when it starts one (its first two
       taken off the budget then, its third after). A run's last vertex goes out late, with
       the end-of-strip flag, when the run ends; it was taken off the budget when it joined
       the run, so ending a run costs nothing. A run broken anywhere (a rejected triangle, a
       clipped one, a strip's end, a top-up below) only makes the next drawn triangle start
       a run: still 3 at most.
    3. Handed back (a corner behind near, the only bit of the clip mask): ksma_strips_near_clip
       cuts it against the near plane alone; the guard sides never cut. Cutting a triangle by
       one plane: its 3 edges are walked in turn, each corner in front is kept (at most 3),
       and each edge whose ends lie on opposite sides adds one cut point. A line meets a
       triangle's boundary in 0 or 2 points, so 0 or 2 edges are cut. With 0, the corners are
       all in front (kept: 3 vertices, 1 piece) or all behind (0). With 2, at least one corner
       is behind, so at most 2 are kept: 2 + 2 = 4 vertices at most, a fan of 2 pieces. Each
       piece goes out as 3 vertices, the third with the end-of-strip flag, and the call
       returns 3 per piece: 6 at most.
    So the vertices sent for the mesh are at most 6 per triangle. The walk's reserve is added
    so that even if a triangle ever cost more, the walk's own budget test (it may start a run,
    3 vertices, with 1 above the reserve) still keeps every write inside the caller's budget. */
SHZ_INLINE uint32_t ksma_mesh_fallback_need(const ksma_mesh_t *mesh) SHZ_NOEXCEPT {
    uint64_t triangles;
    uint64_t need;

    if (!ksma_mesh_counts_ok_(mesh)) {
        return UINT32_MAX;
    }
    triangles = (uint64_t)mesh->send_count - 2u * (uint64_t)mesh->strip_count;
    need = KSMA_MESH_TRI_MOST * triangles + KSMA_MESH_WALK_RESERVE;
    return need > UINT32_MAX ? UINT32_MAX : (uint32_t)need;
}

/** \brief 1 when the walk has stopped at the end of its list, not for room: no triangle left
    in the current strip and no strip after it. */
SHZ_INLINE int ksma_mesh_walk_done_(const ksma_strips_t *s) SHZ_NOEXCEPT {
    return s->next >= s->strip_end && s->strip_end >= s->end;
}

/** \brief Move budget held back into the walk, up to KSMA_MESH_WALK_MOST above its reserve.
    Returns 0 when nothing could be moved: nothing held back, or the walk already full. */
SHZ_INLINE int ksma_mesh_walk_top_up_(ksma_strips_t *s, uint32_t *held) SHZ_NOEXCEPT {
    const uint32_t top = s->reserve + KSMA_MESH_WALK_MOST;
    uint32_t move;

    if (*held == 0u || s->budget >= top) {
        return 0;
    }
    move = top - s->budget;
    if (move > *held) {
        move = *held;
    }
    s->budget += move;
    *held -= move;
    return 1;
}

/** \brief Copies a polygon header, eight words, as eight plain stores. A loop here would be
    turned into a call to memcpy. */
SHZ_INLINE void ksma_mesh_copy_hdr_(shz_alias_uint32_t *d, const uint32_t *s) SHZ_NOEXCEPT {
    d[0] = s[0];
    d[1] = s[1];
    d[2] = s[2];
    d[3] = s[3];
    d[4] = s[4];
    d[5] = s[5];
    d[6] = s[6];
    d[7] = s[7];
}

/** \brief Send the mesh's header to `a` (ring: the store queues, toggled first; otherwise RAM,
    stepped after), its eight words as they are. Returns the next address. */
SHZ_INLINE uintptr_t ksma_mesh_put_hdr_(const uint32_t *hdr, uintptr_t a,
                                        int ring) SHZ_NOEXCEPT {
    shz_alias_uint32_t *o;

    if (ring) {
        a ^= 32u;
    }
    o = (shz_alias_uint32_t *)a;
    ksma_mesh_copy_hdr_(o, hdr);
    if (ring) {
        KSMA_STRIPS_SQ_FLUSH_(o);
    } else {
        a += 32u;
    }
    return a;
}

/** \brief The view as ksma_project_vertices takes it, with the guard band's slopes as its four
    side slopes, so a vertex's side codes say where it lies against the guard band. */
SHZ_INLINE void ksma_mesh_view4_(ksma_view4_t *v4, const ksma_mesh_view_t *view) SHZ_NOEXCEPT {
    v4->y_hi = view->clip.gky;
    v4->y_lo = -view->clip.gky;
    v4->x_hi = view->clip.gkx;
    v4->x_lo = -view->clip.gkx;
    v4->depth_base = 0.0f;
    v4->centre_y = view->cy;
    v4->centre_x = view->cx;
    v4->near_z = view->clip.near_z;
    v4->focal = view->sx;
    v4->depth_scale = view->zs;
}

/** \brief The walk's fields that come from the view and the scratch. */
SHZ_INLINE void ksma_mesh_walk_set_(ksma_strips_t *s, const ksma_mesh_t *mesh,
                                    const ksma_mesh_view_t *view,
                                    const ksma_mesh_scratch_t *scratch) SHZ_NOEXCEPT {
    s->xf = scratch->xf;
    s->codes = scratch->codes;
    s->argb = scratch->argb;
    s->oargb = view->oargb;
    s->sx = view->sx;
    s->sy = view->sy;
    s->cx = view->cx;
    s->cy = view->cy;
    s->zs = view->zs;
    s->reject_mask = KSMA_PROJECT_NEAR | KSMA_PROJECT_X_LO | KSMA_PROJECT_X_HI
                     | KSMA_PROJECT_Y_LO | KSMA_PROJECT_Y_HI;
    s->clip_mask = KSMA_PROJECT_NEAR;
    s->cull = (mesh->flags & KSMA_MESH_FLAG_CPU_CULL) ? 1u : 0u;
}

/** \brief The clipping path: every record projected into the scratch with the guard band's
    slopes, then the strip walk, each triangle that crosses the near plane clipped and sent
    whole. A triangle wholly past the near plane or wholly outside one guard plane is dropped.
    By default no facing test: the header's cull mode lets the tile accelerator drop back
    faces, as on the fast path. A mesh set with ksma_mesh_set_clip(mesh, hdr, 1) is tested on
    the CPU and its back faces are not sent. The budget must be at least
    ksma_mesh_fallback_need. Returns the next address and takes the vertices sent off *budget.

    The walk is given the 6 per triangle of ksma_mesh_fallback_need over its reserve, at most
    KSMA_MESH_WALK_MOST at a time; the rest is held back and topped up when the walk stops
    for room or a clip does not fit, as ksma_strips_near_clip's "Drawing without holes" says.
    By the bound, the walk never runs out. If it ever did, every build stops the walk there,
    with the mesh drawn in part and no write past *budget, and *whole is set to 0 (a debug
    build also fails an assert); otherwise *whole is 1. The scratch must hold vtx_count
    records: ksma_mesh_draw_to_ checks it first. */
SHZ_INLINE uintptr_t ksma_mesh_fallback_(const ksma_mesh_t *mesh, const ksma_mesh_view_t *view,
                                         const ksma_mesh_scratch_t *scratch, uintptr_t a,
                                         int ring, uint32_t *budget, int *whole) SHZ_NOEXCEPT {
    const uint32_t pool = ksma_mesh_fallback_need(mesh);
    uint32_t held = pool - KSMA_MESH_WALK_RESERVE;
    int out_of_room = 0;
    ksma_view4_t v4;
    ksma_strips_t s;

    assert(mesh->vtx_count <= scratch->cap);
    assert(*budget >= pool);
    ksma_mesh_view4_(&v4, view);
    ksma_project_vertices(scratch->xf, scratch->codes, scratch->argb, mesh->vtx,
                          sizeof(ksma_mesh_vtx_t), mesh->vtx_count, &v4, 1, 0);
    ksma_mesh_walk_set_(&s, mesh, view, scratch);
    ksma_strips_begin(&s, mesh->strips, mesh->strips_len, KSMA_MESH_WALK_RESERVE,
                      KSMA_MESH_WALK_RESERVE);
    ksma_mesh_walk_top_up_(&s, &held);
    while (!out_of_room) {
        uint32_t spent;
        int handed_back;

        if (ring) {
            uint32_t sq = (uint32_t)a;

            handed_back = ksma_strips_send(&s, &sq);
            a = sq;
        } else {
            void *dst = (void *)a;

            handed_back = ksma_strips_capture(&s, &dst);
            a = (uintptr_t)dst;
        }
        if (handed_back) {
            spent = ksma_strips_near_clip(&s, &a, ring, view->clip.near_z);
            while (spent == KSMA_STRIPS_NEAR_NO_ROOM && ksma_mesh_walk_top_up_(&s, &held)) {
                spent = ksma_strips_near_clip(&s, &a, ring, view->clip.near_z);
            }
            if (spent == KSMA_STRIPS_NEAR_NO_ROOM) {
                out_of_room = 1;
            } else {
                s.budget -= spent;
            }
        } else if (ksma_mesh_walk_done_(&s)) {
            break;
        } else {
            out_of_room = !ksma_mesh_walk_top_up_(&s, &held);
        }
    }
    assert(!out_of_room);
    *budget -= pool - (s.budget + held);
    *whole = !out_of_room;
    return a;
}

/** \brief Check that both store queues point at the tile accelerator, as ksma_sqsend_begin
    does: a debug build on the SH-4 only, and not with KSMA_SQSEND_NO_QACR_CHECK (the
    interpreter tests, which cannot read the registers). */
SHZ_INLINE void ksma_mesh_check_queues_(void) SHZ_NOEXCEPT {
#if KSMA_SH4 && !defined(NDEBUG) && !defined(KSMA_SQSEND_NO_QACR_CHECK)
    assert((*(volatile uint32_t *)(uintptr_t)0xff000038u & 0x1cu) == 0x10u);
    assert((*(volatile uint32_t *)(uintptr_t)0xff00003cu & 0x1cu) == 0x10u);
#endif
}

/** \brief ksma_mesh_draw_with to any address: ring 1 the store queues, ring 0 RAM, one vertex
    after another (the host test reads what was sent). */
SHZ_INLINE int ksma_mesh_draw_to_(const ksma_mesh_t *mesh, const ksma_mesh_view_t *view,
                                  const ksma_mesh_scratch_t *scratch, uintptr_t *addr, int ring,
                                  uint32_t *budget, int how) SHZ_NOEXCEPT {
    int path;
    int whole = 1;
    uintptr_t a = *addr;

    if (!ksma_mesh_counts_ok_(mesh)) {
        return KSMA_MESH_REFUSED;
    }
    if (KSMA_MESH_PREF_HEAD) {
        ksma_mesh_pref_head_(mesh);
    }
    path = ksma_mesh_classify(mesh, view, view->scale);
    if (path == KSMA_MESH_CULLED) {
        return KSMA_MESH_CULLED;
    }
    if (path == KSMA_MESH_FAST && how == KSMA_MESH_DRAW_FALLBACK) {
        path = KSMA_MESH_CLIPPED;
    }
    if (path == KSMA_MESH_FAST) {
        if (*budget < mesh->send_count) {
            return KSMA_MESH_NO_ROOM;
        }
        a = ksma_mesh_put_hdr_(mesh->hdr, a, ring);
        if (ring) {
            ksma_mesh_send(mesh, view, &a);
        } else {
            ksma_mesh_send_c(mesh, view, &a, 0);
        }
        *budget -= mesh->send_count;
    } else {
        if (scratch == NULL || mesh->vtx_count > scratch->cap) {
            return KSMA_MESH_REFUSED;
        }
        if (*budget < ksma_mesh_fallback_need(mesh)) {
            return KSMA_MESH_NO_ROOM;
        }
        a = ksma_mesh_put_hdr_(mesh->hdr_clip ? mesh->hdr_clip : mesh->hdr, a, ring);
        a = ksma_mesh_fallback_(mesh, view, scratch, a, ring, budget, &whole);
    }
    *addr = a;
    return whole ? path : KSMA_MESH_REFUSED;
}

/** \brief Draw one baked mesh: ksma_mesh_draw, with `how` choosing the path.
    KSMA_MESH_DRAW_FALLBACK sends a mesh the sphere test calls FAST by the clipping path, so one
    mesh can be sent both ways and the two compared. */
SHZ_INLINE int ksma_mesh_draw_with(const ksma_mesh_t *mesh, const ksma_mesh_view_t *view,
                                   const ksma_mesh_scratch_t *scratch, uint32_t *sq,
                                   uint32_t *budget, int how) SHZ_NOEXCEPT {
    uintptr_t a = *sq;
    int path;

    KSMA_ASSERT_ALIGNED(a, 32);
    ksma_mesh_check_queues_();
    path = ksma_mesh_draw_to_(mesh, view, scratch, &a, 1, budget, how);
    *sq = (uint32_t)a;
    return path;
}

/** \brief Draw one baked mesh with the matrix in XMTRX (model to view space).
    Call inside pvr_list_begin() .. pvr_list_finish() of a direct list, never a vertex-DMA list:
    `sq` is the store-queue address (&pvr_dr_addr), read and written back. The view has been
    through ksma_mesh_view_set. `budget` holds the vertices the list has room for; the call
    takes off what it sends (the header is not counted).

    The call runs the sphere test (ksma_mesh_classify with the view's scale), then:
    - KSMA_MESH_CULLED: nothing sent.
    - KSMA_MESH_FAST: the mesh's header, then ksma_mesh_send. Needs a budget of send_count.
    - KSMA_MESH_CLIPPED: the header (hdr_clip, or hdr when that is NULL), then the clipping
      path: ksma_project_vertices into the scratch with the guard band's slopes, then
      ksma_strips_send, with each triangle that crosses the near plane sent through
      ksma_strips_near_clip. The scratch must hold vtx_count records. Needs a budget of
      ksma_mesh_fallback_need(mesh): 6 vertices for each triangle, the worst case, checked
      before anything is sent. The path usually sends far fewer (about 1 a triangle along a
      strip), so near the end of the budget a clipped mesh can get KSMA_MESH_NO_ROOM although
      what it would send fits. The budget only takes off what was sent.
    - KSMA_MESH_NO_ROOM: the budget is below what the path needs. Nothing is sent and the
      budget is unchanged: start a new list and call again.
    - KSMA_MESH_REFUSED: see its definition. Calling again does not help.

    The store queues: in KallistiOS 2.3, pvr_list_begin takes the store-queue lock (sq_lock)
    and points both queues at the tile accelerator for a direct list, and pvr_list_finish gives
    it back. Older versions take no lock there. This call takes no lock of its own, so it must
    run only between those two calls, and nothing else may touch the store queues meanwhile;
    with an older KallistiOS, that is up to the program. A debug build on the SH-4 checks that
    both queues point at the tile accelerator and that `sq` is on 32; a release build does not.

    No allocation. The clipping path always uses FSRRA, so in the FSRRA build, with no hdr_clip
    and cpu_cull 0, a mesh sends the same words by either path. */
SHZ_INLINE int ksma_mesh_draw(const ksma_mesh_t *mesh, const ksma_mesh_view_t *view,
                              const ksma_mesh_scratch_t *scratch, uint32_t *sq,
                              uint32_t *budget) SHZ_NOEXCEPT {
    return ksma_mesh_draw_with(mesh, view, scratch, sq, budget, KSMA_MESH_DRAW_AUTO);
}

#ifdef __cplusplus
}
#endif

#endif /* KSMA_MESH_H */
