/* KOSMOS Maths tests: the records skin_check.c hands to skin_kernels.c

   skin_jobs.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM
*/

#ifndef SKIN_JOBS_H
#define SKIN_JOBS_H

#include <stdint.h>

/* bones: bone_count ksma_skin_bone_t; in: count records of in_stride bytes, the skin word at word_at; out_*: count positions of
   out_stride bytes; xmtrx_asm: 64 bytes, XMTRX as the routine left it (stored before the C form runs) */
typedef struct { uint32_t bones, bone_count, in, in_stride, word_at, count, out_stride, out_asm, out_c, xmtrx_asm; } job_skin_t;

#endif /* SKIN_JOBS_H */
