/* KOSMOS Maths tests: ksma_bsp.h on the host (SH4ZAM's software back end)

   bsp_test.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM
*/

#include <kosmaths/ksma_bsp.h>

#include "ksma_test.h"

#define BOUND 4.76837158203125e-07   /* 2^-21 */

static double exact_dist(const float pl[4], const float p[3], double *pmax) {
    const double t[4] = { (double)pl[0] * p[0], (double)pl[1] * p[1], (double)pl[2] * p[2], -(double)pl[3] };
    int k;
    *pmax = 0.0;
    for (k = 0; k < 4; k++) if (fabs(t[k]) > *pmax) *pmax = fabs(t[k]);
    return t[0] + t[1] + t[2] + t[3];
}

static void random_plane(float pl[4], float reach) {
    float n[3], len;
    do {
        n[0] = t_frand(-1, 1); n[1] = t_frand(-1, 1); n[2] = t_frand(-1, 1);
        len = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    } while (len < 0.1f);
    pl[0] = n[0] / len; pl[1] = n[1] / len; pl[2] = n[2] / len;
    pl[3] = t_frand(-reach, reach);
}

static uint32_t exact_descend(const uint32_t *nodes, uint32_t nc, const float *planes, uint32_t pc,
                              uint32_t ni, const float c[3], float r, int max_depth, int *near_band) {
    int d = 0;
    *near_band = 0;
    while (!(ni & 0x80000000u)) {
        const uint32_t *nd;
        const float *pl;
        double pm, e, tol;
        if (ni >= nc || d++ >= max_depth) return 0xFFFFFFFFu;
        nd = nodes + 3u * (size_t)ni;
        if (nd[0] >= pc) return 0xFFFFFFFFu;
        pl = planes + 4u * (size_t)nd[0];
        e = exact_dist(pl, c, &pm);
        tol = (pm + fabs(e)) * BOUND;
        if (fabs(fabs(e) - (double)r) <= tol) *near_band = 1;
        if (e > -(double)r && e < (double)r) return ni;
        ni = nd[1 + (e > -(double)r)];
    }
    return ni;
}

static uint32_t exact_descend_segment(const uint32_t *nodes, uint32_t nc, const float *planes, uint32_t pc,
                                      uint32_t ni, const float p1[3], const float p2[3], int max_depth, int *near_band) {
    int d = 0;
    *near_band = 0;
    while (!(ni & 0x80000000u)) {
        const uint32_t *nd;
        const float *pl;
        double pm1, pm2, e1, e2, tol1, tol2;
        int s1, s2;
        if (ni >= nc || d++ >= max_depth) return 0xFFFFFFFFu;
        nd = nodes + 3u * (size_t)ni;
        if (nd[0] >= pc) return 0xFFFFFFFFu;
        pl = planes + 4u * (size_t)nd[0];
        e1 = exact_dist(pl, p1, &pm1);
        e2 = exact_dist(pl, p2, &pm2);
        tol1 = (pm1 + fabs(e1)) * BOUND;
        tol2 = (pm2 + fabs(e2)) * BOUND;
        if (fabs(e1) <= tol1 || fabs(e2) <= tol2) *near_band = 1;
        s1 = e1 < 0.0;
        s2 = e2 < 0.0;
        if (s1 != s2) return ni;
        ni = s1 ? nd[1] : nd[2];
    }
    return ni;
}

