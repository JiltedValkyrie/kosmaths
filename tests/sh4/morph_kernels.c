/* KOSMOS Maths tests: ksma_morph.h, the SH-4 side

   morph_kernels.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Built by sh-elf-gcc (-ml -m4-single; -O2 and -O3; the strict flags and the -ffast-math flags)
   and run by morph_check.c through the interpreter.
   - t_morph: the sparse morph with the prefetching routine
   - t_morph_c: the plain reference, for the same job
*/

#include <ksma_morph.h>

#include "morph_jobs.h"

#define P(type, addr) ((type)(uintptr_t)(addr))

void t_morph(job_morph_t *j) {
    ksma_morph(P(void *, j->out), P(const void *, j->base), P(const void *, j->delta),
               P(const uint32_t *, j->idx), j->count, j->w, j->vtx_stride, j->delta_stride);
}

void t_morph_c(job_morph_t *j) {
    ksma_morph_c(P(void *, j->out), P(const void *, j->base), P(const void *, j->delta),
                 P(const uint32_t *, j->idx), j->count, j->w, j->vtx_stride, j->delta_stride);
}
