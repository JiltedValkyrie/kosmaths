/* SH4ZAM-DCE tests: shz_dce_normal.h host verification

   normal_test.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   What is checked, in plain words:
   - the word: a unit normal packed and read back is within sqrt(3) / 1022 of itself (so the dot with a unit light is within 0.0017,
     0.43 of 255); the signs of all three components, the six axes, and the word's two spare bits stay zero
   - T1 and T2: every lit byte is within 1 of the byte the float normal and the float light give (computed in double), the SH4ZAM
     form is within 1 of the plain-C reference, and an unused light of T2 gives 0
   - the octahedral decode of 16-bit components (what shz_dce_vertex20_unpack hands over): within 0.01 degrees of the normal it was
     made from, in both hemispheres, and a unit vector
*/

#include "shz_dce_test.h"
#include <sh4zam_dce/shz_dce_normal.h>

#define N_VERTS 5003u

static shz_dce_normal_t word[N_VERTS];
static float nf[N_VERTS][3];
static uint8_t out1[N_VERTS], out1c[N_VERTS];
static uint8_t out4[N_VERTS][4], out4c[N_VERTS][4];

static void rand_unit(float v[3]) {
    double x, y, z, s;

    do { x = t_frand(-1.0f, 1.0f); y = t_frand(-1.0f, 1.0f); z = t_frand(-1.0f, 1.0f); s = x * x + y * y + z * z; } while (s < 0.01 || s > 1.0);
    s = 1.0 / sqrt(s);
    v[0] = (float)(x * s); v[1] = (float)(y * s); v[2] = (float)(z * s);
}

static int ref_byte(double ambient, double sun, double d) {
    double l = ambient + sun * (d > 0.0 ? d : 0.0);

    if (l > 1.0) l = 1.0;
    if (l < 0.0) l = 0.0;
    return (int)(l * 255.0 + 0.5);
}

static int absdiff(int a, int b) { return a > b ? a - b : b - a; }