int main(void) {
    enum { NODES = 63, PLANES = 63 };
    uint32_t nodes[NODES * 3];
    float planes[PLANES * 4];
    int i, trial;

    for (i = 0; i < NODES; i++) {
        uint32_t left = (uint32_t)(2 * i + 1);
        uint32_t right = (uint32_t)(2 * i + 2);
        nodes[3 * i + 0] = (uint32_t)i;
        nodes[3 * i + 1] = left < NODES ? left : (0x80000000u | (uint32_t)(i & 15));
        nodes[3 * i + 2] = right < NODES ? right : ((i & 3) == 0 ? 0xFFFFFFFFu : (0x80000000u | (uint32_t)((i + 1) & 15)));
    }
    for (i = 0; i < PLANES; i++) random_plane(planes + 4 * i, 20.0f);

    /* Leaf on entry, solid on entry, out-of-bounds, depth limit */
    {
        float c[3] = { 0.0f, 0.0f, 0.0f };
        uint32_t vis = 99u;
        T_CHECK(ksma_bsp_descend_single(nodes, NODES, planes, PLANES, 0x80000005u, c, 0.25f, 128, &vis) == 0x80000005u && vis == 0u,
                "leaf on entry");
        T_CHECK(ksma_bsp_descend_single(nodes, NODES, planes, PLANES, 0xFFFFFFFFu, c, 0.25f, 128, &vis) == 0xFFFFFFFFu && vis == 0u,
                "solid on entry");
        T_CHECK(ksma_bsp_descend_single(nodes, NODES, planes, PLANES, NODES, c, 0.25f, 128, &vis) == 0xFFFFFFFFu && vis == 0u,
                "oob node");
        T_CHECK(ksma_bsp_descend_single(nodes, NODES, planes, PLANES, 0u, c, 0.25f, 0, &vis) == 0xFFFFFFFFu && vis == 0u,
                "zero depth");
    }

    for (trial = 0; trial < 20000; trial++) {
        float c[3] = { t_frand(-30, 30), t_frand(-30, 30), t_frand(-30, 30) };
        float r = t_frand(0.05f, 2.0f);
        uint32_t vis = 0u;
        int near_band = 0;
        uint32_t got = ksma_bsp_descend_single(nodes, NODES, planes, PLANES, 0u, c, r, 128, &vis);
        uint32_t ref = exact_descend(nodes, NODES, planes, PLANES, 0u, c, r, 128, &near_band);
        T_CHECK(got == ref || near_band, "trial %d: got %x ref %x outside error bound", trial, (unsigned)got, (unsigned)ref);
        T_CHECK(vis <= 6u, "trial %d: visited %u > tree depth 6", trial, (unsigned)vis);
    }

    /* Segment descent: edge cases + 20,000 random segments (incl. p2 == p1 point descent) */
    {
        float p[3] = { 0.0f, 0.0f, 0.0f };
        uint32_t vis = 99u;
        T_CHECK(ksma_bsp_descend_segment(nodes, NODES, planes, PLANES, 0x80000005u, p, p, 128, &vis) == 0x80000005u && vis == 0u,
                "seg leaf on entry");
        T_CHECK(ksma_bsp_descend_segment(nodes, NODES, planes, PLANES, 0xFFFFFFFFu, p, p, 128, &vis) == 0xFFFFFFFFu && vis == 0u,
                "seg solid on entry");
        T_CHECK(ksma_bsp_descend_segment(nodes, NODES, planes, PLANES, NODES, p, p, 128, &vis) == 0xFFFFFFFFu && vis == 0u,
                "seg oob node");
        T_CHECK(ksma_bsp_descend_segment(nodes, NODES, planes, PLANES, 0u, p, p, 0, &vis) == 0xFFFFFFFFu && vis == 0u,
                "seg zero depth");
    }
    for (trial = 0; trial < 20000; trial++) {
        float p1[3] = { t_frand(-30, 30), t_frand(-30, 30), t_frand(-30, 30) };
        float p2[3] = { p1[0] + t_frand(-5, 5), p1[1] + t_frand(-5, 5), p1[2] + t_frand(-3, 3) };
        const float *q2 = (trial & 7) == 0 ? p1 : p2;
        uint32_t vis = 0u;
        int near_band = 0;
        uint32_t got = ksma_bsp_descend_segment(nodes, NODES, planes, PLANES, 0u, p1, q2, 128, &vis);
        uint32_t ref = exact_descend_segment(nodes, NODES, planes, PLANES, 0u, p1, q2, 128, &near_band);
        T_CHECK(got == ref || near_band, "seg trial %d: got %x ref %x outside error bound", trial, (unsigned)got, (unsigned)ref);
        T_CHECK(vis <= 6u, "seg trial %d: visited %u > tree depth 6", trial, (unsigned)vis);
    }

    puts("bsp_test OK");
    return 0;
}
