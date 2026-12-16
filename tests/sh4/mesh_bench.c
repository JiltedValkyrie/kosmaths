/* KOSMOS Maths tests: ksma_mesh.h, the loops its cycle counts from the pipeline model are made from

   mesh_bench.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Built by sh-elf-gcc with the fast-math flags and run by tests/sh4run/sh4bench: every bench_
   function is `void f(void *out, const void *in0, const void *in1, size_t count)` on 32-byte
   aligned buffers of random floats, 64 bytes an element. An element is one vertex sent: the
   records are the first `count` 32-byte records of in0. The store queues are the
   interpreter's (every access a hit, no bus): these are issue costs, not the TA's floor.
   - bench_strips_sh4: the strip-ordered SH-4 loop, three vertices in flight (FSRRA)
   - bench_strips_sh4_fdiv: the same loop with FDIV
   - bench_strips_sh4_1: the same loop one vertex at a time, no overlap: the reference
   - bench_strips_c: the plain C form of the strip-ordered loop, FSRRA, to the store queues
   - bench_strips_c_fdiv: the same with FDIV
   - bench_indexed_sh4, _fdiv: the indexed SH-4 loop, strips of 8 vertices over 8 records
     (count a multiple of 8, at most 192: the runner's 64 and 192)
   - bench_indexed_c: the plain C form of the indexed loop, FSRRA
*/

#define NDEBUG 1   /* timed as a release build: no z > 0 check in the C form */

#include <ksma_mesh.h>

#define R SHZ_RESTRICT
#define SQ 0xe0000000u

/* The strip loop one vertex at a time, with no overlap: the reference the pipelined loop
   in ksma_mesh.h is timed against. */
static void strips_one_at_a_time(const ksma_mesh_t *mesh, const ksma_mesh_view_t *view,
                                 uintptr_t *addr) {
    const ksma_mesh_vtx_t *rec = mesh->vtx;
    const float *k = &view->sx;
    uint32_t n = mesh->send_count;
    uintptr_t sq = *addr;
    uint32_t t;
    uint32_t oargb;
    uint32_t wu;
    uint32_t wv;
    uint32_t wa;
    uint32_t wc;

    __asm__ __volatile__(
        KSMA_MESH_FP_ENTER_("%[t]", "%[wu]")
        "fmov.s  @%[k]+, fr4\n\t"
        "fmov.s  @%[k]+, fr5\n\t"
        "fneg    fr5\n\t"
        "fmov.s  @%[k]+, fr6\n\t"
        "fmov.s  @%[k]+, fr7\n\t"
        "fmov.s  @%[k]+, fr12\n\t"
        "mov.l   @%[k], %[oargb]\n\t"
        "mov     #32, %[t]\n"
        "1:\n\t"
        "fmov.s  @%[rec]+, fr8\n\t"
        "fmov.s  @%[rec]+, fr9\n\t"
        "fmov.s  @%[rec]+, fr10\n\t"
        "fldi1   fr11\n\t"
        "ftrv    xmtrx, fv8\n\t"
        "mov.l   @%[rec]+, %[wu]\n\t"
        "mov.l   @%[rec]+, %[wv]\n\t"
        "mov.l   @%[rec]+, %[wa]\n\t"
        "mov.l   @%[rec]+, %[wc]\n\t"
        "add     #4, %[rec]\n\t"
        "xor     %[t], %[sq]\n\t"
        "fmov    fr10, fr0\n\t"
        "fmul    fr10, fr0\n\t"
        "fsrra   fr0\n\t"
        "fmul    fr4, fr8\n\t"
        "fmul    fr5, fr9\n\t"
        "fmov    fr6, fr2\n\t"
        "fmac    fr0, fr8, fr2\n\t"
        "fmov    fr7, fr3\n\t"
        "fmac    fr0, fr9, fr3\n\t"
        "fmov    fr12, fr1\n\t"
        "fmul    fr0, fr1\n\t"
        "add     #32, %[sq]\n\t"
        "mov.l   %[oargb], @-%[sq]\n\t"
        "mov.l   %[wa], @-%[sq]\n\t"
        "mov.l   %[wv], @-%[sq]\n\t"
        "mov.l   %[wu], @-%[sq]\n\t"
        "fmov.s  fr1, @-%[sq]\n\t"
        "fmov.s  fr3, @-%[sq]\n\t"
        "fmov.s  fr2, @-%[sq]\n\t"
        "mov.l   %[wc], @-%[sq]\n\t"
        "pref    @%[sq]\n\t"
        "dt      %[n]\n\t"
        "bf      1b\n\t"
        KSMA_MESH_FP_LEAVE_
        : [rec] "+&r" (rec), [k] "+&r" (k), [n] "+&r" (n), [sq] "+&r" (sq), [t] "=&r" (t),
          [oargb] "=&r" (oargb), [wu] "=&r" (wu), [wv] "=&r" (wv), [wa] "=&r" (wa),
          [wc] "=&r" (wc)
        :
        : "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7", "fr8", "fr9", "fr10",
          "fr11", "fr12", "t", "memory");
    *addr = sq;
}

