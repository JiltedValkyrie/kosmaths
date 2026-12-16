/* KOSMOS Maths tests: ksma_scalar.h on the host

   scalar_test.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../LICENSE
   Needs: SH4ZAM

   What is checked:
   - ksma_mulf(a, b) has the same bits as a * b over 2,000,000 random pairs of random bit
     patterns (every exponent, both signs, denormals included)
   - the same over the special values: +0, -0, +inf, -inf, the smallest and largest denormal,
     the smallest and largest normal, the largest float, 1, -1, and NaN with each sign
   - a NaN times a number gives a NaN, and an infinity times zero gives a NaN
   - a * b is evaluated at run time (the operands are volatile), so the host compiler does not
     fold the product away
*/

#include <ksma_scalar.h>

#include "ksma_test.h"

#define RANDOM_PAIRS 2000000u

static const uint32_t special[] = {
    0x00000000u, 0x80000000u,                  /* +0, -0 */
    0x7f800000u, 0xff800000u,                  /* +inf, -inf */
    0x00000001u, 0x80000001u, 0x007fffffu,     /* smallest denormal, largest denormal */
    0x00800000u, 0x80800000u,                  /* smallest normal, its negative */
    0x7f7fffffu, 0xff7fffffu,                  /* largest float, its negative */
    0x3f800000u, 0xbf800000u,                  /* 1, -1 */
    0x7fc00000u, 0xffc00000u,                  /* quiet NaN, its negative */
};

static volatile float va, vb;

/* A NaN by its bits: the exponent all ones and a non-zero fraction. isnan() is not used,
   because -ffast-math lets the compiler assume there are no NaNs. */
static int is_nan_bits(uint32_t b) {
    return (b & 0x7f800000u) == 0x7f800000u && (b & 0x007fffffu) != 0u;
}

/* One product. A NaN result must be a NaN; every other result must have the same bits. */
static void check_pair(uint32_t x, uint32_t y, const char *what) {
    float a = t_float(x);
    float b = t_float(y);
    float got;
    float want;

    va = a;
    vb = b;
    got = ksma_mulf(va, vb);
    want = va * vb;
    if (is_nan_bits(t_bits(want))) {
        T_CHECK(is_nan_bits(t_bits(got)), "%s: %08x * %08x: got %08x, want a NaN", what,
                (unsigned)x, (unsigned)y, (unsigned)t_bits(got));
        return;
    }
    T_CHECK(t_bits(got) == t_bits(want), "%s: %08x * %08x: got %08x, want %08x", what,
            (unsigned)x, (unsigned)y, (unsigned)t_bits(got), (unsigned)t_bits(want));
}

int main(void) {
    const uint32_t n = sizeof special / sizeof special[0];
    uint32_t i, j, k;

    for (i = 0; i < n; i++) {
        for (j = 0; j < n; j++) {
            check_pair(special[i], special[j], "special");
        }
    }

    for (k = 0; k < RANDOM_PAIRS; k++) {
        check_pair(t_rand(), t_rand(), "random");
    }

    /* A NaN in either operand gives a NaN; infinity times zero gives a NaN. */
    va = t_float(0x7fc00000u);
    vb = 2.0f;
    T_CHECK(is_nan_bits(t_bits(ksma_mulf(va, vb))), "NaN * 2 is not a NaN");
    T_CHECK(is_nan_bits(t_bits(ksma_mulf(vb, va))), "2 * NaN is not a NaN");
    va = t_float(0x7f800000u);
    vb = 0.0f;
    T_CHECK(is_nan_bits(t_bits(ksma_mulf(va, vb))), "inf * 0 is not a NaN");

    return t_done("scalar_test");
}
