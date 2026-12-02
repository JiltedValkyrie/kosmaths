/* KOSMOS Maths tests: the record trig_check.c hands to trig_kernels.c

   trig_jobs.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Every field is 32 bits (an SH-4 address or a number), so the host and the SH-4 lay the record out alike.
*/

#ifndef TRIG_JOBS_H
#define TRIG_JOBS_H

#include <stdint.h>

#define TRIG_BUILT_FAST   0x01u   /* the kernels were built with -ffast-math */

/* in: count floats; the outputs: count floats each. dce: the wrappers; shz: SH4ZAM's routines. built: set by the job */
typedef struct { uint32_t in, count, asin_dce, acos_dce, asin_shz, acos_shz, built; } job_trig_t;

#endif /* TRIG_JOBS_H */
