#ifndef KSMA_ROUND_JOBS_H
#define KSMA_ROUND_JOBS_H

#include <stdint.h>

typedef struct {
    uint32_t in_addr;
    uint32_t out_addr;
    uint32_t out_c_addr;
    uint32_t count;
} job_round_t;

#endif
