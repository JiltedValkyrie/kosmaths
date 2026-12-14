/* KOSMOS Maths tests: the near-plane clip of ksma_strips.h, the SH-4 side

   near_clip_kernels.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Built by sh-elf-gcc and run by near_clip_check.c through the interpreter. It runs the worked
   answers of near_clip_cases.h on the SH-4 and records the count of checks and the line of
   each failed one.
*/

#include <stdint.h>

#include "near_clip_jobs.h"

static job_near_clip_t *nc_job;

#define NC_CHECK(cond, what) do {                                  \
        (void)(what);                                              \
        nc_job->checks++;                                          \
        if (!(cond)) {                                             \
            if (nc_job->fails < NEAR_CLIP_MAX_FAILS)               \
                nc_job->fail_lines[nc_job->fails] = __LINE__;      \
            nc_job->fails++;                                       \
        }                                                          \
    } while (0)
#include "near_clip_cases.h"

void t_near_clip(job_near_clip_t *j) {
    nc_job = j;
    j->checks = 0u;
    j->fails = 0u;
    nc_run_all();
}
