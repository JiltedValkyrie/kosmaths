/* KOSMOS Maths: the bytes a mesh stores in the tile accelerator's vertex buffer, and a budget

   ksma_ta_bytes.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../LICENSE
   Needs: SH4ZAM
*/

/** \file    ksma_ta_bytes.h
    \brief   How many bytes a mesh stores in the frame's vertex buffer when it is sent to the
             tile accelerator (TA), and a per-frame budget built on that count, so a frame
             never asks the buffer for more than it holds.

    The TA cuts every strip into pieces of at most the polygon header's strip length in
    triangles. Each piece stores its header words (12 bytes) and its own vertices, the piece's
    triangles plus two, so neighbouring pieces repeat two vertices. With strip length 6 a long
    textured strip stores 34 bytes a triangle; with pieces of two it stores 54.

    When the vertex buffer fills, the TA stops working until the PVR is reset. So each mesh is
    charged what it can store before it is sent, and a mesh that does not fit is left out of
    that frame. Two counts cover the two ways ksma_mesh_draw (ksma_mesh.h) can send a mesh:
      ksma_mesh_ta_bytes       the fast path, exact, for strip length 6
      ksma_mesh_ta_clip_bytes  the clipping path's worst case: KSMA_MESH_TRI_MOST vertices for
                               each triangle, as pieces of one triangle
    Work both out once at load time. Each frame, ksma_ta_budget_start, then
    ksma_ta_budget_take before each fast-path mesh is sent. For a clipped mesh, pre-check with
    ksma_ta_budget_fits against ksma_mesh_ta_clip_bytes so the buffer never fills, then call
    ksma_ta_budget_charge_clip with the vertex count actually emitted so bytes reserved for
    dropped or culled faces stay available to later meshes. Send meshes nearest first, so the
    meshes the near plane cuts, which are near, are charged before the budget runs low.

    Plain integer C: no SH-4 code and no KallistiOS. tests/host/ta_bytes_test.c checks it.

    Version: v0.1
    The effect: nothing on screen by itself. A frame that never overfills the vertex buffer.
    Use it for: any scene whose meshes together could fill the vertex buffer.
*/

#ifndef KSMA_TA_BYTES_H
#define KSMA_TA_BYTES_H

#include <stdint.h>
#include "ksma_mesh.h"   /* ksma_mesh_t, KSMA_MESH_STRIP_MIN, KSMA_MESH_TRI_MOST */

