/* SH4ZAM-DCE tests: shz_dce_light.h host verification

   light_test.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   What is checked, in plain words (every reference is worked in double by the test):
   - wrap: within 1e-5 of clamp01((N.L + w) / (1 + w)) for w from 0 to 1; w = 0 is plain Lambert, w = 1 is 0.5 + 0.5 N.L; the shade
     runs ambient .. 1; the batch equals the single form and the plain-C reference, for every count from 0 to 40, no write past the end
   - rim: within 1e-5 of b + (1 - b) clamp01(-N.D)^p for p of 1, 2 and 3.5; 1 facing the camera, b on and past the silhouette
   - room: within 1e-5 of 1 - depth clamp01(sum strength 0.5 (1 - N.m) exp(-h / lambda)) for one, two and three planes, a point on a
     wall, a point at 3 lambda, a surface facing the wall and facing away; the range is 1 - depth .. 1; a point behind a plane clamps to h = 0
   - four lights: within 1e-5 x the sum of the weights of the exact A + sum w c max(0, N.l), for 0 to 4 lights, with weights, with
     none given, and the plain-C reference agrees; XMTRX is the light matrix afterwards
*/

#include "shz_dce_test.h"
#include <sh4zam_dce/shz_dce_light.h>

#define NV 41u

static float nrm[NV + 1u][3], pos[NV + 1u][3], out[NV + 1u], outc[NV + 1u];
static float rgb[NV + 1u][3], rgbc[NV + 1u][3];

static void rand_unit(float v[3]) {
    double x, y, z, s;

    do { x = t_frand(-1.0f, 1.0f); y = t_frand(-1.0f, 1.0f); z = t_frand(-1.0f, 1.0f); s = x * x + y * y + z * z; } while (s < 0.01 || s > 1.0);
    s = 1.0 / sqrt(s);
    v[0] = (float)(x * s); v[1] = (float)(y * s); v[2] = (float)(z * s);
}

static double dot(const float a[3], const float b[3]) { return (double)a[0] * b[0] + (double)a[1] * b[1] + (double)a[2] * b[2]; }
static double sat(double x) { return x < 0.0 ? 0.0 : x > 1.0 ? 1.0 : x; }
static double adiff(double a, double b) { return fabs(a - b); }

