/* KOSMOS Maths tests: ksma_mesh.h, the SH-4 side

   mesh_kernels.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Built by sh-elf-gcc (-ml -m4-single; -O2 and -O3; the strict flags and the -ffast-math flags)
   and run by mesh_check.c through the interpreter, whose store-queue model logs every 32-byte
   transfer. The mesh is baked here, on the SH-4, so its pointers are the SH-4's. Each send
   runs both as the SH-4 loop to the store queues and as the plain C form to RAM, on the same
   XMTRX, so the two must agree word for word.
   This file is also the compile check of the header: it calls every public routine, and the
   send loops with both reciprocals, so every asm block (FDIV among them) is assembled.
*/

#define KSMA_SQSEND_NO_QACR_CHECK 1   /* QACR is a hardware register: the interpreter has none */
#include <ksma_mesh.h>

#include "mesh_jobs.h"

#define P(type, addr) ((type)(uintptr_t)(addr))
#define MESH(j) P(const ksma_mesh_t *, (j)->mesh)
#define VIEW(j) P(const ksma_mesh_view_t *, (j)->view)

void t_mesh_prepare(job_mesh_t *j) {
    ksma_mesh_src_t s;
    uint32_t vtx_n;
    uint32_t list_n;

    s.vtx = P(const ksma_mesh_vtx_t *, j->src_vtx);
    s.vtx_count = j->src_count;
    s.strips = P(const uint16_t *, j->src_list);
    s.strips_len = j->list_len;
    j->ok = (uint32_t)ksma_mesh_bake_size(&s, j->form, &vtx_n, &list_n)
            && ksma_mesh_bake(P(ksma_mesh_t *, j->mesh), P(ksma_mesh_vtx_t *, j->vtx),
                              j->vtx_cap, P(uint16_t *, j->list), j->list_cap, &s, j->form,
                              P(const void *, j->hdr));
}

/* the strip-ordered SH-4 loop, to the store queues */
void t_mesh_strips_sh4(job_mesh_t *j) {
    uintptr_t a = j->sq;

    ksma_mesh_send_strips_sh4(MESH(j), VIEW(j), &a);
    j->sq = (uint32_t)a;
}

/* the strip-ordered SH-4 loop with FDIV, to the store queues */
void t_mesh_strips_fdiv_sh4(job_mesh_t *j) {
    uintptr_t a = j->sq;

    ksma_mesh_send_strips_sh4_with_(MESH(j), VIEW(j), &a, 1);
    j->sq = (uint32_t)a;
}

/* the indexed SH-4 loop, FSRRA and FDIV, to the store queues */
void t_mesh_indexed_sh4(job_mesh_t *j) {
    uintptr_t a = j->sq;

    ksma_mesh_send_indexed_sh4_with_(MESH(j), VIEW(j), &a, 0);
    j->sq = (uint32_t)a;
}

void t_mesh_indexed_fdiv_sh4(job_mesh_t *j) {
    uintptr_t a = j->sq;

    ksma_mesh_send_indexed_sh4_with_(MESH(j), VIEW(j), &a, 1);
    j->sq = (uint32_t)a;
}

/* the source records and strip list taken as they are, as an indexed mesh (ksma_mesh_adopt) */
void t_mesh_adopt(job_mesh_t *j) {
    j->ok = (uint32_t)ksma_mesh_adopt(P(ksma_mesh_t *, j->mesh),
                                      P(const ksma_mesh_vtx_t *, j->src_vtx), j->src_count,
                                      P(const uint16_t *, j->src_list), j->list_len,
                                      P(const void *, j->hdr), NULL);
}

/* the plain C form of the mesh's own form, FSRRA, to RAM */
void t_mesh_c_fsrra(job_mesh_t *j) {
    uintptr_t a = j->out;

    if (MESH(j)->form == KSMA_MESH_INDEXED) {
        ksma_mesh_send_indexed_with_(MESH(j), VIEW(j), &a, 0, 0);
    } else {
        ksma_mesh_send_strips_with_(MESH(j), VIEW(j), &a, 0, 0);
    }
    j->out = (uint32_t)a;
}