int main(void) {
    static const float axes[6][3] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
    float light[4][3], folded[3];
    shz_dce_normal_lights4_t L;
    size_t i;
    unsigned k;
    double worst_vec = 0.0, worst_dot = 0.0, worst_oct = 0.0;
    int worst_byte = 0, worst_sh4zam = 0, worst_t2 = 0, worst_t2c = 0;

    /* the word */
    for (i = 0u; i < 6u; i++) {
        const shz_dce_normal_t w = shz_dce_normal_pack(axes[i]);
        float u[3];
        unsigned j;

        shz_dce_normal_unpack(w, u);
        for (j = 0u; j < 3u; j++) T_CHECK(u[j] == axes[i][j], "axis %zu comp %u: %g", i, j, u[j]);
        T_CHECK((w >> 30) == 0u, "spare bits %08x", w);
    }
    T_CHECK(shz_dce_normal_ix(0x200u) == -512 && shz_dce_normal_iy(0x200u << 10) == -512 && shz_dce_normal_iz(0x200u << 20) == -512, "sign extension");
    T_CHECK(shz_dce_normal_ix(0x1ffu) == 511 && shz_dce_normal_iy(0x1ffu << 10) == 511 && shz_dce_normal_iz(0x1ffu << 20) == 511, "positive end");
    {
        const float big[3] = { 3.0f, -3.0f, 0.0f };
        const shz_dce_normal_t w = shz_dce_normal_pack(big);

        T_CHECK(shz_dce_normal_ix(w) == 511 && shz_dce_normal_iy(w) == -511 && shz_dce_normal_iz(w) == 0, "clamped");
    }
    for (i = 0u; i < N_VERTS; i++) {
        float u[3];
        double e;

        if (i < 6u) { memcpy(nf[i], axes[i], sizeof nf[i]); } else rand_unit(nf[i]);
        word[i] = shz_dce_normal_pack(nf[i]);
        shz_dce_normal_unpack(word[i], u);
        e = sqrt((double)(u[0] - nf[i][0]) * (u[0] - nf[i][0]) + (double)(u[1] - nf[i][1]) * (u[1] - nf[i][1]) + (double)(u[2] - nf[i][2]) * (u[2] - nf[i][2]));
        if (e > worst_vec) worst_vec = e;
    }
    T_CHECK(worst_vec <= 1.7321 / 1022.0 + 1e-6, "vector error %g", worst_vec);

    /* the lights: four unit lights, the fourth unused in one pass */
    for (k = 0u; k < 4u; k++) rand_unit(light[k]);
    shz_dce_normal_fold(folded, light[0]);
    for (i = 0u; i < N_VERTS; i++) {
        const double d = (double)nf[i][0] * light[0][0] + (double)nf[i][1] * light[0][1] + (double)nf[i][2] * light[0][2];
        const double dd = (double)shz_dce_normal_dot_folded(word[i], folded);

        if (fabs(dd - d) > worst_dot) worst_dot = fabs(dd - d);
    }
    T_CHECK(worst_dot <= 1.7321 / 1022.0 + 1e-5, "dot error %g", worst_dot);

    /* T1 */
    {
        const float amb = 0.30f, sun = 0.70f;

        shz_dce_normal_lit1(out1, word, N_VERTS, light[0], amb, sun);
        shz_dce_normal_lit1_c(out1c, word, N_VERTS, light[0], amb, sun);
        for (i = 0u; i < N_VERTS; i++) {
            const double d = (double)nf[i][0] * light[0][0] + (double)nf[i][1] * light[0][1] + (double)nf[i][2] * light[0][2];
            const int want = ref_byte(amb, sun, d);

            if (absdiff(out1c[i], want) > worst_byte) worst_byte = absdiff(out1c[i], want);
            if (absdiff(out1[i], want) > worst_byte) worst_byte = absdiff(out1[i], want);
            if (absdiff(out1[i], out1c[i]) > worst_sh4zam) worst_sh4zam = absdiff(out1[i], out1c[i]);
        }
        T_CHECK(worst_byte <= 1, "T1 byte vs float: %d", worst_byte);
        T_CHECK(worst_sh4zam <= 1, "T1 SH4ZAM form vs C reference: %d", worst_sh4zam);
        shz_dce_normal_lit1(out1, word, 0u, light[0], amb, sun);                 /* a count of 0 writes nothing and does not crash */
    }

    /* T2: four lights, then three (the fourth unused) */
    for (k = 4u; k >= 3u; k--) {
        shz_dce_normal_lights4_make(&L, light, k);
        shz_dce_normal_lit4(out4, word, N_VERTS, &L);
        shz_dce_normal_lit4_c(out4c, word, N_VERTS, &L);
        for (i = 0u; i < N_VERTS; i++) {
            unsigned j;

            for (j = 0u; j < 4u; j++) {
                const double d = j < k ? (double)nf[i][0] * light[j][0] + (double)nf[i][1] * light[j][1] + (double)nf[i][2] * light[j][2] : 0.0;
                const int want = ref_byte(0.0, 1.0, d);

                if (absdiff(out4[i][j], want) > worst_t2) worst_t2 = absdiff(out4[i][j], want);
                if (absdiff(out4[i][j], out4c[i][j]) > worst_t2c) worst_t2c = absdiff(out4[i][j], out4c[i][j]);
                if (j >= k) T_CHECK(out4[i][j] == 0 && out4c[i][j] == 0, "unused light %u gave %u", j, out4[i][j]);
            }
        }
    }
    T_CHECK(worst_t2 <= 1, "T2 byte vs float: %d", worst_t2);
    T_CHECK(worst_t2c <= 1, "T2 FTRV form vs C reference: %d", worst_t2c);

    /* the octahedral decode of 16-bit components */
    for (i = 0u; i < 20000u; i++) {
        float n[3], u, v, o[3];
        double ang;

        if (i < 6u) memcpy(n, axes[i], sizeof n); else rand_unit(n);
        shz_dce_normal_oct_encode(n, &u, &v);
        u = (float)(int)(u * 32767.0f + (u >= 0.0f ? 0.5f : -0.5f)) * (1.0f / 32767.0f);
        v = (float)(int)(v * 32767.0f + (v >= 0.0f ? 0.5f : -0.5f)) * (1.0f / 32767.0f);
        shz_dce_normal_oct_decode(u, v, o);
        ang = sqrt(((double)o[0] - n[0]) * ((double)o[0] - n[0]) + ((double)o[1] - n[1]) * ((double)o[1] - n[1]) + ((double)o[2] - n[2]) * ((double)o[2] - n[2]))
              * 57.29577951308232;                       /* the chord (an arc cosine of a dot near 1 would only show float rounding) */
        if (ang > worst_oct) worst_oct = ang;
        T_CHECK(fabs((double)o[0] * o[0] + (double)o[1] * o[1] + (double)o[2] * o[2] - 1.0) < 1e-5, "oct length");
    }
    T_CHECK(worst_oct < 0.01, "oct angle error %g degrees", worst_oct);

    printf("worst: vector %.5f, dot %.5f, T1 byte %d (SH4ZAM form %d), T2 byte %d (FTRV form %d), oct %.5f deg\n",
           worst_vec, worst_dot, worst_byte, worst_sh4zam, worst_t2, worst_t2c, worst_oct);
    return t_done("normal_test");
}
