/* KOSMOS Maths tests: ksma_seam_pair, the SH-4 side

   seam_pair_kernels.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Built by sh-elf-gcc (-ml -m4-single; -O2 and -O3; the strict flags and the -ffast-math flags)
   and run by seam_pair_check.c through the interpreter.
   - t_pair: ksma_seam_pair, the SH-4 loop
   - t_pair_c: ksma_seam_pair_c, the plain C form, as the SH-4 compiles it
   - t_pair_pr: ksma_seam_pair entered with FPSCR set to the job's fpscr_in, with the FPSCR
     it leaves recorded and the caller's FPSCR given back
*/

#include <ksma_seam_pair.h>

#include "seam_pair_jobs.h"

#define P(type, addr) ((type)(uintptr_t)(addr))

static inline uint32_t fpscr_get(void) {
    uint32_t v;

    __asm__ __volatile__("sts fpscr, %0" : "=r" (v));
    return v;
}

static inline void fpscr_set(uint32_t v) {
    __asm__ __volatile__("lds %0, fpscr" : : "r" (v));
}

static void pair_sh4(job_seam_pair_t *j) {
    ksma_seam_pair(P(float (*)[4], j->out_pos), P(float (*)[4], j->out_nrm),
                   P(const float (*)[4], j->pos), P(const float (*)[4], j->nrm),
                   P(const float *, j->weight), P(const ksma_skin_bone_t *, j->bone_a),
                   P(const ksma_skin_bone_t *, j->bone_b), j->count);
}

static void pair_c(job_seam_pair_t *j) {
    ksma_seam_pair_c(P(float (*)[4], j->out_pos), P(float (*)[4], j->out_nrm),
                     P(const float (*)[4], j->pos), P(const float (*)[4], j->nrm),
                     P(const float *, j->weight), P(const ksma_skin_bone_t *, j->bone_a),
                     P(const ksma_skin_bone_t *, j->bone_b), j->count);
}

void t_pair(job_seam_pair_t *j) {
    pair_sh4(j);
}

void t_pair_c(job_seam_pair_t *j) {
    pair_c(j);
}

/* The FR = 0 bank's fr12 to fr15 are the ones the caller expects back. With FR = 1 entered,
   the matrix load in ksma_seam_pair switches banks and writes them, so they are kept here. */
static inline void bank0_save(float *keep) {
    __asm__ __volatile__(
        "fmov.s  fr12, @%0\n\t"
        "add     #4, %0\n\t"
        "fmov.s  fr13, @%0\n\t"
        "add     #4, %0\n\t"
        "fmov.s  fr14, @%0\n\t"
        "add     #4, %0\n\t"
        "fmov.s  fr15, @%0\n\t"
        : "+r" (keep) : : "memory");
}

static inline void bank0_restore(float *keep) {
    __asm__ __volatile__(
        "fmov.s  @%0+, fr12\n\t"
        "fmov.s  @%0+, fr13\n\t"
        "fmov.s  @%0+, fr14\n\t"
        "fmov.s  @%0+, fr15\n\t"
        : "+r" (keep) : : "memory", "fr12", "fr13", "fr14", "fr15");
}

void t_pair_pr(job_seam_pair_t *j) {
    float keep_bank0[4];
    const uint32_t keep = fpscr_get();

    bank0_save(keep_bank0);
    fpscr_set(j->fpscr_in);
    pair_sh4(j);
    j->fpscr_out = fpscr_get();
    fpscr_set(keep);
    bank0_restore(keep_bank0);
}
