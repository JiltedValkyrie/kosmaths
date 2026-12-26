/* KOSMOS Maths: a sphere or a segment down a solid-leaf BSP tree

   ksma_bsp.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM
*/

/** \file    ksma_bsp.h
    \brief   Walk a solid-leaf 3D BSP tree down for a sphere or a segment until the query
             straddles a plane, reaches a leaf, or runs out of nodes.

    A collision or ray query against a BSP tree spends most of its nodes on one side of the
    plane: the sphere (or both ends of the segment) lies wholly in front or wholly behind, and
    the walk only picks a child. These routines do that part in one loop and stop at the first
    node where the query is on both sides, so the caller's own code handles the split (both
    children, a clip, a hit) and calls them again for each child it follows.

    The tree. Each node is three uint32_t words { plane_index, back_child, front_child }. A child
    with bit 31 set is a leaf (0xFFFFFFFF is solid); otherwise it is the index of an internal node
    in [0, node_count). Each plane is four floats { a, b, c, d }; a point's signed distance is
    a x + b y + c z - d.

    What they return. The sphere walk (ksma_bsp_descend_single) follows the front child while
    the distance is at least +radius, the back child while it is at most -radius, and stops on
    the first node with -radius < distance < +radius (that node's index is returned). The segment
    walk (ksma_bsp_descend_segment) follows the side both ends are on and stops on the first node
    whose plane separates them; with p2 == p1 it walks a point down to its leaf. Both return a
    leaf (bit 31 set) when they reach one, and 0xFFFFFFFF for a solid leaf, a node or plane index
    out of range, or more than max_depth nodes. out_visited (may be NULL) receives the number of
    nodes evaluated.

    Order: none. Nothing is loaded beforehand; XMTRX is not read or changed. The SH-4 loops use
    fr0 to fr11, which a call does not have to keep, and leave FPSCR as it was.

    Alignment: nodes, planes, center, p1 and p2 on a multiple of 4 (asserted in a debug build).
    Every load is a 32-bit load.

    Error bound: each distance is one inner product of the SH-4's vector unit (FIPR of
    (x, y, z, -1) with the plane); with P the largest of |a x|, |b y|, |c z|, |d| and R the exact
    distance, the error is under (P + |R|) x 2^-21. A sphere whose distance lies within that of
    +radius or -radius, or a segment end within it of the plane, may take the other branch than
    the scalar form would.

    Bit-identical: the SH-4 loop against the C form on the SH-4, YES (the same FIPR, the same
    compares; the check compares return value and node count over 400 random queries in the four flag
    sets). Against scalar multiply-adds, NO: FIPR rounds once where they round three or four
    times. Never use where a scalar plane test must be reproduced bit for bit.

    Where it pays, and where it does not (cycles E a node, cache hits, the same at -O2 and -O3):
    sphere 33 for the scalar walk, 30 for the C form, 36 for the SH-4 loop; segment 41, 36, 41.
    On the SH-4 the dispatch names run the hand-written loop, and the cycle model puts that loop
    slower than the C form (36 against 30 a node for the sphere, 41 against 36 for the segment):
    it checks the next node's index twice and spends five instructions a node on the next node's
    address for a PREF, which a cache hit does not need. The loop is kept for that prefetch, which
    pays only when the next node misses the cache (a tree larger than the cache); the model does
    not see a miss. A timing on a console decides between the two; until then no figure for the
    miss case is given.

    Version: v0.10
    The effect: nothing on screen. The single-sided part of a BSP collision or line query in one
      loop of one FIPR a node.
    Use it for: sphere or segment queries against a large solid-leaf BSP tree, with the split
      nodes handled by the caller.
*/

#ifndef KSMA_BSP_H
#define KSMA_BSP_H

#include "ksma_cdefs.h"

