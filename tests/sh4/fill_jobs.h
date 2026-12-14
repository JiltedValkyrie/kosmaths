/* KOSMOS Maths tests: the record fill_check.c hands to fill_kernels.c

   fill_jobs.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Every field is 32 bits (an SH-4 address or a number), so the host and the SH-4 lay the
   record out alike.
*/

#ifndef FILL_JOBS_H
#define FILL_JOBS_H

#include <stdint.h>

/* dst: the first byte to set; value: the byte to write; bytes: how many. */
typedef struct {
    uint32_t dst;
    uint32_t value;
    uint32_t bytes;
} job_fill_t;

#define FILL_OBJECT_ALIGNED_BYTES 16u
#define FILL_OBJECT_ROW_BYTES 12u
#define FILL_OBJECT_SMALL_BYTES 3u

#endif /* FILL_JOBS_H */
