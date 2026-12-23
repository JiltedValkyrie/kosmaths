/* Host test for ksma_decal_proj.h. */
#include <stdio.h>
#include <sh4zam/shz_scalar.h>

#include "ksma_decal_proj.h"

static int checks;
static int failures;

#define CHECK(cond) do { \
    checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        failures++; \
    } \
} while (0)

int main(void) {
    ksma_decal_quad_t q;
    const shz_vec3_t center = shz_vec3_init(1.0f, 2.0f, 3.0f);
    const shz_vec3_t up = shz_vec3_init(0.0f, 1.0f, 0.0f);
    const shz_vec3_t fwd = shz_vec3_init(0.0f, 0.0f, 1.0f);
    const float bias = 0.02f;
    uint32_t i;

    ksma_decal_project_quad(center, up, fwd, 0.5f, 0.25f, bias, &q);

    /* Orthonormal frame checks */
    CHECK(shz_fabsf(shz_vec3_magnitude_sqr(q.normal) - 1.0f) <= 1e-4f);
    CHECK(shz_fabsf(shz_vec3_magnitude_sqr(q.tangent) - 1.0f) <= 1e-4f);
    CHECK(shz_fabsf(shz_vec3_magnitude_sqr(q.bitangent) - 1.0f) <= 1e-4f);
    CHECK(shz_fabsf(shz_vec3_dot(q.normal, q.tangent)) <= 1e-4f);
    CHECK(shz_fabsf(shz_vec3_dot(q.normal, q.bitangent)) <= 1e-4f);
    CHECK(shz_fabsf(shz_vec3_dot(q.tangent, q.bitangent)) <= 1e-4f);

    /* Every corner lies on the biased plane */
    for (i = 0u; i < 4u; i++) {
        CHECK(shz_fabsf(q.pos[i].y - (center.y + bias)) <= 1e-4f);
    }
    /* Diagonal length matches sqrt((2*0.5)^2 + (2*0.25)^2) = sqrt(1.25) */
    CHECK(shz_fabsf(shz_vec3_magnitude_sqr(shz_vec3_sub(q.pos[2], q.pos[0])) - 1.25f) <= 1e-4f);
    CHECK(q.u[0] == 0.0f && q.v[0] == 1.0f);
    CHECK(q.u[2] == 1.0f && q.v[2] == 0.0f);

    /* Degenerate parallel fwd_hint still produces an orthonormal frame */
    ksma_decal_project_quad(center, up, up, 1.0f, 1.0f, bias, &q);
    CHECK(shz_fabsf(shz_vec3_dot(q.normal, q.tangent)) <= 1e-4f);
    CHECK(shz_fabsf(shz_vec3_magnitude_sqr(q.tangent) - 1.0f) <= 1e-4f);

    /* Ground shadow projection */
    const float alpha = ksma_decal_project_shadow(
        shz_vec3_init(0.0f, 1.0f, 0.0f),
        0.0f,
        up,
        shz_vec3_init(0.0f, 1.0f, 0.0f),
        0.5f,
        4.0f,
        0.015f,
        &q);
    CHECK(alpha > 0.74f && alpha < 0.76f);
    CHECK(shz_fabsf(q.pos[0].y - 0.015f) <= 1e-4f);

    /* Below ground or past max_height returns 0.0f */
    CHECK(ksma_decal_project_shadow(
        shz_vec3_init(0.0f, -0.5f, 0.0f), 0.0f, up, up, 0.5f, 4.0f, 0.015f, &q) == 0.0f);
    CHECK(ksma_decal_project_shadow(
        shz_vec3_init(0.0f, 5.0f, 0.0f), 0.0f, up, up, 0.5f, 4.0f, 0.015f, &q) == 0.0f);

    printf("decal_proj_test: %d checks, %d failed\n", checks, failures);
    if (failures == 0) {
        printf("decal_proj_test OK\n");
        return 0;
    }
    return 1;
}
