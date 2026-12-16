/* KOSMOS Maths tests: the record meshdraw_check.c hands to meshdraw_kernels.c

   meshdraw_jobs.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM
*/

#ifndef MESHDRAW_JOBS_H
#define MESHDRAW_JOBS_H

#include <stdint.h>

/* Addresses are the interpreter's.
   The bake: src_vtx (src_count records) and src_list (list_len entries) baked in `form` into
   vtx and list (caps in records and entries), with the header hdr, into the mesh at `mesh`;
   ok is what the bake returned.
   The draw: the view at `view`; the scratch xf, codes and argb, cap records each; sq the
   store-queue address and out the RAM address, each read and written back; budget read and
   written back; how KSMA_MESH_DRAW_AUTO or _FALLBACK; path what the call returned.
   The clip with no room: ok 1 when the walk handed a triangle back; near_sq and near_ram
   what ksma_strips_near_send and ksma_strips_near_clip returned with too little budget,
   near_fit what ksma_strips_near_send returned with enough.
   The bake then sets the mesh's clipping header and CPU cull (ksma_mesh_set_clip): hdr_clip the
   interpreter's address of a header, or 0 for none, and cpu_cull 0 or 1. */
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
    uint32_t ok;
    uint32_t xf;
    uint32_t codes;
    uint32_t argb;
    uint32_t cap;
    uint32_t sq;
    uint32_t out;
    uint32_t budget;
    uint32_t how;
    uint32_t path;
    uint32_t near_sq;
    uint32_t near_ram;
    uint32_t near_fit;
    uint32_t hdr_clip;
    uint32_t cpu_cull;
} job_draw_t;

#endif /* MESHDRAW_JOBS_H */
