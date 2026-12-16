/* KOSMOS Maths tests: ksma_light2_pass, the SH-4 side

   light2pass_kernels.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Built by sh-elf-gcc (-ml -m4-single; -O2 and -O3; the strict flags and the -ffast-math flags)
   and run by light2pass_check.c through the interpreter.
   - t_pass: ksma_light2_pass, the SH-4 loop
   - t_pass_c: ksma_light2_pass_c, the plain C pass, as the SH-4 compiles it
   - t_pass_pr: ksma_light2_pass entered with FPSCR set to the job's fpscr_in (PR = 1),
     with the FPSCR it leaves recorded and the caller's FPSCR given back
*/

#include <ksma_light2_pass.h>

#include "light2pass_jobs.h"

#define P(type, addr) ((type)(uintptr_t)(addr))

static inline uint32_t fpscr_get(void) {
    uint32_t v;

    __asm__ __volatile__("sts fpscr, %0" : "=r" (v));
    return v;
}

static inline void fpscr_set(uint32_t v) {
    __asm__ __volatile__("lds %0, fpscr" : : "r" (v));
}

void t_pass(job_light2pass_t *j) {
    ksma_light2_pass(P(uint32_t *, j->dst), j->stride, P(const float (*)[4], j->normals),
                     P(const ksma_mesh_light2_t *, j->light), j->count);
}

void t_pass_c(job_light2pass_t *j) {
    ksma_light2_pass_c(P(uint32_t *, j->dst), j->stride, P(const float (*)[4], j->normals),
                       P(const ksma_mesh_light2_t *, j->light), j->count);
}

void t_pass_pr(job_light2pass_t *j) {
    const uint32_t keep = fpscr_get();

    fpscr_set(j->fpscr_in);
    ksma_light2_pass(P(uint32_t *, j->dst), j->stride, P(const float (*)[4], j->normals),
                     P(const ksma_mesh_light2_t *, j->light), j->count);
    j->fpscr_out = fpscr_get();
    fpscr_set(keep);
}
