/* KOSMOS Maths tests: ksma_fill.h, the SH-4 side

   fill_kernels.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Built by sh-elf-gcc (-ml -m4-single; -O2 and -O3; the strict flags and the -ffast-math flags)
   and run by fill_check.c through the interpreter (tests/sh4run). This file is also the compile
   check of the header: it calls every public routine.
*/

#include <ksma_fill.h>

#include "fill_jobs.h"

#define P(type, addr) ((type)(uintptr_t)(addr))

typedef struct aligned_object {
    uint32_t a[FILL_OBJECT_ALIGNED_BYTES / 4u];
} __attribute__((aligned(8))) aligned_object_t;

typedef struct row_object {
    uint32_t a[FILL_OBJECT_ROW_BYTES / 4u];
} row_object_t;

typedef struct small_object {
    uint8_t a[FILL_OBJECT_SMALL_BYTES];
} small_object_t;

void t_fill_bytes(job_fill_t *j) {
    ksma_fill_bytes(P(void *, j->dst), (uint8_t)j->value, j->bytes);
}

void t_fill_zero(job_fill_t *j) {
    ksma_zero_bytes(P(void *, j->dst), j->bytes);
}

void t_fill_object_aligned(job_fill_t *j) {
    aligned_object_t *object = P(aligned_object_t *, j->dst);

    KSMA_ZERO_OBJECT(object);
}

void t_fill_object_row(job_fill_t *j) {
    row_object_t *object = P(row_object_t *, j->dst);

    KSMA_ZERO_OBJECT(object);
}

void t_fill_object_small(job_fill_t *j) {
    small_object_t *object = P(small_object_t *, j->dst);

    KSMA_ZERO_OBJECT(object);
}
