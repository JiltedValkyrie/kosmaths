/* KOSMOS Maths tests: the record upstream_check.c hands to upstream_kernels.c

   upstream_jobs.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Every field is 32 bits (an SH-4 address or a number), so the host and the SH-4 lay the record out alike.
*/

#ifndef UPSTREAM_JOBS_H
#define UPSTREAM_JOBS_H

#include <stdint.h>

/* in: count floats; the two outputs: count floats each (SH4ZAM's shz_asinf and shz_acosf); fast: set by the job, 1
   when the kernels were built with -ffast-math */
typedef struct { uint32_t in, count, asin_out, acos_out, fast; } job_upstream_t;

#endif /* UPSTREAM_JOBS_H */