#ifdef __cplusplus
extern "C" {
#endif

/** \brief Triangles in one piece with the header's group bit set and strip length 6. */
#define KSMA_TA_PIECE_TRIS       6u

/** \brief Vertices each piece holds beyond its triangles: the two that start a strip. */
#define KSMA_TA_PIECE_EXTRA_VERTS 2u

/** \brief Bytes the TA stores for each piece's header words (ISP/TSP, TSP, texture). */
#define KSMA_TA_PIECE_HDR_BYTES  12u

/** \brief Vertices in a piece of one triangle. */
#define KSMA_TA_TRI_VERTS        3u

/** \brief Bytes the TA stores for one textured vertex: x, y, z, u, v and one colour word. */
#define KSMA_TA_VTX_TEXTURED     24u

/** \brief Bytes for one vertex with 16-bit u and v (the header's 16-bit UV format). */
#define KSMA_TA_VTX_UV16         20u

/** \brief Bytes for one untextured vertex: x, y, z and one colour word. */
#define KSMA_TA_VTX_PLAIN        16u

/** \brief Vertex buffer bytes to keep back for the background polygon and end-of-list words. */
#define KSMA_TA_SLACK_BYTES      (64u * 1024u)

/** \brief The answer for a strip list or mesh that is not well formed. It never fits a
    budget. */
#define KSMA_TA_BAD              0xffffffffu

/** \brief The frame's vertex buffer bytes still free. */
typedef struct {
    uint32_t left;
} ksma_ta_budget_t;

/** \brief Clamps a 64-bit count to 32 bits, with KSMA_TA_BAD for anything that does not fit. */
SHZ_FORCE_INLINE uint32_t ksma_ta_clamp_(uint64_t bytes) SHZ_NOEXCEPT {
    return bytes >= KSMA_TA_BAD ? KSMA_TA_BAD : (uint32_t)bytes;
}

/** \brief Bytes the TA stores for one strip of n vertices, cut into pieces of six triangles.
    0 for n below KSMA_MESH_STRIP_MIN. */
SHZ_INLINE uint32_t ksma_ta_strip_bytes(uint32_t n, uint32_t vtx_bytes) SHZ_NOEXCEPT {
    uint32_t tris;
    uint32_t pieces;

    if (n < KSMA_MESH_STRIP_MIN) {
        return 0u;
    }
    tris = n - KSMA_TA_PIECE_EXTRA_VERTS;
    pieces = (tris + KSMA_TA_PIECE_TRIS - 1u) / KSMA_TA_PIECE_TRIS;
    return KSMA_TA_PIECE_HDR_BYTES * pieces
           + vtx_bytes * (tris + KSMA_TA_PIECE_EXTRA_VERTS * pieces);
}

/** \brief Bytes the TA stores for a whole strip list: a vertex count n, then n indices, again
    and again (ksma_mesh_t's strips and strips_len). KSMA_TA_BAD when a strip is shorter than
    KSMA_MESH_STRIP_MIN or runs past len. Load time. */
SHZ_INLINE uint32_t ksma_ta_strips_bytes(const uint16_t *list, uint32_t len,
                                         uint32_t vtx_bytes) SHZ_NOEXCEPT {
    uint64_t bytes = 0u;
    uint32_t at = 0u;

    while (at < len) {
        const uint32_t n = list[at];

        /* The count word takes one entry, so at most len - at - 1 indices follow it. */
        if (n < KSMA_MESH_STRIP_MIN || n > len - at - 1u) {
            return KSMA_TA_BAD;
        }
        bytes += ksma_ta_strip_bytes(n, vtx_bytes);
        at += n + 1u;
    }
    return ksma_ta_clamp_(bytes);
}

/** \brief Bytes a strip-ordered mesh stores on ksma_mesh_draw's fast path. Load time. */
/* kosmos:node
   id: ksma.ta.mesh_bytes
   title: TA mesh bytes
   call: ksma_mesh_ta_bytes
   stage: pure
   arg: mesh runtime
   arg: vtx_bytes int "Vertex bytes" min=16 max=32 default=KSMA_TA_VTX_TEXTURED
   out: return int "TA bytes"
   see: README.md
*/
SHZ_INLINE uint32_t ksma_mesh_ta_bytes(const ksma_mesh_t *mesh,
                                       uint32_t vtx_bytes) SHZ_NOEXCEPT {
    return ksma_ta_strips_bytes(mesh->strips, mesh->strips_len, vtx_bytes);
}

/** \brief The most a mesh can store on ksma_mesh_draw's clipping path: KSMA_MESH_TRI_MOST
    vertices for each triangle of its strip list, as pieces of one triangle. Load time. */
/* kosmos:node
   id: ksma.ta.mesh_clip_bytes
   title: TA mesh clip bytes
   call: ksma_mesh_ta_clip_bytes
   stage: pure
   arg: mesh runtime
   arg: vtx_bytes int "Vertex bytes" min=16 max=32 default=KSMA_TA_VTX_TEXTURED
   out: return int "Worst-case TA bytes"
   see: README.md
*/
SHZ_INLINE uint32_t ksma_mesh_ta_clip_bytes(const ksma_mesh_t *mesh,
                                            uint32_t vtx_bytes) SHZ_NOEXCEPT {
    const uint64_t pieces_per_tri = KSMA_MESH_TRI_MOST / KSMA_TA_TRI_VERTS;
    const uint64_t per_tri = (uint64_t)KSMA_MESH_TRI_MOST * vtx_bytes
                             + pieces_per_tri * KSMA_TA_PIECE_HDR_BYTES;
    uint64_t tris;

    if (mesh->send_count < 2u * (uint64_t)mesh->strip_count) {
        return KSMA_TA_BAD;
    }
    tris = (uint64_t)mesh->send_count - 2u * (uint64_t)mesh->strip_count;
    return ksma_ta_clamp_(tris * per_tri);
}

/** \brief Starts a frame's budget: the vertex buffer's size (pvr_init_params_t's
    vertex_buf_size) less `reserve`. Pass KSMA_TA_SLACK_BYTES, plus the bytes of anything
    else the frame sends outside the budget. */
/* kosmos:node
   id: ksma.ta.budget_start
   title: TA budget start
   call: ksma_ta_budget_start
   stage: frame
   arg: b runtime
   arg: vertex_buf_bytes int "Vertex buffer bytes" min=0 default=1048576
   arg: reserve int "Reserve bytes" min=0 default=KSMA_TA_SLACK_BYTES
   see: README.md
*/
SHZ_INLINE void ksma_ta_budget_start(ksma_ta_budget_t *b, uint32_t vertex_buf_bytes,
                                     uint32_t reserve) SHZ_NOEXCEPT {
    b->left = vertex_buf_bytes > reserve ? vertex_buf_bytes - reserve : 0u;
}

/** \brief Charges `bytes` and returns 1 when they fit; returns 0 and charges nothing when they
    do not, and the mesh is left out of the frame. */
/* kosmos:node
   id: ksma.ta.budget_take
   title: TA budget take
   call: ksma_ta_budget_take
   stage: step
   arg: b runtime
   arg: bytes int "Bytes" min=0 default=0
   out: return bool "Fits"
   see: README.md
*/
SHZ_INLINE int ksma_ta_budget_take(ksma_ta_budget_t *b, uint32_t bytes) SHZ_NOEXCEPT {
    if (bytes > b->left) {
        return 0;
    }
    b->left -= bytes;
    return 1;
}

/** \brief Upper bound on TA vertex-buffer bytes stored for `emitted_verts` emitted by the
    clipping path (worst case: every three vertices form a separate one-triangle piece with its
    own 12-byte header). Textured vertices bound at 28 bytes a vertex; plain at 20. */
SHZ_INLINE uint32_t ksma_ta_emitted_bytes(uint32_t emitted_verts,
                                          uint32_t vtx_bytes) SHZ_NOEXCEPT {
    uint64_t pieces;
    uint64_t bytes;

    if (emitted_verts == 0u) {
        return 0u;
    }
    pieces = ((uint64_t)emitted_verts + KSMA_TA_TRI_VERTS - 1u) / KSMA_TA_TRI_VERTS;
    bytes = (uint64_t)emitted_verts * vtx_bytes + pieces * KSMA_TA_PIECE_HDR_BYTES;
    return ksma_ta_clamp_(bytes);
}

/** \brief Returns 1 when `bytes` is valid and fits in `b` without charging it. */
SHZ_INLINE int ksma_ta_budget_fits(const ksma_ta_budget_t *b, uint32_t bytes) SHZ_NOEXCEPT {
    return bytes != KSMA_TA_BAD && bytes <= b->left ? 1 : 0;
}

/** \brief Charges a clipped mesh after drawing: takes the smaller of the pre-checked worst
    case `clip_bytes` and the emitted-vertex upper bound so bytes reserved for dropped or
    culled faces stay in `b`. Returns the bytes charged. */
SHZ_INLINE uint32_t ksma_ta_budget_charge_clip(ksma_ta_budget_t *b, uint32_t clip_bytes,
                                               uint32_t emitted_verts,
                                               uint32_t vtx_bytes) SHZ_NOEXCEPT {
    const uint32_t actual = ksma_ta_emitted_bytes(emitted_verts, vtx_bytes);
    const uint32_t charge = actual < clip_bytes ? actual : clip_bytes;

    if (!ksma_ta_budget_take(b, charge)) {
        b->left = 0u;
    }
    return charge;
}

#ifdef __cplusplus
}
#endif

#endif /* KSMA_TA_BYTES_H */
