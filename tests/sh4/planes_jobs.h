/* KOSMOS Maths tests: the records planes_check.c hands to planes_kernels.c

   planes_jobs.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   One record a routine: the host fills it in the interpreter's RAM and calls the SH-4 function with its address. Every field is 32 bits
   (an SH-4 address or a number), so the host and the SH-4 lay it out alike.
*/

#ifndef PLANES_JOBS_H
#define PLANES_JOBS_H

#include <stdint.h>

typedef struct { uint32_t planes, points, stride, count, codes_asm, codes_c, ret_asm, ret_c; } job_planes4_t;
typedef struct { uint32_t planes, spheres, stride, count, out_asm, out_c, single; } job_planes6_t;

/* A camera: the view matrix (16 floats, column major), the picture and the clip distances. out:
   the six planes as ksma_planes6_t holds them (24 floats: planes 0..3 as four rows, then planes
   4 and 5). */
typedef struct {
    float view[16], focal, half_w, half_h, near, far;
    float out[24];
} job_planes6_view_t;

#endif /* PLANES_JOBS_H */