#ifdef __cplusplus
extern "C" {
#endif

/** \brief Software / plain-C reference for ksma_bsp_descend_single(). */
SHZ_INLINE uint32_t ksma_bsp_descend_single_c(
    const uint32_t *SHZ_RESTRICT nodes, uint32_t node_count,
    const float *SHZ_RESTRICT planes, uint32_t plane_count,
    uint32_t ni, const float *SHZ_RESTRICT center, float radius,
    int max_depth, uint32_t *out_visited) SHZ_NOEXCEPT
{
    uint32_t visited = 0u;
    int depth = 0;
    const shz_vec4_t c4 = shz_vec4_init(center[0], center[1], center[2], -1.0f);

    KSMA_ASSERT_ALIGNED(nodes, 4);
    KSMA_ASSERT_ALIGNED(planes, 4);
    KSMA_ASSERT_ALIGNED(center, 4);

    while (!(ni & 0x80000000u)) {
        const uint32_t *nd;
        const float *pl;
        uint32_t pidx;
        float dist;
        int reaches_second, child;

        if (ni >= node_count || depth++ >= max_depth) {
            ni = 0xFFFFFFFFu;
            break;
        }
        visited++;
        nd = nodes + 3u * (size_t)ni;
        pidx = nd[0];
        if (pidx >= plane_count) {
            ni = 0xFFFFFFFFu;
            break;
        }
        pl = planes + 4u * (size_t)pidx;
        dist = shz_vec4_dot(shz_vec4_init(pl[0], pl[1], pl[2], pl[3]), c4);
        reaches_second = dist < radius;
        child = dist > -radius;
        if (child && reaches_second)
            break;
        ni = nd[1 + child];
    }
    if (out_visited)
        *out_visited = visited;
    return ni;
}

#if KSMA_SH4
/** \brief SH-4 FIPR single-sided BSP descent kernel.
    Keeps fv8 = (cx, cy, cz, -1.0f), fr0 = +radius, fr1 = -radius, nodes, and planes
    in registers across the entire single-sided walk, issuing FIPR + PREF per node. */
SHZ_INLINE uint32_t ksma_bsp_descend_single_sh4(
    const uint32_t *SHZ_RESTRICT nodes, uint32_t node_count,
    const float *SHZ_RESTRICT planes, uint32_t plane_count,
    uint32_t ni, const float *SHZ_RESTRICT center, float radius,
    int max_depth, uint32_t *out_visited) SHZ_NOEXCEPT
{
    uint32_t rem, visited = 0u;
    uint32_t t0, t1, t2;

    KSMA_ASSERT_ALIGNED(nodes, 4);
    KSMA_ASSERT_ALIGNED(planes, 4);
    KSMA_ASSERT_ALIGNED(center, 4);

    if (ni & 0x80000000u) {
        if (out_visited)
            *out_visited = 0u;
        return ni;
    }
    if (max_depth <= 0) {
        if (out_visited)
            *out_visited = 0u;
        return 0xFFFFFFFFu;
    }
    rem = (uint32_t)max_depth + 1u;

    __asm__ volatile(
        "fmov.s  @%[c]+, fr8\n\t"
        "fmov.s  @%[c]+, fr9\n\t"
        "fmov.s  @%[c], fr10\n\t"
        "fldi1   fr11\n\t"
        "fneg    fr11\n\t"
        "fmov    %[rp], fr0\n\t"
        "fmov    %[rp], fr1\n\t"
        "fneg    fr1\n\t"
        "1:\n\t"
        "cmp/pz  %[ni]\n\t"
        "bf      9f\n\t"
        "cmp/hs  %[nc], %[ni]\n\t"
        "bt      8f\n\t"
        "dt      %[rem]\n\t"
        "bt      8f\n\t"
        "add     #1, %[vis]\n\t"
        "mov     %[ni], %[t0]\n\t"
        "add     %[t0], %[t0]\n\t"
        "add     %[ni], %[t0]\n\t"
        "shll2   %[t0]\n\t"
        "add     %[nd], %[t0]\n\t"
        "mov.l   @%[t0], %[t1]\n\t"
        "cmp/hs  %[pc], %[t1]\n\t"
        "bt      8f\n\t"
        "shll2   %[t1]\n\t"
        "shll2   %[t1]\n\t"
        "add     %[pl], %[t1]\n\t"
        "fmov.s  @%[t1]+, fr4\n\t"
        "fmov.s  @%[t1]+, fr5\n\t"
        "fmov.s  @%[t1]+, fr6\n\t"
        "fmov.s  @%[t1], fr7\n\t"
        "fipr    fv8, fv4\n\t"
        "fcmp/gt fr7, fr0\n\t"
        "bf.s    2f\n\t"
        "mov.l   @(8, %[t0]), %[t2]\n\t"
        "fcmp/gt fr1, fr7\n\t"
        "bt      9f\n\t"
        "mov.l   @(4, %[t0]), %[t2]\n\t"
        "2:\n\t"
        "mov     %[t2], %[ni]\n\t"
        "cmp/pz  %[ni]\n\t"
        "bf      9f\n\t"
        "cmp/hs  %[nc], %[ni]\n\t"
        "bt      8f\n\t"
        "mov     %[ni], %[t1]\n\t"
        "add     %[t1], %[t1]\n\t"
        "add     %[ni], %[t1]\n\t"
        "shll2   %[t1]\n\t"
        "add     %[nd], %[t1]\n\t"
        "pref    @%[t1]\n\t"
        "bra     1b\n\t"
        "nop\n\t"
        "8:\n\t"
        "mov     #-1, %[ni]\n\t"
        "9:\n\t"
        : [ni] "+r" (ni), [rem] "+r" (rem), [vis] "+r" (visited), [c] "+r" (center),
          [t0] "=&r" (t0), [t1] "=&r" (t1), [t2] "=&r" (t2)
        : [nd] "r" (nodes), [nc] "r" (node_count), [pl] "r" (planes), [pc] "r" (plane_count),
          [rp] "f" (radius)
        : "fr0", "fr1", "fr4", "fr5", "fr6", "fr7", "fr8", "fr9", "fr10", "fr11", "t"
    );
    if (out_visited)
        *out_visited = visited;
    return ni;
}
#endif

/** \brief Descend single-sided nodes of a 3D BSP tree for a sphere (center, radius).
    Stops and returns the first split node (-radius < dist < +radius), a leaf (bit 31 set),
    or 0xFFFFFFFF on solid / out-of-bounds / depth limit. */
/* kosmos:node
   id: ksma.bsp.descend_single
   title: BSP descend sphere
   call: ksma_bsp_descend_single
   stage: pure
   arg: nodes runtime
   arg: node_count int "Node count" default=0
   arg: planes runtime
   arg: plane_count int "Plane count" default=0
   arg: ni int "Start node" default=0
   arg: center runtime
   arg: radius float "Radius" min=0 max=100 default=1 unit=m
   arg: max_depth int "Max depth" default=32
   out: out_visited int "Visited"
   out: return int "Node or leaf"
*/
SHZ_INLINE uint32_t ksma_bsp_descend_single(
    const uint32_t *SHZ_RESTRICT nodes, uint32_t node_count,
    const float *SHZ_RESTRICT planes, uint32_t plane_count,
    uint32_t ni, const float *SHZ_RESTRICT center, float radius,
    int max_depth, uint32_t *out_visited) SHZ_NOEXCEPT
{
#if KSMA_SH4
    return ksma_bsp_descend_single_sh4(nodes, node_count, planes, plane_count, ni, center, radius, max_depth, out_visited);
#else
    return ksma_bsp_descend_single_c(nodes, node_count, planes, plane_count, ni, center, radius, max_depth, out_visited);
#endif
}

/** \brief Software / plain-C reference for ksma_bsp_descend_segment().
    Descends single-sided nodes of a 3D BSP tree for segment [p1, p2] (or a single point when p2 == p1).
    Stops and returns the first split node (d1 < 0) != (d2 < 0), a leaf (bit 31 set),
    or 0xFFFFFFFF on solid / out-of-bounds / depth limit.
    Error bound on SH-4: (P + |R|) * 2^-21 (4 ulp at 1.0) per endpoint from FIPR; not bit-identical to scalar FMAs. */
SHZ_INLINE uint32_t ksma_bsp_descend_segment_c(
    const uint32_t *SHZ_RESTRICT nodes, uint32_t node_count,
    const float *SHZ_RESTRICT planes, uint32_t plane_count,
    uint32_t ni, const float *p1, const float *p2,
    int max_depth, uint32_t *out_visited) SHZ_NOEXCEPT
{
    uint32_t visited = 0u;
    int depth = 0;
    const shz_vec4_t v1 = shz_vec4_init(p1[0], p1[1], p1[2], -1.0f);
    const shz_vec4_t v2 = shz_vec4_init(p2[0], p2[1], p2[2], -1.0f);

    KSMA_ASSERT_ALIGNED(nodes, 4);
    KSMA_ASSERT_ALIGNED(planes, 4);
    KSMA_ASSERT_ALIGNED(p1, 4);
    KSMA_ASSERT_ALIGNED(p2, 4);

    while (!(ni & 0x80000000u)) {
        const uint32_t *nd;
        const float *pl;
        uint32_t pidx;
        shz_vec4_t pv;
        float d1, d2;
        int s1, s2;

        if (ni >= node_count || depth++ >= max_depth) {
            ni = 0xFFFFFFFFu;
            break;
        }
        visited++;
        nd = nodes + 3u * (size_t)ni;
        pidx = nd[0];
        if (pidx >= plane_count) {
            ni = 0xFFFFFFFFu;
            break;
        }
        pl = planes + 4u * (size_t)pidx;
        pv = shz_vec4_init(pl[0], pl[1], pl[2], pl[3]);
        d1 = shz_vec4_dot(pv, v1);
        d2 = shz_vec4_dot(pv, v2);
        s1 = d1 < 0.0f;
        s2 = d2 < 0.0f;
        if (s1 != s2)
            break;
        ni = s1 ? nd[1] : nd[2];
    }
    if (out_visited)
        *out_visited = visited;
    return ni;
}

#if KSMA_SH4
/** \brief SH-4 FIPR single-sided BSP segment descent kernel.
    Keeps fv8 = (p1x, p1y, p1z, -1.0f) and fv0 = (p2x, p2y, p2z, -1.0f) in caller-saved FPU
    registers across the entire single-sided walk, issuing 2x FIPR + PREF per node.
    XMTRX untouched, 0 fpscr changes, 4-byte aligned loads only. */
SHZ_INLINE uint32_t ksma_bsp_descend_segment_sh4(
    const uint32_t *SHZ_RESTRICT nodes, uint32_t node_count,
    const float *SHZ_RESTRICT planes, uint32_t plane_count,
    uint32_t ni, const float *p1, const float *p2,
    int max_depth, uint32_t *out_visited) SHZ_NOEXCEPT
{
    uint32_t rem, visited = 0u;
    uint32_t t0, t1, t2;

    KSMA_ASSERT_ALIGNED(nodes, 4);
    KSMA_ASSERT_ALIGNED(planes, 4);
    KSMA_ASSERT_ALIGNED(p1, 4);
    KSMA_ASSERT_ALIGNED(p2, 4);

    if (ni & 0x80000000u) {
        if (out_visited)
            *out_visited = 0u;
        return ni;
    }
    if (max_depth <= 0) {
        if (out_visited)
            *out_visited = 0u;
        return 0xFFFFFFFFu;
    }
    rem = (uint32_t)max_depth + 1u;

    __asm__ volatile(
        "fmov.s  @%[p1]+, fr8\n\t"
        "fmov.s  @%[p1]+, fr9\n\t"
        "fmov.s  @%[p1], fr10\n\t"
        "fldi1   fr11\n\t"
        "fneg    fr11\n\t"
        "fmov.s  @%[p2]+, fr0\n\t"
        "fmov.s  @%[p2]+, fr1\n\t"
        "fmov.s  @%[p2], fr2\n\t"
        "fldi1   fr3\n\t"
        "fneg    fr3\n\t"
        "1:\n\t"
        "cmp/pz  %[ni]\n\t"
        "bf      9f\n\t"
        "cmp/hs  %[nc], %[ni]\n\t"
        "bt      8f\n\t"
        "dt      %[rem]\n\t"
        "bt      8f\n\t"
        "add     #1, %[vis]\n\t"
        "mov     %[ni], %[t0]\n\t"
        "add     %[t0], %[t0]\n\t"
        "add     %[ni], %[t0]\n\t"
        "shll2   %[t0]\n\t"
        "add     %[nd], %[t0]\n\t"
        "mov.l   @%[t0], %[t1]\n\t"
        "cmp/hs  %[pc], %[t1]\n\t"
        "bt      8f\n\t"
        "shll2   %[t1]\n\t"
        "shll2   %[t1]\n\t"
        "add     %[pl], %[t1]\n\t"
        "fmov.s  @%[t1]+, fr4\n\t"
        "fmov.s  @%[t1]+, fr5\n\t"
        "fmov.s  @%[t1]+, fr6\n\t"
        "fmov.s  @%[t1], fr7\n\t"
        "fipr    fv4, fv8\n\t"
        "fipr    fv0, fv4\n\t"
        "fldi0   fr4\n\t"
        "fcmp/gt fr11, fr4\n\t"
        "movt    %[t1]\n\t"
        "fcmp/gt fr7, fr4\n\t"
        "movt    %[t2]\n\t"
        "fldi1   fr11\n\t"
        "fneg    fr11\n\t"
        "cmp/eq  %[t1], %[t2]\n\t"
        "bf      9f\n\t"
        "shll2   %[t1]\n\t"
        "sub     %[t1], %[t0]\n\t"
        "mov.l   @(8, %[t0]), %[ni]\n\t"
        "cmp/pz  %[ni]\n\t"
        "bf      9f\n\t"
        "cmp/hs  %[nc], %[ni]\n\t"
        "bt      8f\n\t"
        "mov     %[ni], %[t1]\n\t"
        "add     %[t1], %[t1]\n\t"
        "add     %[ni], %[t1]\n\t"
        "shll2   %[t1]\n\t"
        "add     %[nd], %[t1]\n\t"
        "pref    @%[t1]\n\t"
        "bra     1b\n\t"
        "nop\n\t"
        "8:\n\t"
        "mov     #-1, %[ni]\n\t"
        "9:\n\t"
        : [ni] "+r" (ni), [rem] "+r" (rem), [vis] "+r" (visited),
          [p1] "+r" (p1), [p2] "+r" (p2),
          [t0] "=&r" (t0), [t1] "=&r" (t1), [t2] "=&r" (t2)
        : [nd] "r" (nodes), [nc] "r" (node_count), [pl] "r" (planes), [pc] "r" (plane_count)
        : "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7", "fr8", "fr9", "fr10", "fr11", "t"
    );
    if (out_visited)
        *out_visited = visited;
    return ni;
}
#endif

/** \brief Descend single-sided nodes of a 3D BSP tree for segment [p1, p2] (or point when p2 == p1).
    Stops and returns the first split node (d1 < 0) != (d2 < 0), a leaf (bit 31 set),
    or 0xFFFFFFFF on solid / out-of-bounds / depth limit. */
/* kosmos:node
   id: ksma.bsp.descend_segment
   title: BSP descend segment
   call: ksma_bsp_descend_segment
   stage: pure
   arg: nodes runtime
   arg: node_count int "Node count" default=0
   arg: planes runtime
   arg: plane_count int "Plane count" default=0
   arg: ni int "Start node" default=0
   arg: p1 runtime
   arg: p2 runtime
   arg: max_depth int "Max depth" default=32
   out: out_visited int "Visited"
   out: return int "Node or leaf"
*/
SHZ_INLINE uint32_t ksma_bsp_descend_segment(
    const uint32_t *SHZ_RESTRICT nodes, uint32_t node_count,
    const float *SHZ_RESTRICT planes, uint32_t plane_count,
    uint32_t ni, const float *p1, const float *p2,
    int max_depth, uint32_t *out_visited) SHZ_NOEXCEPT
{
#if KSMA_SH4
    return ksma_bsp_descend_segment_sh4(nodes, node_count, planes, plane_count, ni, p1, p2, max_depth, out_visited);
#else
    return ksma_bsp_descend_segment_c(nodes, node_count, planes, plane_count, ni, p1, p2, max_depth, out_visited);
#endif
}

#ifdef __cplusplus
}
#endif

#endif /* KSMA_BSP_H */