static ksma_mesh_view_t bench_view = { 400.0f, 400.0f, 320.0f, 240.0f, 1.0f, 0u,
                                       { 1.0f, 1.0f, 2.0f, 2.0f, 1.0f, 100.0f },
                                       0.7f, 0.7f, 0.4f, 0.4f, 1.0f };

/* The indexed bench's strip list: strips of 8 vertices, each over records 0 to 7. */
#define BENCH_STRIP 8u, 0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u
#define BENCH_STRIP8 BENCH_STRIP, BENCH_STRIP, BENCH_STRIP, BENCH_STRIP, \
                     BENCH_STRIP, BENCH_STRIP, BENCH_STRIP, BENCH_STRIP
static const uint16_t bench_list[] = { BENCH_STRIP8, BENCH_STRIP8, BENCH_STRIP8 };

/* `n` vertices (a multiple of 8, at most 192) as an indexed mesh over in0's records. */
static ksma_mesh_t bench_indexed(const void *in0, size_t n) {
    ksma_mesh_t m;

    m.vtx = (const ksma_mesh_vtx_t *)in0;
    m.strips = bench_list;
    m.vtx_count = 8u;
    m.strips_len = (uint32_t)(n / 8u * 9u);
    m.send_count = (uint32_t)n;
    m.strip_count = (uint32_t)(n / 8u);
    m.form = KSMA_MESH_INDEXED;
    return m;
}

static ksma_mesh_t bench_mesh(const void *in0, size_t n) {
    ksma_mesh_t m;

    m.vtx = (const ksma_mesh_vtx_t *)in0;
    m.strips = 0;
    m.vtx_count = (uint32_t)n;
    m.strips_len = 0u;
    m.send_count = (uint32_t)n;
    m.strip_count = 1u;
    m.form = KSMA_MESH_STRIPS;
    return m;
}

void bench_strips_sh4_1(void *R out, const void *R in0, const void *R in1, size_t n) {
    const ksma_mesh_t m = bench_mesh(in0, n);
    uintptr_t a = SQ;

    (void)out;
    (void)in1;
    strips_one_at_a_time(&m, &bench_view, &a);
}

void bench_strips_sh4(void *R out, const void *R in0, const void *R in1, size_t n) {
    const ksma_mesh_t m = bench_mesh(in0, n);
    uintptr_t a = SQ;

    (void)out;
    (void)in1;
    ksma_mesh_send_strips_sh4(&m, &bench_view, &a);
}

void bench_strips_sh4_fdiv(void *R out, const void *R in0, const void *R in1, size_t n) {
    const ksma_mesh_t m = bench_mesh(in0, n);
    uintptr_t a = SQ;

    (void)out;
    (void)in1;
    ksma_mesh_send_strips_sh4_with_(&m, &bench_view, &a, 1);
}

void bench_strips_c(void *R out, const void *R in0, const void *R in1, size_t n) {
    const ksma_mesh_t m = bench_mesh(in0, n);
    uintptr_t a = SQ;

    (void)out;
    (void)in1;
    ksma_mesh_send_strips_with_(&m, &bench_view, &a, 1, 0);
}

void bench_strips_c_fdiv(void *R out, const void *R in0, const void *R in1, size_t n) {
    const ksma_mesh_t m = bench_mesh(in0, n);
    uintptr_t a = SQ;

    (void)out;
    (void)in1;
    ksma_mesh_send_strips_with_(&m, &bench_view, &a, 1, 1);
}

void bench_indexed_sh4(void *R out, const void *R in0, const void *R in1, size_t n) {
    const ksma_mesh_t m = bench_indexed(in0, n);
    uintptr_t a = SQ;

    (void)out;
    (void)in1;
    ksma_mesh_send_indexed_sh4_with_(&m, &bench_view, &a, 0);
}

void bench_indexed_sh4_fdiv(void *R out, const void *R in0, const void *R in1, size_t n) {
    const ksma_mesh_t m = bench_indexed(in0, n);
    uintptr_t a = SQ;

    (void)out;
    (void)in1;
    ksma_mesh_send_indexed_sh4_with_(&m, &bench_view, &a, 1);
}

void bench_indexed_c(void *R out, const void *R in0, const void *R in1, size_t n) {
    const ksma_mesh_t m = bench_indexed(in0, n);
    uintptr_t a = SQ;

    (void)out;
    (void)in1;
    ksma_mesh_send_indexed_with_(&m, &bench_view, &a, 1, 0);
}
