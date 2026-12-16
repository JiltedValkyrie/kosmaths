/* KOSMOS Maths tests: ksma_light2_pass.h, the loops its cycle counts from the pipeline model
   are made from

   light2pass_bench.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Built by sh-elf-gcc with the fast-math flags and run by tests/sh4run/sh4bench: every bench_
   function is `void f(void *out, const void *in0, const void *in1, size_t count)` on 32-byte
   aligned buffers of random floats, 64 bytes an element. An element is one vertex coloured:
   in0 holds the normals (16 bytes each), in1 the light, out the colour words (4 bytes apart).
   - bench_pass: ksma_light2_pass, the public call
   - bench_pass_c: ksma_light2_pass_c, the plain C form
*/

#define NDEBUG 1

#include <ksma_light2_pass.h>

#define R SHZ_RESTRICT

void bench_pass(void *R out, const void *R in0, const void *R in1, size_t n) {
    ksma_light2_pass((uint32_t *)out, sizeof(uint32_t), (const float (*)[4])in0,
                     (const ksma_mesh_light2_t *)in1, n);
}

void bench_pass_c(void *R out, const void *R in0, const void *R in1, size_t n) {
    ksma_light2_pass_c((uint32_t *)out, sizeof(uint32_t), (const float (*)[4])in0,
                       (const ksma_mesh_light2_t *)in1, n);
}
