/* KOSMOS Maths tests: ksma_mesh_ram.h, the SH-4 side

   mesh_ram_kernels.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Built by sh-elf-gcc (-ml -m4-single; -O2 and -O3; the strict flags and the -ffast-math flags)
   and run by mesh_ram_check.c through the interpreter, whose store-queue model logs every
   32-byte transfer. Each loop runs to the store queues and the plain C form runs to RAM, on
   the same XMTRX, so the two must agree word for word.
   This file is also the compile check of the header: it calls every public routine.
*/

#include <ksma_mesh_ram.h>
#include <ksma_mesh_ram_lit.h>

#include "mesh_ram_jobs.h"

#define P(type, addr) ((type)(uintptr_t)(addr))
#define BLK(j) P(const ksma_meshr_blk_t *, (j)->blk)
#define AHEAD (KSMA_MESHR_PREF_AHEAD * KSMA_MESHR_BLK_BYTES)

/* XMTRX = P XMTRX, the projection of the job's view folded in */
void t_meshr_apply(job_meshr_t *j) {
    ksma_meshr_xmtrx_apply(P(const ksma_mesh_view_t *, j->view));
}

/* the plain C form, to RAM */
void t_meshr_c(job_meshr_t *j) {
    uintptr_t a = j->out;

    ksma_meshr_send_c(BLK(j), j->n, &a, KSMA_MESHR_LINEAR);
    j->out = (uint32_t)a;
}

/* the SH-4 loop to the tile accelerator's queues */
void t_meshr_ta_sh4(job_meshr_t *j) {
    uintptr_t a = j->sq;

    ksma_meshr_send_ta_sh4(BLK(j), j->n, &a, AHEAD);
    j->sq = (uint32_t)a;
}

/* the SH-4 loop to RAM */
void t_meshr_ram_sh4(job_meshr_t *j) {
    uintptr_t a = j->ram;

    ksma_meshr_send_ram_sh4(BLK(j), j->n, &a, AHEAD);
    j->ram = (uint32_t)a;
}

/* the SH-4 loop to two RAM buffers */
void t_meshr_ram2_sh4(job_meshr_t *j) {
    uintptr_t a = j->ram;
    uintptr_t b = j->ram_b;

    ksma_meshr_send_ram2_sh4(BLK(j), j->n, &a, &b, AHEAD);
    j->ram = (uint32_t)a;
    j->ram_b = (uint32_t)b;
}

/* the lit stream: the plain C form to RAM, the loops to the queues and to RAM */
#define LBLK(j) P(const uint32_t *, (j)->blk)
#define LIGHT(j) P(const ksma_mesh_light_t *, (j)->light)
#define LIT_AHEAD KSMA_MESHR_LIT_AHEAD_BYTES

void t_meshrl_c(job_meshr_t *j) {
    uintptr_t a = j->out;

    ksma_meshr_lit_send_c(LBLK(j), j->n, LIGHT(j), &a, KSMA_MESHR_LINEAR);
    j->out = (uint32_t)a;
}

void t_meshrl_ta_sh4(job_meshr_t *j) {
    uintptr_t a = j->sq;

    ksma_meshr_lit_send_ta_sh4(LBLK(j), j->n, LIGHT(j), &a, LIT_AHEAD);
    j->sq = (uint32_t)a;
}

void t_meshrl_ram_sh4(job_meshr_t *j) {
    uintptr_t a = j->ram;

    ksma_meshr_lit_send_ram_sh4(LBLK(j), j->n, LIGHT(j), &a, LIT_AHEAD);
    j->ram = (uint32_t)a;
}

void t_meshrl_send_ta(job_meshr_t *j) {
    uint32_t a = j->sq;

    ksma_meshr_lit_send_ta(LBLK(j), j->n, LIGHT(j), &a);
    j->sq = a;
}

void t_meshrl_send_ram(job_meshr_t *j) {
    uintptr_t a = j->ram;

    ksma_meshr_lit_send_ram(LBLK(j), j->n, LIGHT(j), &a);
    j->ram = (uint32_t)a;
}

/* the public calls */
void t_meshr_send_ta(job_meshr_t *j) {
    uint32_t a = j->sq;

    ksma_meshr_send_ta(BLK(j), j->n, &a);
    j->sq = a;
}

void t_meshr_send_ram(job_meshr_t *j) {
    uintptr_t a = j->ram;

    ksma_meshr_send_ram(BLK(j), j->n, &a);
    j->ram = (uint32_t)a;
}

void t_meshr_send_ram2(job_meshr_t *j) {
    uintptr_t a = j->ram;
    uintptr_t b = j->ram_b;

    ksma_meshr_send_ram2(BLK(j), j->n, &a, &b);
    j->ram = (uint32_t)a;
    j->ram_b = (uint32_t)b;
}

/* FPSCR.PR = 1 or RM = 1 at the loop's entry. The loop must give the same words and hand the
   mode back. */
static inline uint32_t fpscr_get(void) {
    uint32_t v;

    __asm__ __volatile__("sts fpscr, %0" : "=r" (v));
    return v;
}

static inline void fpscr_set(uint32_t v) {
    __asm__ __volatile__("lds %0, fpscr" : : "r" (v));
}

#define ENTRY(prefix, bits, name, call)            \
    void t_##prefix##_##name(job_meshr_t *j) {     \
        const uint32_t keep = fpscr_get();         \
        fpscr_set(keep | (bits));                  \
        call(j);                                   \
        j->fpscr = fpscr_get();                    \
        fpscr_set(keep);                           \
    }
#define FPSCR_PR_BIT  0x00080000u   /* double precision */
#define FPSCR_RM_ZERO 0x00000001u   /* round to zero */

ENTRY(pr1, FPSCR_PR_BIT, meshr_ta_sh4, t_meshr_ta_sh4)
ENTRY(pr1, FPSCR_PR_BIT, meshr_ram2_sh4, t_meshr_ram2_sh4)
ENTRY(rm1, FPSCR_RM_ZERO, meshr_ta_sh4, t_meshr_ta_sh4)
ENTRY(rm1, FPSCR_RM_ZERO, meshr_ram_sh4, t_meshr_ram_sh4)
ENTRY(pr1, FPSCR_PR_BIT, meshrl_ta_sh4, t_meshrl_ta_sh4)
ENTRY(rm1, FPSCR_RM_ZERO, meshrl_ta_sh4, t_meshrl_ta_sh4)

/* the compile check of the rest of the header */
uint32_t t_meshr_bake(ksma_meshr_blk_t *s, uint32_t cap, const ksma_mesh_t *mesh,
                      uint32_t oargb) {
    return ksma_meshr_bake(s, cap, mesh, oargb);
}

void t_meshr_proj(shz_mat4x4_t *out, const ksma_mesh_view_t *view) {
    ksma_meshr_proj(out, view);
}

uint32_t t_meshrl_bake(uint32_t *s, uint32_t cap, const ksma_mesh_t *mesh,
                       const float (*normals)[4]) {
    return ksma_meshr_lit_bake(s, cap, mesh, normals);
}
