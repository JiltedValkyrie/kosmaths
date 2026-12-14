/* KOSMOS Maths tests: the record ray_cylinder_check.c hands to ray_cylinder_kernels.c

   ray_cylinder_jobs.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Every field is 32 bits (a float or a number), so the host and the SH-4 lay the record out alike.
*/

#ifndef RAY_CYLINDER_JOBS_H
#define RAY_CYLINDER_JOBS_H

#include <stdint.h>

/* The inputs, then the answer: hit is 1 or 0; distance and hit_height are written on a hit. */
typedef struct {
    float origin[3];
    float dir[3];
    float base[3];
    float radius;
    float height;
    float max_range;
    uint32_t hit;
    float distance;
    float hit_height;
} job_ray_cylinder_t;

#endif /* RAY_CYLINDER_JOBS_H */