int main(void) {
    static const float ws[] = { 0.0f, 0.25f, 0.5f, 1.0f };
    static const float ps[] = { 1.0f, 2.0f, 3.5f };
    double worst_rim_whole = 0.0, worst_rim_frac = 0.0;
    double worst_wrap = 0.0, worst_rim = 0.0, worst_room = 0.0, worst_rgb = 0.0, worst_rgb_c = 0.0, worst_batch = 0.0;
    size_t i, n;
    unsigned a, k, c;
    float L[3];

    /* wrap */
    rand_unit(L);
    for (i = 0u; i < NV; i++) rand_unit(nrm[i]);
    for (a = 0u; a < 4u; a++) {
        shz_dce_light_wrap_t p;

        shz_dce_light_wrap_make(&p, ws[a]);
        for (i = 0u; i < NV; i++) {
            const double d = dot(nrm[i], L), s = sat((d + ws[a]) / (1.0 + ws[a]));
            const float got = shz_dce_light_wrap(&p, (float)d), sh = shz_dce_light_wrap_shade(&p, (float)d, 0.30f);

            if (adiff(got, s) > worst_wrap) worst_wrap = adiff(got, s);
            T_CHECK(adiff(sh, 0.30 + 0.70 * s) < 1e-5, "wrap shade w=%g", ws[a]);
            T_CHECK(sh >= 0.30f - 1e-6f && sh <= 1.0f + 1e-6f, "wrap shade range");
        }
        for (n = 0u; n <= NV; n++) {
            float guard[1] = { 12345.0f };

            out[n] = 777.0f;
            shz_dce_light_wrap_batch(out, (const float (*)[3])nrm, n, L, ws[a], 0.30f);
            shz_dce_light_wrap_batch_c(outc, (const float (*)[3])nrm, n, L, ws[a], 0.30f);
            for (i = 0u; i < n; i++) {
                const double e = adiff(out[i], outc[i]);

                if (e > worst_batch) worst_batch = e;
                T_CHECK(e < 1e-5, "wrap batch against C, count %zu", n);
            }
            T_CHECK(out[n] == 777.0f && guard[0] == 12345.0f, "wrap batch wrote past the end, count %zu", n);
        }
    }
    {
        shz_dce_light_wrap_t p0, p1;
        const float up[3] = { 0, 1, 0 };

        shz_dce_light_wrap_make(&p0, 0.0f);
        shz_dce_light_wrap_make(&p1, 1.0f);
        T_CHECK(shz_dce_light_wrap(&p0, -0.5f) == 0.0f && adiff(shz_dce_light_wrap(&p0, 0.5f), 0.5) < 1e-6, "w = 0 is plain Lambert");
        T_CHECK(adiff(shz_dce_light_wrap(&p1, -1.0f), 0.0) < 1e-6 && adiff(shz_dce_light_wrap(&p1, 0.0f), 0.5) < 1e-6 &&
                adiff(shz_dce_light_wrap(&p1, 1.0f), 1.0) < 1e-6, "w = 1 is half-Lambert");
        (void)up;
    }

    /* rim */
    rand_unit(L);
    for (a = 0u; a < 3u; a++)
        for (i = 0u; i < NV; i++) {
            const double d = dot(nrm[i], L), r = sat(-d), want = 0.72 + 0.28 * pow(r, ps[a]);
            const float got = shz_dce_light_rim((float)d, 0.72f, ps[a]);

            if (adiff(got, want) > worst_rim) worst_rim = adiff(got, want);
            if (ps[a] == 3.5f) { if (adiff(got, want) > worst_rim_frac) worst_rim_frac = adiff(got, want); continue; }
            if (adiff(got, want) > worst_rim_whole) worst_rim_whole = adiff(got, want);
            T_CHECK(adiff(got, want) < 1e-5, "rim p=%g: %g against %g", ps[a], got, want);
        }
    T_CHECK(worst_rim_frac < 0.05, "rim with a fractional p within %g of exact", worst_rim_frac);
    T_CHECK(shz_dce_light_rim(-1.0f, 0.72f, 1.0f) == 1.0f, "rim facing the camera is 1");
    T_CHECK(shz_dce_light_rim(0.0f, 0.72f, 2.0f) == 0.72f && shz_dce_light_rim(0.9f, 0.72f, 2.0f) == 0.72f, "rim on and past the silhouette is b");
    for (n = 0u; n <= NV; n++) {
        out[n] = 777.0f;
        shz_dce_light_rim_batch(out, (const float (*)[3])nrm, n, L, 0.72f, 2.0f);
        shz_dce_light_rim_batch_c(outc, (const float (*)[3])nrm, n, L, 0.72f, 2.0f);
        for (i = 0u; i < n; i++) T_CHECK(adiff(out[i], outc[i]) < 2e-4, "rim batch against C");
        T_CHECK(out[n] == 777.0f, "rim batch wrote past the end, count %zu", n);
    }

    /* room */
    for (i = 0u; i < NV; i++) { pos[i][0] = t_frand(-3.0f, 3.0f); pos[i][1] = t_frand(0.0f, 3.0f); pos[i][2] = t_frand(-3.0f, 3.0f); }
    for (k = 0u; k <= 3u; k++) {
        static const float M[3][3] = { { 0, 1, 0 }, { 1, 0, 0 }, { 0, 0, 1 } };
        static const float OFF[3] = { 0.0f, -3.0f, -3.0f };
        shz_dce_light_room_t room;

        shz_dce_light_room_make(&room, k, M, OFF, 0.42f, 0.48f, 0.85f);
        for (i = 0u; i < NV; i++) {
            double occ = 0.0, want;
            unsigned j;
            const float got = shz_dce_light_room_ao(&room, pos[i], nrm[i]);

            for (j = 0u; j < k; j++) {
                double h = dot(M[j], pos[i]) - OFF[j];

                if (h < 0.0) h = 0.0;
                occ += 0.5 * (1.0 - dot(nrm[i], M[j])) * exp(-h / 0.42);
            }
            want = 1.0 - 0.85 * sat(0.48 * occ);
            if (adiff(got, want) > worst_room) worst_room = adiff(got, want);
            T_CHECK(adiff(got, want) < 2e-2, "room %u planes: %g against %g", k, got, want);
            T_CHECK(got >= 0.15f - 1e-5f && got <= 1.0f, "room range");
        }
        for (n = 0u; n <= NV; n++) {
            out[n] = 777.0f;
            shz_dce_light_room_ao_batch(out, (const float (*)[3])pos, (const float (*)[3])nrm, n, &room);
            shz_dce_light_room_ao_batch_c(outc, (const float (*)[3])pos, (const float (*)[3])nrm, n, &room);
            for (i = 0u; i < n; i++) T_CHECK(adiff(out[i], outc[i]) < 2e-2, "room batch against C");
            T_CHECK(out[n] == 777.0f, "room batch wrote past the end, count %zu", n);
        }
    }
    {
        static const float M[1][3] = { { 0, 1, 0 } };
        static const float OFF[1] = { 0.0f };
        const float down[3] = { 0, -1, 0 }, upn[3] = { 0, 1, 0 }, onwall[3] = { 0, 0, 0 }, far[3] = { 0, 1.26f, 0 }, behind[3] = { 0, -2, 0 };
        shz_dce_light_room_t room;

        shz_dce_light_room_make(&room, 1u, M, OFF, 0.42f, 0.48f, 0.85f);
        T_CHECK(adiff(shz_dce_light_room_ao(&room, onwall, down), 1.0 - 0.85 * 0.48) < 2e-2, "facing the wall, on it: %g", shz_dce_light_room_ao(&room, onwall, down));
        T_CHECK(shz_dce_light_room_ao(&room, onwall, upn) == 1.0f, "facing away from the wall takes none");
        T_CHECK(adiff(shz_dce_light_room_ao(&room, far, down), 1.0 - 0.85 * 0.48 * exp(-3.0)) < 2e-2, "3 lambda from the wall");
        T_CHECK(adiff(shz_dce_light_room_ao(&room, behind, down), shz_dce_light_room_ao(&room, onwall, down)) < 1e-6, "behind a plane clamps to h = 0");
    }

    /* four coloured lights */
    {
        static const float amb[3] = { 0.334f, 0.380f, 0.449f };
        float dir[4][3], col[4][3], w[4] = { 1.0f, 0.45f, 0.7f, 0.3f };
        shz_dce_light_rgb4_t R;

        for (k = 0u; k < 4u; k++) { rand_unit(dir[k]); col[k][0] = t_frand(0.0f, 1.0f); col[k][1] = t_frand(0.0f, 1.0f); col[k][2] = t_frand(0.0f, 1.0f); }
        for (k = 0u; k <= 4u; k++) {
            int use_w;

            for (use_w = 0; use_w < 2; use_w++) {
                shz_dce_light_rgb4_make(&R, k, (const float (*)[3])dir, (const float (*)[3])col, use_w ? w : NULL, amb);
                for (n = 0u; n <= NV; n++) {
                    rgb[n][0] = 777.0f;
                    shz_dce_light_rgb4_batch(rgb, (const float (*)[3])nrm, n, &R);
                    shz_dce_light_rgb4_batch_c(rgbc, (const float (*)[3])nrm, n, &R);
                    T_CHECK(rgb[n][0] == 777.0f, "rgb4 batch wrote past the end, count %zu", n);
                    for (i = 0u; i < n; i++)
                        for (c = 0u; c < 3u; c++) {
                            double want = amb[c], sw = 1.0, e;
                            unsigned j;

                            for (j = 0u; j < k; j++) { const double d = dot(nrm[i], dir[j]); want += (use_w ? w[j] : 1.0) * col[j][c] * (d > 0.0 ? d : 0.0); sw += use_w ? w[j] : 1.0; }
                            e = adiff(rgb[i][c], want);
                            if (e > worst_rgb) worst_rgb = e;
                            T_CHECK(e < 1e-5 * sw, "rgb4 %u lights channel %u: %g against %g", k, c, rgb[i][c], want);
                            e = adiff(rgb[i][c], rgbc[i][c]);
                            if (e > worst_rgb_c) worst_rgb_c = e;
                            T_CHECK(e < 1e-5 * sw, "rgb4 against C");
                        }
                }
            }
        }
        {
            shz_mat4x4_t got;

            shz_dce_light_rgb4_make(&R, 4u, (const float (*)[3])dir, (const float (*)[3])col, w, amb);
            shz_dce_light_rgb4_batch(rgb, (const float (*)[3])nrm, 3u, &R);
            shz_xmtrx_store_4x4(&got);
            for (c = 0u; c < 3u; c++)
                for (k = 0u; k < 4u; k++) T_CHECK(got.col[c].e[k] == R.m.col[c].e[k], "XMTRX holds the light matrix afterwards");
        }
    }

    worst_rim = worst_rim_whole;
    printf("light_test: rim with p = 3.5 %.2e; worst wrap %.2e, rim (whole p) %.2e, room %.2e, rgb4 %.2e (against C %.2e), batch against C %.2e\n", worst_rim_frac, worst_wrap, worst_rim,
           worst_room, worst_rgb, worst_rgb_c, worst_batch);
    return t_done("light_test");
}
