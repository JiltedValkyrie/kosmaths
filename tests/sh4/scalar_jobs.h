/* KOSMOS Maths tests: the record scalar_check.c hands to scalar_kernels.c

   scalar_jobs.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Every field is 32 bits (an SH-4 address or a number), so the host and the SH-4 lay the
   record out alike.
*/

#ifndef SCALAR_JOBS_H
#define SCALAR_JOBS_H

#include <stdint.h>

/* a, b: count floats each, read. out: count floats, written with a * b for each element. */
typedef struct {
    uint32_t a;
    uint32_t b;
    uint32_t out;
    uint32_t count;
} job_scalar_t;

#endif /* SCALAR_JOBS_H */
