/* KOSMOS Maths tests: ksma_mulf as the SH-4 runs it

   scalar_check.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   scalar_check <scalar_kernels.elf>
   The ELF is scalar_kernels.c built by sh-elf-gcc; tests/sh4run executes it instruction by
   instruction. For arrays of normal floats, with signed zeros mixed in, the SH-4's products
   are compared with the host's a * b bit for bit. The inputs are kept in a range where every
   product is a normal number or a zero, because the SH-4 flushes denormal results to zero.
   Each run is made twice, and the two words past the end of the output must keep their
   fill value.
*/

#include <ksma_scalar.h>

#include "scalar_jobs.h"
#include "sh4_check.h"

#define TRIALS          400
#define MAX_COUNT       200u
#define SMALL_TRIALS    3
#define EXP_LIMIT       60
#define EXP_BIAS        127
#define EXP_FIELD_SHIFT 23
#define MANT_MASK       0x007fffffu
#define SIGN_BIT        0x80000000u
#define GUARD_WORDS     2u
#define GUARD_FILL      0xeeeeeeeeu
#define ZERO_ODDS       16u

static float normal_in_range(void) {
    const uint32_t sign = (t_rand() & 1u) ? SIGN_BIT : 0u;
    const int exp = (int)(t_rand() % (2u * EXP_LIMIT + 1u)) - EXP_LIMIT;
    const uint32_t field = (uint32_t)(exp + EXP_BIAS) << EXP_FIELD_SHIFT;

    return t_float(sign | field | (t_rand() & MANT_MASK));
}

static float random_input(void) {
    if (t_rand() % ZERO_ODDS == 0u) {
        return t_float((t_rand() & 1u) ? SIGN_BIT : 0u);
    }
    return normal_in_range();
}

static unsigned long values;

static void run_trial(uint32_t count) {
    const uint32_t aj = ram(sizeof(job_scalar_t), 4, 0);
    const uint32_t aa = ram(count * 4 + 4, 4, 0);
    const uint32_t ab = ram(count * 4 + 4, 4, 0);
    const uint32_t ao = ram(count * 4 + GUARD_WORDS * 4, 4, 0);
    job_scalar_t *j = (job_scalar_t *)host(aj, sizeof *j);
    float *a = (float *)host(aa, count * 4 + 4);
    float *b = (float *)host(ab, count * 4 + 4);
    uint32_t *out = (uint32_t *)host(ao, count * 4 + GUARD_WORDS * 4);
    static uint32_t first[MAX_COUNT];
    uint32_t i;

    for (i = 0; i < count; i++) {
        a[i] = random_input();
        b[i] = random_input();
    }
    j->a = aa;
    j->b = ab;
    j->out = ao;
    j->count = count;
    for (i = 0; i < count + GUARD_WORDS; i++) {
        out[i] = GUARD_FILL;
    }

    call("_t_scalar_mul", aj);
    for (i = 0; i < count; i++) {
        const float want = a[i] * b[i];

        values++;
        T_CHECK(t_bits(t_float(out[i])) == t_bits(want),
                "ksma_mulf(%08x, %08x) on the SH-4 = %08x, host a * b = %08x",
                (unsigned)t_bits(a[i]), (unsigned)t_bits(b[i]), (unsigned)out[i],
                (unsigned)t_bits(want));
        first[i] = out[i];
    }
    for (i = count; i < count + GUARD_WORDS; i++) {
        T_CHECK(out[i] == GUARD_FILL, "a write past the last product: word %u is %08x",
                (unsigned)i, (unsigned)out[i]);
    }

    call("_t_scalar_mul", aj);
    for (i = 0; i < count; i++) {
        T_CHECK(out[i] == first[i], "a second run gave other bits at element %u", (unsigned)i);
    }
    sh4_alloc_reset(S);
}

int main(int argc, char **argv) {
    const int rc = check_open(argc, argv);
    uint32_t trial;

    if (rc) {
        return rc;
    }
    for (trial = 0; trial < TRIALS; trial++) {
        const uint32_t count = trial < SMALL_TRIALS ? trial : 1u + t_rand() % MAX_COUNT;

        run_trial(count);
    }
    printf("scalar: ksma_mulf on the SH-4 == host a * b bit for bit, %lu products\n", values);
    T_CHECK(values > 0, "no products were checked");
    return t_done("scalar_check");
}
