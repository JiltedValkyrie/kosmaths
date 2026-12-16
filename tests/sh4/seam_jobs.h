/* KOSMOS Maths tests: the record seam_check.c hands to seam_kernels.c

   seam_jobs.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM
*/

#ifndef SEAM_JOBS_H
#define SEAM_JOBS_H

#include <stdint.h>

/* Addresses are the interpreter's.
   bones: bone_count bones. in: count records, in_stride bytes each, the skin word at word_at.
   nrm_in: four floats a vertex. out_pos and out_nrm: the routine's outputs. out_pos_c and
   out_nrm_c: the outputs of the plain C form.
   t_seam_pr: as t_seam, with FPSCR set to fpscr_in first. fpscr_out gets the FPSCR the routine
   returned with. The caller's FPSCR is put back before the return. */
typedef struct {
    uint32_t bones;
    uint32_t bone_count;
    uint32_t in;
    uint32_t in_stride;
    uint32_t word_at;
    uint32_t nrm_in;
    uint32_t count;
    uint32_t out_pos;
    uint32_t out_nrm;
    uint32_t out_pos_c;
    uint32_t out_nrm_c;
    uint32_t fpscr_in;
    uint32_t fpscr_out;
} job_seam_t;

#endif /* SEAM_JOBS_H */
