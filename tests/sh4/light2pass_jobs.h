/* KOSMOS Maths tests: the record light2pass_check.c hands to light2pass_kernels.c

   light2pass_jobs.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM
*/

#ifndef LIGHT2PASS_JOBS_H
#define LIGHT2PASS_JOBS_H

#include <stdint.h>

/* Addresses are the interpreter's.
   dst: the first colour word, on 4 bytes; stride: the step in bytes between words.
   count: how many normals. normals: one float[4] for each normal, on 8. light: a
   ksma_mesh_light2_t, on 8.
   fpscr_in: the FPSCR the pass is called with (the PR = 1 entry test); fpscr_out: the FPSCR
   right after the call. */
typedef struct {
    uint32_t dst;
    uint32_t stride;
    uint32_t count;
    uint32_t normals;
    uint32_t light;
    uint32_t fpscr_in;
    uint32_t fpscr_out;
} job_light2pass_t;

#endif /* LIGHT2PASS_JOBS_H */
