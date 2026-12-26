#include "ksma_round.h"
#include "round_jobs.h"

void t_round(job_round_t *j) {
    const float *in = (const float *)(uintptr_t)j->in_addr;
    int32_t *out = (int32_t *)(uintptr_t)j->out_addr;
    int32_t *out_c = (int32_t *)(uintptr_t)j->out_c_addr;
    for (uint32_t i = 0; i < j->count; ++i) {
        out[i] = ksma_round_even_i32(in[i]);
        out_c[i] = ksma_round_even_i32_c(in[i]);
    }
}
