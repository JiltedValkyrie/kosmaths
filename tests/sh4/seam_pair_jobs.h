/* KOSMOS Maths tests: the record seam_pair_check.c hands to seam_pair_kernels.c

   seam_pair_jobs.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM
*/

#ifndef SEAM_PAIR_JOBS_H
#define SEAM_PAIR_JOBS_H

#include <stdint.h>

/* Addresses are the interpreter's.
   out_pos, out_nrm: float[4] for each vertex, on 8. pos, nrm: the inputs, float[4] each, on 8.
   weight: one float for each vertex, on 4. bone_a, bone_b: a ksma_skin_bone_t each.
   count: how many vertices.
   fpscr_in: the FPSCR the call is entered with; fpscr_out: the FPSCR right after the call. */
typedef struct {
    uint32_t out_pos;
    uint32_t out_nrm;
    uint32_t pos;
    uint32_t nrm;
    uint32_t weight;
    uint32_t bone_a;
    uint32_t bone_b;
    uint32_t count;
    uint32_t fpscr_in;
    uint32_t fpscr_out;
} job_seam_pair_t;

#endif /* SEAM_PAIR_JOBS_H */
