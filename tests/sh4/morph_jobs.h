/* KOSMOS Maths tests: the record morph_check.c hands to morph_kernels.c

   morph_jobs.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM
*/

#ifndef MORPH_JOBS_H
#define MORPH_JOBS_H

#include <stdint.h>

/* Addresses are the interpreter's. out, base: vertex records (xyz first) at vtx_stride bytes
   each. delta: count packed positions at delta_stride bytes each. idx: count vertex numbers.
   w: the weight. Each t_morph* job runs one routine on these buffers. */
typedef struct {
    uint32_t out;
    uint32_t base;
    uint32_t delta;
    uint32_t idx;
    uint32_t count;
    float w;
    uint32_t vtx_stride;
    uint32_t delta_stride;
} job_morph_t;

#endif /* MORPH_JOBS_H */
