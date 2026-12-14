/* KOSMOS Maths tests: the record near_clip_check.c hands to near_clip_kernels.c

   near_clip_jobs.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM
*/

#ifndef NEAR_CLIP_JOBS_H
#define NEAR_CLIP_JOBS_H

#include <stdint.h>

#define NEAR_CLIP_MAX_FAILS 16u

/* Out: the checks the SH-4 ran, how many failed, and the source line in near_clip_cases.h of
   the first NEAR_CLIP_MAX_FAILS failures. */
typedef struct {
    uint32_t checks;
    uint32_t fails;
    uint32_t fail_lines[NEAR_CLIP_MAX_FAILS];
} job_near_clip_t;

#endif /* NEAR_CLIP_JOBS_H */
