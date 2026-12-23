/* Host test for ksma_fog_linear.h. */
#include <stdio.h>
#include <sh4zam/shz_scalar.h>

#include "ksma_fog_linear.h"

static int checks;
static int failures;

#define CHECK(cond) do { \
    checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        failures++; \
    } \
} while (0)

int main(void)
{
    float tbl[KSMA_FOG_TABLE_LEN];
    float ref[KSMA_FOG_TABLE_LEN];
    uint32_t i;

    ksma_fog_linear_table(tbl, 10.0f, 100.0f, 0.1f, 0.9f, 200.0f);
    ksma_fog_linear_table_c(ref, 10.0f, 100.0f, 0.1f, 0.9f, 200.0f);

    CHECK(tbl[0] >= 0.899f && tbl[0] <= 0.901f);
    CHECK(tbl[127] >= 0.099f && tbl[127] <= 0.101f);
    for (i = 0u; i < KSMA_FOG_TABLE_LEN; i++) {
        CHECK(tbl[i] >= 0.0999f && tbl[i] <= 0.9001f);
        CHECK(shz_fabsf(tbl[i] - ref[i]) <= 1e-4f);
        if (i > 0u) {
            CHECK(tbl[i] <= tbl[i - 1u] + 1e-6f);
        }
    }

    /* Negative near_m gives baseline haze above min_opacity even at nearest depth. */
    ksma_fog_linear_table(tbl, -20.0f, 80.0f, 0.0f, 1.0f, 100.0f);
    CHECK(tbl[127] > 0.15f);

    /* Guard against degenerate far <= near. */
    ksma_fog_linear_table(tbl, 50.0f, 10.0f, 0.0f, 1.0f, 100.0f);
    CHECK(tbl[0] >= 0.99f && tbl[127] <= 0.01f);

    printf("test_fog_linear: %d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
