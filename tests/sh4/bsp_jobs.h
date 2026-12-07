/* KOSMOS Maths tests: the records bsp_check.c hands to bsp_kernels.c

   bsp_jobs.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM
*/

#ifndef BSP_JOBS_H
#define BSP_JOBS_H

#include <stdint.h>

typedef struct {
    uint32_t nodes, node_count, planes, plane_count;
    uint32_t ni, center, center2, max_depth;
    float radius;
    uint32_t ret_asm, ret_c, vis_asm, vis_c;
} job_bsp_t;

#endif /* BSP_JOBS_H */
