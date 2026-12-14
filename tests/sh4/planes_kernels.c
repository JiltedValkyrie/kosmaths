/* KOSMOS Maths tests: ksma_planes.h, the SH-4 side

   planes_kernels.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Built by sh-elf-gcc (-ml -m4-single; -O2 and -O3; the strict flags and the -ffast-math flags) and run by planes_check.c through
   the interpreter (tests/sh4run). Each function takes one record of planes_jobs.h. Where a routine has an SH-4 loop and a plain C form,
   both run here on the same input: they use the same FTRV / FIPR, so their results must agree bit for bit.
   This file is also the compile check of the header: it instantiates every public routine, so every asm block is assembled.
*/

#include <ksma_planes.h>

#include "planes_jobs.h"

#define P(type, addr) ((type)(uintptr_t)(addr))

void t_planes4(job_planes4_t *j) {
    ksma_planes4_load(P(const ksma_planes4_t *, j->planes));
    j->ret_asm = ksma_planes4_outcode_batch(P(uint8_t *, j->codes_asm), P(const float *, j->points), j->stride, j->count);
    j->ret_c = ksma_planes4_outcode_batch_c(P(uint8_t *, j->codes_c), P(const float *, j->points), j->stride, j->count);
}

void t_planes6(job_planes6_t *j) {
    const ksma_planes6_t *planes = P(const ksma_planes6_t *, j->planes);
    const float *spheres = P(const float *, j->spheres);
    uint32_t *single = P(uint32_t *, j->single);

    ksma_planes6_load(planes);
    ksma_planes6_cull_batch(P(uint8_t *, j->out_asm), planes, spheres, j->stride, j->count);
    ksma_planes6_cull_batch_c(P(uint8_t *, j->out_c), planes, spheres, j->stride, j->count);
    for (uint32_t i = 0; i < j->count; i++) {
        const float *s = (const float *)((const char *)spheres + i * j->stride);
        single[i] = ksma_planes6_sphere(planes, shz_vec3_init(s[0], s[1], s[2]), s[3]);
    }
}

/* The camera's planes: the record's matrix as columns, the planes built by
   ksma_planes6_from_view, then copied out as floats. Static: the matrix and the planes sit on an
   8-byte boundary, which a stack slot need not. */
void t_planes6_from_view(job_planes6_view_t *j) {
    static shz_mat4x4_t view;
    static ksma_planes6_t planes;
    const float *raw = (const float *)(const void *)&planes;
    int k;

    for (k = 0; k < 4; k++) {
        const float *c = j->view + 4 * k;

        view.col[k] = shz_vec4_init(c[0], c[1], c[2], c[3]);
    }
    ksma_planes6_from_view(&planes, &view, j->focal, j->half_w, j->half_h, j->near, j->far);
    for (k = 0; k < 24; k++)
        j->out[k] = raw[k];
}
