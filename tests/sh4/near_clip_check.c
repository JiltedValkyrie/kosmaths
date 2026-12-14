/* KOSMOS Maths tests: the near-plane clip of ksma_strips.h as the SH-4 runs it

   near_clip_check.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   near_clip_check <near_clip_kernels.elf>
   Runs the worked answers of near_clip_cases.h on the SH-4 through the interpreter and reports
   each failed check by its line in near_clip_cases.h.
*/

#include "sh4_check.h"
#include "near_clip_jobs.h"

int main(int argc, char **argv) {
    const int rc = check_open(argc, argv);
    uint32_t aj;
    job_near_clip_t *j;
    uint32_t k;

    if (rc)
        return rc;
    aj = ram(sizeof(job_near_clip_t), 4, 0);
    j = (job_near_clip_t *)host(aj, sizeof *j);
    memset(j, 0, sizeof *j);
    call("_t_near_clip", aj);
    T_CHECK(j->checks > 0u, "the SH-4 ran no checks");
    for (k = 0u; k < j->fails && k < NEAR_CLIP_MAX_FAILS; k++)
        T_CHECK(0, "on the SH-4: near_clip_cases.h line %u", (unsigned)j->fail_lines[k]);
    t_checks += (int)j->checks;
    printf("near_clip: %u worked-answer checks on the SH-4, %u failed\n", (unsigned)j->checks,
           (unsigned)j->fails);
    return t_done("near_clip_check");
}