/* the plain C form, FDIV, to RAM */
void t_mesh_c_fdiv(job_mesh_t *j) {
    uintptr_t a = j->out;

    if (MESH(j)->form == KSMA_MESH_INDEXED) {
        ksma_mesh_send_indexed_with_(MESH(j), VIEW(j), &a, 0, 1);
    } else {
        ksma_mesh_send_strips_with_(MESH(j), VIEW(j), &a, 0, 1);
    }
    j->out = (uint32_t)a;
}

/* the public call, to the store queues */
void t_mesh_send(job_mesh_t *j) {
    uintptr_t a = j->sq;

    ksma_mesh_send(MESH(j), VIEW(j), &a);
    j->sq = (uint32_t)a;
}

/* FPSCR.PR = 1 at the loop's entry, as an inlined send meets it after a double operation. GCC
   does not know these asm statements change the mode. The loop must work and give back PR = 1. */
static inline uint32_t fpscr_get(void) {
    uint32_t v;

    __asm__ __volatile__("sts fpscr, %0" : "=r" (v));
    return v;
}

static inline void fpscr_set(uint32_t v) {
    __asm__ __volatile__("lds %0, fpscr" : : "r" (v));
}

#define PR1(name, call)                        \
    void t_pr1_##name(job_mesh_t *j) {         \
        const uint32_t keep = fpscr_get();     \
        fpscr_set(keep | 0x00080000u);         \
        call(j);                               \
        j->fpscr = fpscr_get();                \
        fpscr_set(keep);                       \
    }
PR1(mesh_strips_sh4, t_mesh_strips_sh4)
PR1(mesh_send, t_mesh_send)
PR1(mesh_strips_fdiv_sh4, t_mesh_strips_fdiv_sh4)
PR1(mesh_indexed_sh4, t_mesh_indexed_sh4)
PR1(mesh_indexed_fdiv_sh4, t_mesh_indexed_fdiv_sh4)

/* FPSCR.RM = 1 (round to zero) at the loop's entry. The loop must round to nearest inside, so
   its words are the C form's, and give back RM = 1. */
#define RM1(name, call)                        \
    void t_rm1_##name(job_mesh_t *j) {         \
        const uint32_t keep = fpscr_get();     \
        fpscr_set(keep | 0x00000001u);         \
        call(j);                               \
        j->fpscr = fpscr_get();                \
        fpscr_set(keep);                       \
    }
RM1(mesh_strips_sh4, t_mesh_strips_sh4)
RM1(mesh_strips_fdiv_sh4, t_mesh_strips_fdiv_sh4)
RM1(mesh_indexed_sh4, t_mesh_indexed_sh4)
RM1(mesh_indexed_fdiv_sh4, t_mesh_indexed_fdiv_sh4)

/* the compile check of the rest of the header */
int t_mesh_classify(const ksma_mesh_t *mesh, ksma_mesh_view_t *view, float scale) {
    ksma_mesh_view_set(view);
    return ksma_mesh_classify(mesh, view, scale) + (ksma_mesh_xmtrx_scale() > 1.0f);
}

void t_mesh_send_c(const ksma_mesh_t *mesh, const ksma_mesh_view_t *view, uintptr_t *addr,
                   int ring) {
    ksma_mesh_send_c(mesh, view, addr, ring);
}

/* The draw call, both ways, so every SH-4 build compiles it. */
int t_mesh_draw(const ksma_mesh_t *mesh, const ksma_mesh_view_t *view,
                const ksma_mesh_scratch_t *scratch, uint32_t *sq, uint32_t *budget) {
    const int path = ksma_mesh_draw(mesh, view, scratch, sq, budget);

    return path + ksma_mesh_draw_with(mesh, view, scratch, sq, budget,
                                      KSMA_MESH_DRAW_FALLBACK);
}

void t_mesh_send_fdiv(const ksma_mesh_t *mesh, const ksma_mesh_view_t *view, uintptr_t *addr) {
    ksma_mesh_send_strips_with_(mesh, view, addr, 1, 1);
    ksma_mesh_send_indexed_with_(mesh, view, addr, 1, 1);
}

float t_mesh_fdiv_recipf(float z) {
    return ksma_mesh_fdiv_recipf(z);
}
