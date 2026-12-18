/* KOSMOS Maths tests: ksma_mesh_ram.h, the loops its cycle counts from the pipeline model are
   made from

   mesh_ram_bench.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Built by sh-elf-gcc with the fast-math flags and run by tests/sh4run/sh4bench: every bench_
   function is `void f(void *out, const void *in0, const void *in1, size_t count)` on 32-byte
   aligned buffers of random floats, 64 bytes an element. An element is one vertex sent: the
   stream is the first count + 1 blocks of in0. The store queues are the interpreter's (every
   access a hit, no bus): these are issue costs, not the bus's floor.
   - bench_meshr_ta: the loop to the tile accelerator's queues
   - bench_meshr_ram: the loop to RAM through the queues
   - bench_meshr_ram2: the loop to two RAM buffers, each vertex transformed once
   - bench_meshr_c: the plain C form to the queues
   - bench_mesh_strips: ksma_mesh's strip-ordered loop on the same count, for comparison
   - bench_meshr_lit_ta: the lit loop to the tile accelerator's queues
   - bench_mesh_lit: ksma_mesh_send_lit, the C lit send, normals from in1, for comparison
*/

#define NDEBUG 1

#include <ksma_mesh_ram.h>
#include <ksma_mesh_ram_lit.h>
#include <ksma_mesh_lit.h>

#define R SHZ_RESTRICT
#define SQ 0xe0000000u
#define SQ_B 0xe1000000u
#define AHEAD (KSMA_MESHR_PREF_AHEAD * KSMA_MESHR_BLK_BYTES)

void bench_meshr_ta(void *R out, const void *R in0, const void *R in1, size_t n) {
    uintptr_t a = SQ;

    (void)out;
    (void)in1;
    ksma_meshr_send_ta_sh4((const ksma_meshr_blk_t *)in0, (uint32_t)n, &a, AHEAD);
}

void bench_meshr_ram(void *R out, const void *R in0, const void *R in1, size_t n) {
    uintptr_t a = SQ - 32u;

    (void)out;
    (void)in1;
    ksma_meshr_send_ram_sh4((const ksma_meshr_blk_t *)in0, (uint32_t)n, &a, AHEAD);
}

void bench_meshr_ram2(void *R out, const void *R in0, const void *R in1, size_t n) {
    uintptr_t a = SQ - 32u;
    uintptr_t b = SQ_B - 32u;

    (void)out;
    (void)in1;
    ksma_meshr_send_ram2_sh4((const ksma_meshr_blk_t *)in0, (uint32_t)n, &a, &b, AHEAD);
}

void bench_meshr_c(void *R out, const void *R in0, const void *R in1, size_t n) {
    uintptr_t a = SQ;

    (void)out;
    (void)in1;
    ksma_meshr_send_c((const ksma_meshr_blk_t *)in0, (uint32_t)n, &a, KSMA_MESHR_RING);
}

static const ksma_mesh_view_t bench_view = { 400.0f, 400.0f, 320.0f, 240.0f, 1.0f, 0u,
                                             { 1.0f, 1.0f, 2.0f, 2.0f, 1.0f, 100.0f },
                                             0.7f, 0.7f, 0.4f, 0.4f, 1.0f };

void bench_mesh_strips(void *R out, const void *R in0, const void *R in1, size_t n) {
    ksma_mesh_t m;
    uintptr_t a = SQ;

    (void)out;
    (void)in1;
    m.vtx = (const ksma_mesh_vtx_t *)in0;
    m.strips = 0;
    m.vtx_count = (uint32_t)n;
    m.strips_len = 0u;
    m.send_count = (uint32_t)n;
    m.strip_count = 1u;
    m.form = KSMA_MESH_STRIPS;
    ksma_mesh_send_strips_sh4(&m, &bench_view, &a);
}

static const ksma_mesh_light_t bench_light = { { 0.2f, -0.3f, 0.25f, 0.0f }, 0.1f,
                                               { 0.0f, 0.0f, 0.0f } };

void bench_meshr_lit_ta(void *R out, const void *R in0, const void *R in1, size_t n) {
    uintptr_t a = SQ;

    (void)out;
    (void)in1;
    ksma_meshr_lit_send_ta_sh4((const uint32_t *)in0, (uint32_t)n, &bench_light, &a,
                               KSMA_MESHR_LIT_AHEAD_BYTES);
}

void bench_mesh_lit(void *R out, const void *R in0, const void *R in1, size_t n) {
    ksma_mesh_t m;
    uintptr_t a = SQ;

    (void)out;
    m.vtx = (const ksma_mesh_vtx_t *)in0;
    m.strips = 0;
    m.vtx_count = (uint32_t)n;
    m.strips_len = 0u;
    m.send_count = (uint32_t)n;
    m.strip_count = 1u;
    m.form = KSMA_MESH_STRIPS;
    ksma_mesh_send_lit(&m, &bench_view, (const float (*)[4])in1, &bench_light,
                       KSMA_MESH_LIT_INTENSITY, &a, 1);
}