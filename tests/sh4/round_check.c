#include <stdint.h>
#include <limits.h>
#include <string.h>
#include "sh4_check.h"
#include "round_jobs.h"

int main(int argc, char **argv) {
    sh4_check_init(argc, argv);

    static const uint32_t in_bits[] = {
        0x00000000u, /* 0.0 */
        0x80000000u, /* -0.0 */
        0x3F000000u, /* 0.5 -> 0 */
        0xBF000000u, /* -0.5 -> 0 */
        0x3FC00000u, /* 1.5 -> 2 */
        0xBFC00000u, /* -1.5 -> -2 */
        0x40200000u, /* 2.5 -> 2 */
        0xC0200000u, /* -2.5 -> -2 */
        0x437F0000u, /* 255.0 -> 255 */
        0x7FC00000u, /* NaN -> INT32_MIN */
        0x7F800000u, /* +Inf -> INT32_MIN */
        0x4F000000u, /* +2^31 -> INT32_MIN */
    };
    static const int32_t expected[] = {
        0, 0, 0, 0, 2, -2, 2, -2, 255, INT32_MIN, INT32_MIN, INT32_MIN
    };
    const uint32_t n = (uint32_t)(sizeof(in_bits) / sizeof(in_bits[0]));

    uint32_t in_a = ram(n * 4u, 4, 0);
    uint32_t out_a = ram(n * 4u, 4, 0);
    uint32_t out_c = ram(n * 4u, 4, 0);
    put_mem(in_a, in_bits, n * 4u);

    job_round_t job = { in_a, out_a, out_c, n };
    uint32_t job_a = ram(sizeof(job), 4, 0);
    put_mem(job_a, &job, sizeof(job));

    call("_t_round", job_a);

    int32_t got[12];
    int32_t got_c[12];
    get_mem(got, out_a, n * 4u);
    get_mem(got_c, out_c, n * 4u);

    for (uint32_t i = 0; i < n; ++i) {
        T_CHECK(got[i] == expected[i], "i=%u got=%d exp=%d", i, (int)got[i], (int)expected[i]);
        T_CHECK(got_c[i] == expected[i], "i=%u got_c=%d exp=%d", i, (int)got_c[i], (int)expected[i]);
    }
    return t_done("round_check");
}
