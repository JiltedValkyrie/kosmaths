#include <stddef.h>
#include <stdint.h>
#include "ksma_round.h"

void bench_round_even_i32(int32_t *out, const float *in0, const float *in1, size_t n) {
    (void)in1;
    for (size_t i = 0; i < n; ++i) {
        out[i] = ksma_round_even_i32(in0[i]);
    }
}
