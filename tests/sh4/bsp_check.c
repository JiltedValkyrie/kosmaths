/* KOSMOS Maths tests: ksma_bsp.h as the SH-4 runs it

   bsp_check.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM
*/

#include <kosmaths/ksma_bsp.h>

#include "bsp_jobs.h"
#include "sh4_check.h"

#define BOUND 4.76837158203125e-07   /* 2^-21 */

static void random_plane(float pl[4], float reach) {
    float n[3], len;
    do {
        n[0] = t_frand(-1, 1); n[1] = t_frand(-1, 1); n[2] = t_frand(-1, 1);
        len = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    } while (len < 0.1f);
    pl[0] = n[0] / len; pl[1] = n[1] / len; pl[2] = n[2] / len;
    pl[3] = t_frand(-reach, reach);
}

int main(int argc, char **argv) {
    enum { NODES = 31, PLANES = 31 };
    uint32_t an, ap, ac, aj;
    uint32_t *nodes;
    float *planes, *center;
    job_bsp_t *j;
    int i, trial;

    const int rc = check_open(argc, argv);
    if (rc) return rc;

    /* Place on weakest alignment (4 mod 8) to verify alignment safety in sh4run */
    an = ram(NODES * 12u + 8u, 8, 4);
    ap = ram(PLANES * 16u + 8u, 8, 4);
    ac = ram(16u, 8, 4);
    uint32_t ac2 = ram(16u, 8, 4);
    aj = ram(sizeof(job_bsp_t), 4, 0);
    nodes = (uint32_t *)host(an, NODES * 12u);
    planes = (float *)host(ap, PLANES * 16u);
    center = (float *)host(ac, 12u);
    float *center2 = (float *)host(ac2, 12u);
    j = (job_bsp_t *)host(aj, sizeof *j);

    for (i = 0; i < NODES; i++) {
        uint32_t left = (uint32_t)(2 * i + 1);
        uint32_t right = (uint32_t)(2 * i + 2);
        nodes[3 * i + 0] = (uint32_t)i;
        nodes[3 * i + 1] = left < NODES ? left : (0x80000000u | (uint32_t)(i & 15));
        nodes[3 * i + 2] = right < NODES ? right : ((i & 3) == 0 ? 0xFFFFFFFFu : (0x80000000u | (uint32_t)((i + 1) & 15)));
    }
    for (i = 0; i < PLANES; i++) random_plane(planes + 4 * i, 15.0f);

    for (trial = 0; trial < 400; trial++) {
        center[0] = t_frand(-20.0f, 20.0f);
        center[1] = t_frand(-20.0f, 20.0f);
        center[2] = t_frand(-20.0f, 20.0f);
        center2[0] = center[0] + t_frand(-4.0f, 4.0f);
        center2[1] = center[1] + t_frand(-4.0f, 4.0f);
        center2[2] = center[2] + t_frand(-2.0f, 2.0f);
        j->nodes = an; j->node_count = NODES;
        j->planes = ap; j->plane_count = PLANES;
        j->ni = (trial == 0) ? 0x80000003u : (trial == 1) ? 0xFFFFFFFFu : (trial == 2) ? NODES : 0u;
        j->center = ac;
        j->center2 = (trial & 7) == 0 ? ac : ac2;   /* exercise p2 == p1 point descent too */
        j->radius = t_frand(0.05f, 1.5f);
        j->max_depth = (trial == 3) ? 0u : 128u;
        j->ret_asm = j->ret_c = j->vis_asm = j->vis_c = 0xdeadbeefu;

        call("_t_bsp_single", aj);
        T_CHECK(j->ret_asm == j->ret_c, "single trial %d: asm=%x c=%x", trial, (unsigned)j->ret_asm, (unsigned)j->ret_c);
        T_CHECK(j->vis_asm == j->vis_c, "single trial %d: vis_asm=%u vis_c=%u", trial, (unsigned)j->vis_asm, (unsigned)j->vis_c);

        /* Second call with different scratch seed */
        {
            uint32_t r1 = j->ret_asm, v1 = j->vis_asm;
            call("_t_bsp_single", aj);
            T_CHECK(j->ret_asm == r1 && j->vis_asm == v1, "single trial %d: scratch reg leak", trial);
        }

        j->ret_asm = j->ret_c = j->vis_asm = j->vis_c = 0xdeadbeefu;
        call("_t_bsp_segment", aj);
        T_CHECK(j->ret_asm == j->ret_c, "segment trial %d: asm=%x c=%x", trial, (unsigned)j->ret_asm, (unsigned)j->ret_c);
        T_CHECK(j->vis_asm == j->vis_c, "segment trial %d: vis_asm=%u vis_c=%u", trial, (unsigned)j->vis_asm, (unsigned)j->vis_c);
        {
            uint32_t r1 = j->ret_asm, v1 = j->vis_asm;
            call("_t_bsp_segment", aj);
            T_CHECK(j->ret_asm == r1 && j->vis_asm == v1, "segment trial %d: scratch reg leak", trial);
        }
    }

    return t_done("bsp_check");
}
