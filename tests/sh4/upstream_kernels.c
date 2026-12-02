/* KOSMOS Maths tests: SH4ZAM's shz_asinf and shz_acosf, the SH-4 side

   upstream_kernels.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Built by sh-elf-gcc (-ml -m4-single; -O2 and -O3; the strict flags and the -ffast-math flags) and run by upstream_check.c through
   the interpreter (tests/sh4run). This file includes SH4ZAM, nothing of KOSMOS Maths: it runs SH4ZAM's own routines.
*/

#include <sh4zam/shz_sh4zam.h>

#include "upstream_jobs.h"

#define P(type, addr) ((type)(uintptr_t)(addr))

void t_upstream(job_upstream_t *j) {
    const float *in = P(const float *, j->in);
    float *as = P(float *, j->asin_out), *ac = P(float *, j->acos_out);
    for (uint32_t i = 0; i < j->count; i++) {
        as[i] = shz_asinf(in[i]);
        ac[i] = shz_acosf(in[i]);
    }
#ifdef __FAST_MATH__
    j->fast = 1u;
#else
    j->fast = 0u;
#endif
}
