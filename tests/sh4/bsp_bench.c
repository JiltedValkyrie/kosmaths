/* KOSMOS Maths tests: ksma_bsp.h, the loops its modelled cycle figures are made from

   bsp_bench.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Built by sh-elf-gcc with the fast-math flags and run by tests/sh4run/sh4bench: every bench_ function is
   `void f(void *out, const void *in0, const void *in1, size_t count)` on buffers of random floats in [-1, 1).
   An element is one node visited. The tree is one node whose front child is itself, its plane far behind every point, so a
   descent with max_depth = count visits count nodes and stops on the depth limit. For each routine: the routine, its plain C
   form on SH4ZAM's dot product, and the same walk with three scalar multiply-adds a plane, so the table reads before / after.
   The figures are the interpreter's pipeline model (estimated, cache hits assumed), not a console's.
*/

#include <kosmaths/ksma_bsp.h>

#define R SHZ_RESTRICT

static const uint32_t bench_nodes[3] = { 0u, 0xFFFFFFFFu, 0u };
static const float bench_planes[4] = { 0.0f, 0.0f, 1.0f, -1000.0f };   /* z + 1000 > 0: always the front child */

/* the tables through an empty asm: the compiler cannot see their values, so it cannot fold the walk */
#define TABLES const uint32_t *nodes = bench_nodes; const float *planes = bench_planes; __asm__("" : "+r"(nodes), "+r"(planes))

/* the walk the routines replace: one node at a time, the plane's distance as three scalar multiply-adds */
static uint32_t scalar_single(const uint32_t *R nodes, const float *R planes, uint32_t ni, const float *R c, float radius, size_t depth) {
    while (!(ni & 0x80000000u)) {
        const uint32_t *nd;
        const float *pl;
        float dist;
        if (ni >= 1u || depth-- == 0u)
            return 0xFFFFFFFFu;
        nd = nodes + 3u * ni;
        pl = planes + 4u * nd[0];
        dist = pl[0] * c[0] + pl[1] * c[1] + pl[2] * c[2] - pl[3];
        if (dist > -radius && dist < radius)
            break;
        ni = nd[1 + (dist > -radius)];
    }
    return ni;
}

static uint32_t scalar_segment(const uint32_t *R nodes, const float *R planes, uint32_t ni, const float *R p1, const float *R p2, size_t depth) {
    while (!(ni & 0x80000000u)) {
        const uint32_t *nd;
        const float *pl;
        int s1, s2;
        if (ni >= 1u || depth-- == 0u)
            return 0xFFFFFFFFu;
        nd = nodes + 3u * ni;
        pl = planes + 4u * nd[0];
        s1 = pl[0] * p1[0] + pl[1] * p1[1] + pl[2] * p1[2] - pl[3] < 0.0f;
        s2 = pl[0] * p2[0] + pl[1] * p2[1] + pl[2] * p2[2] - pl[3] < 0.0f;
        if (s1 != s2)
            break;
        ni = s1 ? nd[1] : nd[2];
    }
    return ni;
}

/* ---- a sphere: center in0[0..2], radius 0.5 ---- */

void bench_bsp_single(uint32_t *R out, const float *R c, const void *unused, size_t n) {
    (void)unused;
    TABLES;
    out[0] = ksma_bsp_descend_single(nodes, 1u, planes, 1u, 0u, c, 0.5f, (int)n, &out[1]);
}

void bench_bsp_single_c(uint32_t *R out, const float *R c, const void *unused, size_t n) {
    (void)unused;
    TABLES;
    out[0] = ksma_bsp_descend_single_c(nodes, 1u, planes, 1u, 0u, c, 0.5f, (int)n, &out[1]);
}

void bench_bsp_single_scalar(uint32_t *R out, const float *R c, const void *unused, size_t n) {
    (void)unused;
    TABLES;
    out[0] = scalar_single(nodes, planes, 0u, c, 0.5f, n);
}

/* ---- a segment: p1 = in0[0..2], p2 = in0[4..6] ---- */

void bench_bsp_segment(uint32_t *R out, const float *R p, const void *unused, size_t n) {
    (void)unused;
    TABLES;
    out[0] = ksma_bsp_descend_segment(nodes, 1u, planes, 1u, 0u, p, p + 4, (int)n, &out[1]);
}

void bench_bsp_segment_c(uint32_t *R out, const float *R p, const void *unused, size_t n) {
    (void)unused;
    TABLES;
    out[0] = ksma_bsp_descend_segment_c(nodes, 1u, planes, 1u, 0u, p, p + 4, (int)n, &out[1]);
}

void bench_bsp_segment_scalar(uint32_t *R out, const float *R p, const void *unused, size_t n) {
    (void)unused;
    TABLES;
    out[0] = scalar_segment(nodes, planes, 0u, p, p + 4, n);
}
