/* KOSMOS Maths tests: the record sqsend_check.c hands to sqsend_kernels.c

   sqsend_jobs.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM
*/

#ifndef SQSEND_JOBS_H
#define SQSEND_JOBS_H

#include <stdint.h>

/* sq: the queue address a run starts from; ret: what the sender returned.
   a, b: row0 and row1, or verts and idx. n0, n1: cols, or count, or nstrips and slen; n1 is the stamp switch of the C paths.
   u0 .. v1: the 16-byte ground's texture coordinates. fpscr: FPSCR right after the sender returned (the PR = 1 entry tests).
   x, qa, qb: the aliasing tests (x the buffer the caller fills, qa and qb what it fills it with). */
typedef struct {
    uint32_t sq, ret;
    uint32_t a, b, n0, n1;
    float u0, du, v0, v1;
    uint32_t fpscr;
    uint32_t x, qa, qb;
} job_sq_t;

#endif /* SQSEND_JOBS_H */
