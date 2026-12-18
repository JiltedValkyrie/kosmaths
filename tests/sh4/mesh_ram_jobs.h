/* KOSMOS Maths tests: the record mesh_ram_check.c hands to mesh_ram_kernels.c

   mesh_ram_jobs.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM
*/

#ifndef MESH_RAM_JOBS_H
#define MESH_RAM_JOBS_H

#include <stdint.h>

/* Addresses are the interpreter's. blk: the stream of n vertices. view: the view whose
   projection is folded into XMTRX (t_meshr_apply). sq: the store-queue address for the tile
   accelerator, read and written back. ram and ram_b: the two queue addresses for RAM, read and
   written back. out: the RAM address the plain C form writes after, written back. fpscr:
   FPSCR right after a call entered with PR = 1 or RM = 1. light: the light of the lit stream
   (ksma_mesh_light_t); lit: 1 when blk is a lit stream (ksma_mesh_ram_lit.h). */
typedef struct {
    uint32_t blk;
    uint32_t n;
    uint32_t view;
    uint32_t sq;
    uint32_t ram;
    uint32_t ram_b;
    uint32_t out;
    uint32_t fpscr;
    uint32_t light;
    uint32_t lit;
} job_meshr_t;

#endif /* MESH_RAM_JOBS_H */
