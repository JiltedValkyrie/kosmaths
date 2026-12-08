/* KOSMOS Maths tests: SH4ZAM's shz_asinf and shz_acosf, the loops their cycle counts from the pipeline model are made from

   upstream_bench.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Built by sh-elf-gcc with the fast-math flags and run by tests/sh4run/sh4bench: every bench_ function is
   `void f(void *out, const void *in0, const void *in1, size_t count)` on buffers of random floats in [-1, 1).
   SH4ZAM's routines, in range and then with every argument past 1 (x + 2). An ESTIMATE from the interpreter's pipeline model,
   not a console's.
*/

#include <sh4zam/shz_sh4zam.h>

#define R SHZ_RESTRICT
#define F1(name, expr) void name(float *R out, const float *R a, const float *R b, size_t n) { (void)b; for (size_t i = 0; i < n; i++) { const float x = a[i]; out[i] = (expr); } }

F1(bench_asinf_shz, shz_asinf(x))
F1(bench_acosf_shz, shz_acosf(x))
F1(bench_asinf_past1_shz, shz_asinf(x + 2.0f))
F1(bench_acosf_past1_shz, shz_acosf(x + 2.0f))
