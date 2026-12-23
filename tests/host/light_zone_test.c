/* Host test for ksma_light_zone.h. */
#include <stdio.h>
#include <sh4zam/shz_scalar.h>

#include "ksma_light_zone.h"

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
    ksma_lz_light_t lights[5];
    ksma_lz_eval_t ev;
    ksma_lz_eval_t smoothed;
    const shz_vec3_t ambient = shz_vec3_init(0.3f, 0.3f, 0.35f);
    const shz_vec3_t probe = shz_vec3_init(0.0f, 0.0f, 0.0f);
    const ksma_lz_aabb_t full_box = {
        .min_p = shz_vec3_init(-10.0f, -10.0f, -10.0f),
        .max_p = shz_vec3_init(10.0f, 10.0f, 10.0f),
    };
    const ksma_lz_aabb_t far_box = {
        .min_p = shz_vec3_init(50.0f, 0.0f, 50.0f),
        .max_p = shz_vec3_init(60.0f, 10.0f, 60.0f),
    };

    /* 0: Directional sun */
    lights[0] = (ksma_lz_light_t){
        .type = KSMA_LZ_DIR,
        .flags = KSMA_LZ_FLAG_ACTIVE | KSMA_LZ_FLAG_SHADOW_CASTER,
        .dir = shz_vec3_init(0.0f, 1.0f, 0.0f),
        .rgb = shz_vec3_init(0.6f, 0.55f, 0.5f),
        .radius = 0.0f,
        .inv_r2 = 0.0f,
        .shadow_bias = 0.1f,
        .bounds = full_box,
    };
    /* 1: Nearby point light (shadow caster) */
    lights[1] = (ksma_lz_light_t){
        .type = KSMA_LZ_POINT,
        .flags = KSMA_LZ_FLAG_ACTIVE | KSMA_LZ_FLAG_SHADOW_CASTER,
        .pos = shz_vec3_init(2.0f, 0.0f, 0.0f),
        .rgb = shz_vec3_init(1.2f, 1.0f, 0.8f),
        .radius = 10.0f,
        .inv_r2 = 0.01f,
        .shadow_bias = 0.25f,
        .bounds = full_box,
    };
    /* 2: Culled spot light (outside AABB) */
    lights[2] = (ksma_lz_light_t){
        .type = KSMA_LZ_SPOT,
        .flags = KSMA_LZ_FLAG_ACTIVE,
        .pos = shz_vec3_init(0.0f, 5.0f, 0.0f),
        .dir = shz_vec3_init(0.0f, -1.0f, 0.0f),
        .rgb = shz_vec3_init(5.0f, 5.0f, 5.0f),
        .radius = 20.0f,
        .inv_r2 = 0.0025f,
        .cos_inner = 0.9f,
        .cos_outer = 0.7f,
        .bounds = far_box,
    };
    /* 3: Capsule light near origin */
    lights[3] = (ksma_lz_light_t){
        .type = KSMA_LZ_CAPSULE,
        .flags = KSMA_LZ_FLAG_ACTIVE,
        .pos = shz_vec3_init(-2.0f, 2.0f, 0.0f),
        .end_pos = shz_vec3_init(2.0f, 2.0f, 0.0f),
        .rgb = shz_vec3_init(0.4f, 0.4f, 0.5f),
        .radius = 8.0f,
        .inv_r2 = 1.0f / 64.0f,
        .bounds = full_box,
    };
    /* 4: Negative sphere subtracting fill near origin */
    lights[4] = (ksma_lz_light_t){
        .type = KSMA_LZ_NEG_SPHERE,
        .flags = KSMA_LZ_FLAG_ACTIVE,
        .pos = shz_vec3_init(0.0f, 0.0f, 0.0f),
        .rgb = shz_vec3_init(0.2f, 0.2f, 0.2f),
        .radius = 5.0f,
        .inv_r2 = 0.04f,
        .bounds = full_box,
    };

    ksma_lz_eval_zone(lights, 5u, probe, ambient, &ev);
    CHECK(ev.active_count == 4u);
    CHECK(ev.shadow_idx == 1);
    CHECK(ev.shadow_score > 0.5f);
    CHECK(ev.key_rgb.x > 1.0f);
    CHECK(ev.fill_rgb.x < ambient.x);
    CHECK(shz_fabsf(shz_vec3_magnitude_sqr(ev.key_dir) - 1.0f) <= 1e-4f);

    /* AABB helper checks */
    CHECK(ksma_lz_aabb_contains(&full_box, probe) == 1);
    CHECK(ksma_lz_aabb_contains(&far_box, probe) == 0);
    CHECK(ksma_lz_aabb_intersects(&full_box, &far_box) == 0);

    /* Capsule closest point check */
    const shz_vec3_t cp = ksma_lz_capsule_closest(
        shz_vec3_init(-2.0f, 2.0f, 0.0f),
        shz_vec3_init(2.0f, 2.0f, 0.0f),
        probe);
    CHECK(shz_fabsf(cp.x) <= 1e-5f);
    CHECK(shz_fabsf(cp.y - 2.0f) <= 1e-5f);

    /* Temporal smoothing keeps unit key_dir and blends RGB */
    smoothed.key_dir = shz_vec3_init(0.0f, 0.0f, 1.0f);
    smoothed.key_rgb = shz_vec3_init(0.0f, 0.0f, 0.0f);
    smoothed.fill_rgb = ambient;
    smoothed.shadow_score = 0.0f;
    smoothed.shadow_idx = -1;
    smoothed.active_count = 0u;
    ksma_lz_smooth(&smoothed, &ev, 0.5f);
    CHECK(shz_fabsf(shz_vec3_magnitude_sqr(smoothed.key_dir) - 1.0f) <= 1e-4f);
    CHECK(smoothed.key_rgb.x > 0.0f && smoothed.key_rgb.x < ev.key_rgb.x);
    CHECK(smoothed.shadow_idx == ev.shadow_idx);

    printf("light_zone_test: %d checks, %d failed\n", checks, failures);
    if (failures == 0) {
        printf("light_zone_test OK\n");
        return 0;
    }
    return 1;
}
