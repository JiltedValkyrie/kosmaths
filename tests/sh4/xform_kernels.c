/* KOSMOS Maths tests: ksma_xform.h, the SH-4 side

   xform_kernels.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Built by sh-elf-gcc (-ml -m4-single; -O2 and -O3; the strict flags and the -ffast-math flags) and run by xform_check.c through the
   interpreter (tests/sh4run). The routine and its plain C form run on the same input: same FTRV, same compares, so the same bytes.
*/

#include <ksma_xform.h>

#include "xform_jobs.h"

#define P(type, addr) ((type)(uintptr_t)(addr))

void t_xform(job_xform_t *j) {
    const ksma_clip_t *clip = P(const ksma_clip_t *, j->clip);

    shz_xmtrx_load_4x4(P(const shz_mat4x4_t *, j->matrix));
    j->ret_asm = ksma_xform_vertex32(P(float *, j->out_asm), P(uint8_t *, j->codes_asm), P(const float *, j->in), j->count, (int)j->mode, clip);
    j->ret_c = ksma_xform_vertex32_c(P(float *, j->out_c), P(uint8_t *, j->codes_c), P(const float *, j->in), j->count, (int)j->mode, clip);
}

/* Codes in a fixed-size array, the way a client keeps them: the compile step builds this with -Werror, so the loops' code pointer
   must not be formed as an address before the array (GCC's -Warray-bounds). Not run: the routine is the one t_xform checks. */
#define FIXED_COUNT 64u
static float fixed_out[FIXED_COUNT * 8u] __attribute__((aligned(32)));
static uint8_t fixed_codes[FIXED_COUNT];

unsigned t_xform_fixed_codes(const float *in, const ksma_clip_t *clip) {
    return ksma_xform_vertex32(fixed_out, fixed_codes, in, FIXED_COUNT, KSMA_XFORM_SIDES, clip)
           | ksma_xform_vertex32(fixed_out, fixed_codes, in, FIXED_COUNT, KSMA_XFORM_FULL, clip);
}
