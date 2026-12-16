/* KOSMOS Maths tests: the record meshlit2_check.c hands to meshlit2_kernels.c

   meshlit2_jobs.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM
*/

#ifndef MESHLIT2_JOBS_H
#define MESHLIT2_JOBS_H

#include <stdint.h>

/* Addresses are the interpreter's.
   The mesh: vtx (vtx_count records on 32), sent as send_count vertices in strip_count strips,
   in `form`. normals: one float[4] for each record; light: a ksma_mesh_light2_t; view: a
   ksma_mesh_view_t.
   t_lit2_send: dst is the destination, read and written back; ring 1 sends to the store
   queues, 0 to RAM.
   t_lit2_argb: argb gets ksma_mesh_lit2_argb_c's word for each of vtx_count normals.
   t_lit2_send_pr: as t_lit2_send, with FPSCR set to fpscr_in first; fpscr_out gets the FPSCR
   the send returned with. The caller's FPSCR is put back before the return. */
typedef struct {
    uint32_t vtx;
    uint32_t vtx_count;
    uint32_t send_count;
    uint32_t strip_count;
    uint32_t form;
    uint32_t normals;
    uint32_t light;
    uint32_t view;
    uint32_t dst;
    uint32_t ring;
    uint32_t argb;
    uint32_t fpscr_in;
    uint32_t fpscr_out;
} job_lit2_t;

#endif /* MESHLIT2_JOBS_H */
