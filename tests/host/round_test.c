#include <stdint.h>
#include <limits.h>
#include <math.h>
#include "ksma_round.h"
#include "ksma_test.h"

static int32_t ref_round_even(float x) {
    union {
        float f;
        uint32_t u;
    } cvt;
    cvt.f = x;
    if ((cvt.u & 0x7F800000u) == 0x7F800000u) {
        return INT32_MIN;
    }
    double d = (double)x;
    if (!(d >= -2147483648.5 && d < 2147483647.5)) {
        return INT32_MIN;
    }
    double r = floor(d + 0.5);
    if (d + 0.5 == r && fmod(r, 2.0) != 0.0) {
        r -= 1.0;
    }
    if (r < -2147483648.0 || r > 2147483647.0) {
        return INT32_MIN;
    }
    return (int32_t)r;
}

int main(void) {
    static const float cases[] = {
        0.0f, -0.0f, 0.25f, -0.25f, 0.5f, -0.5f, 0.5000001f, -0.5000001f,
        1.0f, -1.0f, 1.5f, -1.5f, 2.5f, -2.5f, 3.5f, -3.5f, 4.5f, -4.5f,
        255.0f, 254.5f, 255.5f, 12345.499f, 12345.5f, -12345.5f,
        8388607.5f, -8388607.5f, 8388608.0f, -8388608.0f,
        2147483520.0f, -2147483520.0f, 2147483648.0f, -2147483648.0f,
        1e20f, -1e20f,
    };
    const size_t n = sizeof(cases) / sizeof(cases[0]);
    for (size_t i = 0; i < n; ++i) {
        int32_t got = ksma_round_even_i32(cases[i]);
        int32_t ref = ref_round_even(cases[i]);
        T_CHECK(got == ref, "case %zu: got %d ref %d", i, (int)got, (int)ref);
        T_CHECK(got == ksma_round_even_i32_c(cases[i]), "case %zu: wrapper mismatch", i);
    }

    static const uint32_t special_bits[] = {
        0x7F800000u, /* +inf */
        0xFF800000u, /* -inf */
        0x7FC00000u, /* qNaN */
        0xFFC00000u, /* -qNaN */
        0x7F800001u, /* sNaN */
        0x4F000000u, /* +2147483648.0f -> INT32_MIN */
        0xCF000000u, /* -2147483648.0f -> INT32_MIN */
    };
    for (size_t i = 0; i < sizeof(special_bits) / sizeof(special_bits[0]); ++i) {
        union {
            uint32_t u;
            float f;
        } cvt;
        cvt.u = special_bits[i];
        T_CHECK(ksma_round_even_i32(cvt.f) == INT32_MIN, "special %zu", i);
    }

    return t_done("round_test");
}
