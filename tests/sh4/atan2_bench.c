/* KOSMOS Maths tests: ksma_atan2.h, the loops its cycle counts from the pipeline model are made from

   atan2_bench.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Built by sh-elf-gcc with the fast-math flags and run by tests/sh4run/sh4bench: every bench_ function is
   `void f(void *out, const void *in0, const void *in1, size_t count)` on buffers of random floats in [-1, 1).
   SH4ZAM's routine (the _shz row) and the wrapper: the two rows must cost the same (the wrapper is that routine).
   An ESTIMATE from the interpreter's pipeline model, not a console's.
*/

#include <ksma_atan2.h>

#define R SHZ_RESTRICT
#define F2(name, expr) void name(float *R out, const float *R a, const float *R b, size_t n) { for (size_t i = 0; i < n; i++) { const float x = a[i], y = b[i]; out[i] = (expr); } }

F2(bench_atan2f_shz, shz_atan2f(y, x))
F2(bench_atan2f, ksma_atan2f(y, x))
