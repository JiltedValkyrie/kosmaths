/* KOSMOS Maths tests: ksma_xmtrx.h built without its prefetches, the loops its cycle counts from the pipeline model are made from

   xmtrxnp_bench.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   The routines' rows of xmtrx_bench.c with KSMA_XMTRX_PREFETCH 0: what the two PREFs a vector cost when every line is in
   the cache (this table against that one).
*/

#define KSMA_XMTRX_PREFETCH 0
#include <ksma_xmtrx.h>

#define R SHZ_RESTRICT

static const shz_mat4x4_t bench_view = { .elem = { 300, 0, 0, 0,  0, -300, 0, 0,  320, 240, 1, 1,  960, 720, 3, 3 } };

#define BENCH(name, call) void name(float *R out, const float *R in, const float *R unused, size_t n) { (void)unused; shz_xmtrx_load_4x4(&bench_view); call; }

BENCH(bench_xmtrxnp_project, ksma_xmtrx_project_point3_batch(out, 16, in, 16, n))
BENCH(bench_xmtrxnp_project_12, ksma_xmtrx_project_point3_batch(out, 12, in, 12, n))
BENCH(bench_xmtrxnp_point3, ksma_xmtrx_transform_point3_batch(out, 16, in, 16, n))
BENCH(bench_xmtrxnp_vec3_12, ksma_xmtrx_transform_vec3_batch(out, 12, in, 12, n))
BENCH(bench_xmtrxnp_vec4, ksma_xmtrx_transform_vec4_batch(out, 16, in, 16, n))
