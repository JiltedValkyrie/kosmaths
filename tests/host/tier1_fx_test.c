/* KOSMOS Maths tests: host verification for ksma_pointlight, ksma_overbright,
   ksma_envmap, and ksma_proj_uv.

   tier1_fx_test.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM
*/

#include "ksma_test.h"
#include <ksma_envmap.h>
#include <ksma_overbright.h>
#include <ksma_pointlight.h>
#include <ksma_proj_uv.h>
#include <ksma_refract_uv.h>

#define NV 37u

static void rand_unit(float v[3]) {
    double x, y, z, s;

    do {
        x = t_frand(-1.0f, 1.0f);
        y = t_frand(-1.0f, 1.0f);
        z = t_frand(-1.0f, 1.0f);
        s = x * x + y * y + z * z;
    } while (s < 0.01 || s > 1.0);
    s = 1.0 / sqrt(s);
    v[0] = (float)(x * s);
    v[1] = (float)(y * s);
    v[2] = (float)(z * s);
}

static void test_pointlight(void) {
    float pos[NV][3];
    float nrm[NV][3];
    float out[NV][3];
    float ref[NV][3];
    ksma_pointlight_set_t set;
    const float p0[3] = { 1.0f, 2.0f, 0.5f };
    const float c0[3] = { 1.5f, 0.8f, 0.4f };
    const float p1[3] = { -1.5f, 0.5f, -1.0f };
    const float c1[3] = { -0.6f, -0.6f, -0.5f };
    size_t i;
    int ch;

    ksma_pointlight_set_init(&set);
    T_CHECK(ksma_pointlight_set_add(&set, p0, 6.0f, c0, 0) == 1, "add pos light");
    T_CHECK(ksma_pointlight_set_add(&set, p1, 5.0f, c1, 1) == 1, "add neg omni light");
    for (i = 0u; i < NV; i++) {
        pos[i][0] = t_frand(-4.0f, 4.0f);
        pos[i][1] = t_frand(-1.0f, 3.0f);
        pos[i][2] = t_frand(-4.0f, 4.0f);
        rand_unit(nrm[i]);
        out[i][0] = ref[i][0] = 0.25f;
        out[i][1] = ref[i][1] = 0.25f;
        out[i][2] = ref[i][2] = 0.25f;
    }
    ksma_pointlight_batch(out, pos, nrm, NV, &set, 1);
    ksma_pointlight_batch_c(ref, pos, nrm, NV, &set, 1);
    for (i = 0u; i < NV; i++) {
        for (ch = 0; ch < 3; ch++) {
            T_CHECK(fabs((double)out[i][ch] - (double)ref[i][ch]) < 5e-3,
                    "pointlight v=%zu ch=%d", i, ch);
        }
    }
}

static void test_overbright(void) {
    float light[NV][3];
    float nrm[NV][3];
    uint32_t vcol[NV];
    uint32_t argb[NV], argb_c[NV];
    uint32_t oargb[NV], oargb_c[NV];
    ksma_overbright_params_t p;
    size_t i;

    p.albedo_hint[0] = 0.75f;
    p.albedo_hint[1] = 0.72f;
    p.albedo_hint[2] = 0.65f;
    p.rim_rgb[0] = 0.18f;
    p.rim_rgb[1] = 0.19f;
    p.rim_rgb[2] = 0.15f;
    p.view_dir[0] = 0.0f;
    p.view_dir[1] = 0.0f;
    p.view_dir[2] = 1.0f;
    p.rim_power = 2;
    p.alpha = 0xFFu;
    p.pad[0] = p.pad[1] = p.pad[2] = 0u;

    for (i = 0u; i < NV; i++) {
        light[i][0] = t_frand(0.0f, 2.2f);
        light[i][1] = t_frand(0.0f, 2.2f);
        light[i][2] = t_frand(0.0f, 2.2f);
        vcol[i] = 0xFF000000u | ((uint32_t)(64 + (i * 5u) % 192u) << 16)
                              | ((uint32_t)(80 + (i * 3u) % 176u) << 8)
                              | (uint32_t)(96 + (i * 7u) % 160u);
        rand_unit(nrm[i]);
    }
    ksma_overbright_batch(argb, oargb, light, vcol, nrm, NV, &p);
    ksma_overbright_batch_c(argb_c, oargb_c, light, vcol, nrm, NV, &p);
    for (i = 0u; i < NV; i++) {
        T_CHECK(argb[i] == argb_c[i], "overbright argb v=%zu", i);
        T_CHECK(oargb[i] == oargb_c[i], "overbright oargb v=%zu", i);
    }
}

static void test_envmap_and_proj_uv(void) {
    shz_mat4x4_t mv __attribute__((aligned(8)));
    shz_mat4x4_t proj __attribute__((aligned(8)));
    float nrm[NV][3];
    float pos[NV][3];
    float uv[NV][2], uv_c[NV][2];
    const float ua[3] = { 0.8f, 0.0f, 0.6f };
    const float va[3] = { -0.6f, 0.0f, 0.8f };
    size_t i;

    shz_mat4x4_init_rotation_y(&mv, 0.7f);
    ksma_proj_uv_make(&proj, ua, va, 0.08f, 0.08f, 0.15f, -0.25f);
    for (i = 0u; i < NV; i++) {
        rand_unit(nrm[i]);
        pos[i][0] = t_frand(-20.0f, 20.0f);
        pos[i][1] = t_frand(-5.0f, 10.0f);
        pos[i][2] = t_frand(-20.0f, 20.0f);
    }
    ksma_envmap_batch(uv, nrm, NV, &mv, KSMA_ENVMAP_SPHERICAL, 0.5f, -0.5f, 0.5f, 0.5f);
    ksma_envmap_batch_c(uv_c, nrm, NV, &mv, KSMA_ENVMAP_SPHERICAL, 0.5f, -0.5f, 0.5f, 0.5f);
    for (i = 0u; i < NV; i++) {
        T_CHECK(fabs((double)uv[i][0] - (double)uv_c[i][0]) < 1e-4, "envmap u v=%zu", i);
        T_CHECK(fabs((double)uv[i][1] - (double)uv_c[i][1]) < 1e-4, "envmap v v=%zu", i);
    }
    ksma_proj_uv_batch(uv, pos, NV, &proj);
    ksma_proj_uv_batch_c(uv_c, pos, NV, &proj);
    for (i = 0u; i < NV; i++) {
        T_CHECK(fabs((double)uv[i][0] - (double)uv_c[i][0]) < 1e-4, "proj_uv u v=%zu", i);
        T_CHECK(fabs((double)uv[i][1] - (double)uv_c[i][1]) < 1e-4, "proj_uv v v=%zu", i);
    }
    {
        float base_uv[NV][2];

        for (i = 0u; i < NV; i++) {
            base_uv[i][0] = t_frand(0.05f, 0.95f);
            base_uv[i][1] = t_frand(0.05f, 0.95f);
        }
        ksma_refract_uv_batch(uv, base_uv, nrm, NV, &mv, 0.035f);
        ksma_refract_uv_batch_c(uv_c, base_uv, nrm, NV, &mv, 0.035f);
        for (i = 0u; i < NV; i++) {
            T_CHECK(fabs((double)uv[i][0] - (double)uv_c[i][0]) < 1e-4, "refract u v=%zu", i);
            T_CHECK(fabs((double)uv[i][1] - (double)uv_c[i][1]) < 1e-4, "refract v v=%zu", i);
        }
    }
}

int main(void) {
    test_pointlight();
    test_overbright();
    test_envmap_and_proj_uv();
    return t_done("tier1_fx");
}
