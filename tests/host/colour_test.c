/* SH4ZAM-DCE tests: shz_dce_colour.h host verification

   colour_test.c
   Based on SH4ZAM by Falco Girgis (https://github.com/gyrovorbis/sh4zam).
   Copyright (c) 2025, 2026 Falco Girgis and SH4ZAM Contributors.
   MIT License: see ../../LICENSE.
*/

#include "shz_dce_test.h"
#include <sh4zam_dce/shz_dce_colour.h>

#define N_VERTS 4099u
#define PAL_N   32u

static uint32_t lut_a[256], lut_s[256];
static uint8_t  ao[N_VERTS], lit[N_VERTS], kind[N_VERTS];
static uint32_t out_a[N_VERTS + 4u], out_b[N_VERTS + 4u];
static float    pal_f[PAL_N][3];
static shz_dce_colour_pal_t pal_c[PAL_N];

static uint32_t ref_add(uint32_t a, uint32_t b) {
    unsigned r = ((a >> 16) & 0xffu) + ((b >> 16) & 0xffu);
    unsigned g = ((a >> 8)  & 0xffu) + ((b >> 8)  & 0xffu);
    unsigned bl = (a & 0xffu) + (b & 0xffu);
    if (r > 255u) r = 255u;
    if (g > 255u) g = 255u;
    if (bl > 255u) bl = 255u;
    return 0xff000000u | (r << 16) | (g << 8) | bl;
}

int main(void) {
    const float amb[3]  = { 0.32f, 0.36f, 0.42f };
    const float sunc[3] = { 0.95f, 0.88f, 0.72f };
    size_t i;
    int max_err = 0;

    T_CHECK(sizeof(shz_dce_colour_pal_t) == 8u, "pal size %zu", sizeof(shz_dce_colour_pal_t));

    for (i = 0u; i < 256u; i++) {
        lut_a[i] = 0xff000000u | (uint32_t)((i * 80u / 255u) << 16) | (uint32_t)((i * 92u / 255u) << 8) | (uint32_t)(i * 108u / 255u);
        lut_s[i] = 0xff000000u | (uint32_t)((i * 220u / 255u) << 16) | (uint32_t)((i * 200u / 255u) << 8) | (uint32_t)(i * 170u / 255u);
    }
    for (i = 0u; i < N_VERTS; i++) {
        ao[i]   = (uint8_t)(t_rand() & 0xffu);
        lit[i]  = (uint8_t)(t_rand() & 0xffu);
        kind[i] = (uint8_t)(t_rand() % (PAL_N + 2u)); /* includes out-of-range -> clamps to 0 */
    }
    for (i = 0u; i < PAL_N; i++) {
        pal_f[i][0] = t_frand(0.1f, 0.95f);
        pal_f[i][1] = t_frand(0.1f, 0.95f);
        pal_f[i][2] = t_frand(0.1f, 0.95f);
    }
    shz_dce_colour_pal_build(pal_c, pal_f, PAL_N, amb, sunc);

    /* Verify SWAR add against scalar reference on edge cases + random */
    T_CHECK(shz_dce_colour_rgb_add(0xffffffffu, 0xffffffffu) == 0xffffffffu, "sat ff+ff");
    T_CHECK(shz_dce_colour_rgb_add(0xff000000u, 0xff000000u) == 0xff000000u, "sat 00+00");
    for (i = 0u; i < 1024u; i++) {
        const uint32_t a = t_rand(), b = t_rand();
        T_CHECK(shz_dce_colour_rgb_add(a, b) == ref_add(a, b), "swar mismatch");
    }

    /* Ground pass: odd count + guard bytes */
    memset(&out_a[N_VERTS], 0xa5, 16u);
    memset(&out_b[N_VERTS], 0xa5, 16u);
    shz_dce_colour_ground(out_a, ao, lit, lut_a, lut_s, N_VERTS);
    shz_dce_colour_ground_c(out_b, ao, lit, lut_a, lut_s, N_VERTS);
    T_CHECK(memcmp(out_a, out_b, sizeof(uint32_t) * (N_VERTS + 4u)) == 0, "ground != ground_c");

    /* Model pass: odd count + guard bytes + accuracy vs float */
    memset(&out_a[N_VERTS], 0x5a, 16u);
    memset(&out_b[N_VERTS], 0x5a, 16u);
    shz_dce_colour_models(out_a, kind, ao, lit, pal_c, PAL_N, N_VERTS);
    shz_dce_colour_models_c(out_b, kind, ao, lit, pal_c, PAL_N, N_VERTS);
    T_CHECK(memcmp(out_a, out_b, sizeof(uint32_t) * (N_VERTS + 4u)) == 0, "models != models_c");

    for (i = 0u; i < N_VERTS; i++) {
        const size_t k = kind[i] < PAL_N ? (size_t)kind[i] : 0u;
        const float af = (float)ao[i] * (1.0f / 255.0f), df = (float)lit[i] * (1.0f / 255.0f);
        int c;
        for (c = 0; c < 3; c++) {
            float fv = pal_f[k][c] * (amb[c] * af + sunc[c] * df);
            int ref_v, got_v, diff;
            if (fv > 1.0f) fv = 1.0f;
            ref_v = (int)(fv * 255.0f + 0.5f);
            got_v = (int)((out_a[i] >> ((2 - c) * 8)) & 0xffu);
            diff = ref_v > got_v ? ref_v - got_v : got_v - ref_v;
            if (diff > max_err) max_err = diff;
        }
    }
    T_CHECK(max_err <= 2, "models max channel err %d > 2", max_err);
    printf("colour_test: models max channel diff vs float = %d LSB\n", max_err);
    return t_done("colour_test");
}
