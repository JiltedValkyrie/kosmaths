/* KOSMOS Maths tests: ksma_pvr.h, the SH-4 side

   pvr_kernels.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Built by sh-elf-gcc (-ml -m4-single; -O2 and -O3; the strict flags and the -ffast-math flags) and run by pvr_check.c through the
   interpreter (tests/sh4run). The routine and its plain C form run on the same input: same FTRV, same FSRRA, same products, so the
   same bytes.
*/

#include <kosmaths/ksma_pvr.h>

#include "pvr_jobs.h"

#define P(type, addr) ((type)(uintptr_t)(addr))

void t_pvr(job_pvr_t *j) {
    shz_xmtrx_load_4x4(P(const shz_mat4x4_t *, j->matrix));
    ksma_pvr_project(P(void *, j->out_asm), P(const void *, j->in), j->count);
    ksma_pvr_project_c(P(void *, j->out_c), P(const void *, j->in), j->count);
}
