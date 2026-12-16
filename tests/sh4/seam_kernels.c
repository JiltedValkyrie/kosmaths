/* KOSMOS Maths tests: ksma_seam_blend, the SH-4 side

   seam_kernels.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Built by sh-elf-gcc (-ml -m4-single; -O2 and -O3; the strict flags and the -ffast-math flags)
   and run by seam_check.c through the interpreter.
   - t_seam: ksma_seam_blend, the public routine
   - t_seam_c: ksma_seam_blend_c, the plain C form, run on the SH-4 as well
   - t_seam_pr: ksma_seam_blend with FPSCR set to the job's fpscr_in first (PR = 1 in the
     check). The caller's FPSCR is put back before the return, and fpscr_out gets the FPSCR the
     routine returned with.
*/

#include <ksma_seam.h>

#include "seam_jobs.h"

#define P(type, addr) ((type)(uintptr_t)(addr))

void t_seam(job_seam_t *j) {
    ksma_seam_blend(P(float *, j->out_pos), P(float *, j->out_nrm), P(const void *, j->in),
                    j->in_stride, j->word_at, P(const float *, j->nrm_in),
                    P(const ksma_skin_bone_t *, j->bones), j->bone_count, j->count);
}

void t_seam_c(job_seam_t *j) {
    ksma_seam_blend_c(P(float *, j->out_pos_c), P(float *, j->out_nrm_c), P(const void *, j->in),
                      j->in_stride, j->word_at, P(const float *, j->nrm_in),
                      P(const ksma_skin_bone_t *, j->bones), j->bone_count, j->count);
}

static uint32_t fpscr_get(void) {
    uint32_t fpscr;

    __asm__ __volatile__("sts     fpscr, %0" : "=r" (fpscr));
    return fpscr;
}

static void fpscr_set(uint32_t fpscr) {
    __asm__ __volatile__("lds     %0, fpscr" : : "r" (fpscr));
}

void t_seam_pr(job_seam_t *j) {
    const uint32_t before = fpscr_get();

    fpscr_set(j->fpscr_in);
    ksma_seam_blend(P(float *, j->out_pos), P(float *, j->out_nrm), P(const void *, j->in),
                    j->in_stride, j->word_at, P(const float *, j->nrm_in),
                    P(const ksma_skin_bone_t *, j->bones), j->bone_count, j->count);
    j->fpscr_out = fpscr_get();
    fpscr_set(before);
}
