/* KOSMOS Maths tests: ksma_skin.h, the SH-4 side

   skin_kernels.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Built by sh-elf-gcc (-ml -m4-single; -O2 and -O3; the strict flags and the -ffast-math flags) and run by skin_check.c through the
   interpreter (tests/sh4run). The routine and its plain C form run on the same input into separate outputs; XMTRX as the routine left
   it is stored before the C form runs.
*/

#include <ksma_skin.h>

#include "skin_jobs.h"

#define P(type, addr) ((type)(uintptr_t)(addr))

void t_skin(job_skin_t *j) {
    const ksma_skin_bone_t *bones = P(const ksma_skin_bone_t *, j->bones);

    ksma_skin_blend2(P(float *, j->out_asm), j->out_stride, P(const void *, j->in), j->in_stride, j->word_at, bones, j->bone_count, j->count);
    shz_xmtrx_store_4x4(P(shz_mat4x4_t *, j->xmtrx_asm));
    ksma_skin_blend2_c(P(float *, j->out_c), j->out_stride, P(const void *, j->in), j->in_stride, j->word_at, bones, j->bone_count, j->count);
    (void)ksma_skin_a(0u, 1u);
    (void)ksma_skin_b(0u, 1u);
}
