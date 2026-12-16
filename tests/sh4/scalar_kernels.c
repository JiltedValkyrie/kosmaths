/* KOSMOS Maths tests: ksma_mulf, the SH-4 side

   scalar_kernels.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Built by sh-elf-gcc (-ml -m4-single; -O2 and -O3; the strict flags and the -ffast-math
   flags) and run by scalar_check.c through the interpreter (tests/sh4run).
   - t_scalar_mul: ksma_mulf over two arrays into a third
*/

#include <ksma_scalar.h>

#include "scalar_jobs.h"

#define P(type, addr) ((type)(uintptr_t)(addr))

void t_scalar_mul(job_scalar_t *j) {
    const float *a = P(const float *, j->a);
    const float *b = P(const float *, j->b);
    float *out = P(float *, j->out);
    uint32_t i;

    for (i = 0; i < j->count; i++) {
        out[i] = ksma_mulf(a[i], b[i]);
    }
}
