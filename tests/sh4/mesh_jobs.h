/* KOSMOS Maths tests: the record mesh_check.c hands to mesh_kernels.c

   mesh_jobs.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM
*/

#ifndef MESH_JOBS_H
#define MESH_JOBS_H

#include <stdint.h>

/* Addresses are the interpreter's. The bake: src_vtx (src_count records) and src_list
   (list_len entries) baked in `form` into vtx and list (caps in records and entries), with the
   header hdr, into the mesh at `mesh`; ok is what the bake returned. The send: the view at
   `view`; sq the store-queue address, read and written back; out the RAM address the plain C
   form writes to, written back; fpscr FPSCR right after a call entered with PR = 1. */
typedef struct {
    uint32_t src_vtx;
    uint32_t src_count;
    uint32_t src_list;
    uint32_t list_len;
    uint32_t form;
    uint32_t vtx;
    uint32_t vtx_cap;
    uint32_t list;
    uint32_t list_cap;
    uint32_t hdr;
    uint32_t mesh;
    uint32_t view;
    uint32_t sq;
    uint32_t out;
    uint32_t ok;
    uint32_t fpscr;
} job_mesh_t;

#endif /* MESH_JOBS_H */
