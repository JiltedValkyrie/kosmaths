/* KOSMOS Maths tests: ksma_ray_cylinder.h, the SH-4 side

   ray_cylinder_kernels.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Built by sh-elf-gcc (-ml -m4-single; -O2 and -O3; the strict flags and the -ffast-math flags)
   and run by ray_cylinder_check.c through the interpreter (tests/sh4run). This file is also the
   compile check of the header: it calls every public routine of the SH-4 side.
*/

#include <ksma_ray_cylinder.h>

#include "ray_cylinder_jobs.h"

static shz_vec3_t vec3_of(const float v[3]) {
    shz_vec3_t out;

    out.x = v[0];
    out.y = v[1];
    out.z = v[2];
    return out;
}

void t_ray_cylinder(job_ray_cylinder_t *j) {
    j->hit = (uint32_t)ksma_ray_cylinder(vec3_of(j->origin), vec3_of(j->dir), vec3_of(j->base),
                                         j->radius, j->height, j->max_range, &j->distance,
                                         &j->hit_height);
}
