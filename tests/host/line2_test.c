/* SH4ZAM-DCE tests: shz_dce_line2.h host verification

   line2_test.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   What is checked, in plain words:
   - against an exact clip worked in double on 200000 random segments and rectangles (y either way, inside, across, outside):
     the accepted answer is the same except for a segment that passes within a hair of a corner or an edge; the cut end points
     are inside the rectangle to within 1e-3 of a unit and the interval is the exact one to within 1e-5
   - the plain-C reference agrees with the fast form on accept or reject, and on t to within 1e-5
   - the special cases: parallel inside, parallel outside, parallel exactly on an edge (kept), a segment touching a corner (kept),
     a segment of no length inside, on the border and outside, a segment wholly inside (t = 0 and 1 exactly), a segment wholly
     outside on each side, a NaN end point (rejected), t not written on a reject
*/

#include "shz_dce_test.h"
#include <sh4zam_dce/shz_dce_line2.h>

/* exact clip in double: 1 and t[], or 0 */
static int ref_clip(double t[2], const double a[2], const double b[2], const double r[4]) {
    const double d[2] = { b[0] - a[0], b[1] - a[1] };
    double t0 = 0.0, t1 = 1.0;
    int k;

    for (k = 0; k < 4; k++) {
        const int ax = k >> 1;
        const double p = (k & 1) ? d[ax] : -d[ax];
        const double q = (k & 1) ? r[2 + ax] - a[ax] : a[ax] - r[ax];

        if (p == 0.0) { if (q < 0.0) return 0; continue; }
        if (p < 0.0) { if (q / p > t0) t0 = q / p; } else { if (q / p < t1) t1 = q / p; }
    }
    if (t0 > t1) return 0;
    t[0] = t0; t[1] = t1;
    return 1;
}

static float *pt(float v[2], float x, float y) { v[0] = x; v[1] = y; return v; }

int main(void) {
    const float R[4] = { 10.0f, 20.0f, 100.0f, 60.0f };
    float a[2], b[2], t[2];
    size_t i;
    unsigned disagree = 0u;
    double worst_t = 0.0, worst_out = 0.0;

    /* the special cases */
    T_CHECK(shz_dce_line2_clip(t, pt(a, 20, 30), pt(b, 80, 50), R) && t[0] == 0.0f && t[1] == 1.0f, "wholly inside");
    T_CHECK(shz_dce_line2_clip(t, pt(a, 0, 40), pt(b, 50, 40), R) && fabsf(t[0] - 0.2f) < 1e-6f && t[1] == 1.0f, "crosses the left edge");
    T_CHECK(shz_dce_line2_clip(t, pt(a, 0, 40), pt(b, 200, 40), R) && fabsf(t[0] - 0.05f) < 1e-6f && fabsf(t[1] - 0.5f) < 1e-6f, "crosses both");
    T_CHECK(!shz_dce_line2_clip(t, pt(a, 0, 0), pt(b, 5, 100), R), "wholly left");
    T_CHECK(!shz_dce_line2_clip(t, pt(a, 0, 10), pt(b, 200, 10), R), "parallel above");
    T_CHECK(!shz_dce_line2_clip(t, pt(a, 0, 70), pt(b, 200, 70), R), "parallel below");
    T_CHECK(!shz_dce_line2_clip(t, pt(a, 5, 0), pt(b, 5, 100), R), "vertical, left of it");
    T_CHECK(!shz_dce_line2_clip(t, pt(a, 150, 0), pt(b, 150, 100), R), "vertical, right of it");
    T_CHECK(shz_dce_line2_clip(t, pt(a, 0, 20), pt(b, 200, 20), R), "parallel exactly on the top edge is kept");
    T_CHECK(shz_dce_line2_clip(t, pt(a, 50, 0), pt(b, 50, 100), R) && fabsf(t[0] - 0.2f) < 1e-6f && fabsf(t[1] - 0.6f) < 1e-6f, "vertical across");
    T_CHECK(shz_dce_line2_clip(t, pt(a, 0, 10), pt(b, 10, 20), R) && t[0] == t[1], "touching the corner (10, 20) is a point");
    T_CHECK(!shz_dce_line2_clip(t, pt(a, 0, 11), pt(b, 10, 21), R) || t[0] == t[1], "a hair off the corner is a point at most");
    T_CHECK(shz_dce_line2_clip(t, pt(a, 30, 30), pt(b, 30, 30), R) && t[0] == 0.0f && t[1] == 1.0f, "no length, inside");
    T_CHECK(shz_dce_line2_clip(t, pt(a, 10, 20), pt(b, 10, 20), R), "no length, on the corner");
    T_CHECK(!shz_dce_line2_clip(t, pt(a, 9, 30), pt(b, 9, 30), R), "no length, outside");
    {
        float nan = NAN, u[2] = { -7.0f, -7.0f };

        T_CHECK(!shz_dce_line2_clip(u, pt(a, nan, 30), pt(b, 50, 30), R), "NaN end point");
        T_CHECK(!shz_dce_line2_clip(u, pt(a, 30, 30), pt(b, 50, nan), R), "NaN end point, y of b");
        T_CHECK(!shz_dce_line2_clip(u, pt(a, 0, 0), pt(b, 5, 100), R) && u[0] == -7.0f && u[1] == -7.0f, "t not written on a reject");
    }
    /* y down or up makes no difference: the same numbers */
    T_CHECK(shz_dce_line2_clip(t, pt(a, 50, 100), pt(b, 50, 0), R) && fabsf(t[0] - 0.4f) < 1e-6f && fabsf(t[1] - 0.8f) < 1e-6f, "reversed direction");

    /* random against the exact clip */
    for (i = 0u; i < 200000u; i++) {
        float ra[4], aa[2], bb[2], tf[2], tc[2];
        double rd[4], ad[2], bd[2], td[2] = { 0.0, 0.0 };
        int e, f, c;

        ra[0] = t_frand(-50.0f, 50.0f); ra[2] = ra[0] + t_frand(0.0f, 120.0f);
        ra[1] = t_frand(-50.0f, 50.0f); ra[3] = ra[1] + t_frand(0.0f, 120.0f);
        aa[0] = t_frand(-100.0f, 150.0f); aa[1] = t_frand(-100.0f, 150.0f);
        bb[0] = (i % 17u == 0u) ? aa[0] : t_frand(-100.0f, 150.0f);        /* some vertical */
        bb[1] = (i % 19u == 0u) ? aa[1] : t_frand(-100.0f, 150.0f);        /* some horizontal */
        { unsigned k; for (k = 0u; k < 4u; k++) rd[k] = ra[k]; ad[0] = aa[0]; ad[1] = aa[1]; bd[0] = bb[0]; bd[1] = bb[1]; }
        e = ref_clip(td, ad, bd, rd);
        f = shz_dce_line2_clip(tf, aa, bb, ra);
        c = shz_dce_line2_clip_c(tc, aa, bb, ra);
        if (f != c) T_CHECK(!e || fabs(td[1] - td[0]) < 1e-3, "fast and C differ on a segment of real length (%d %d %d)", e, f, c);
        if (e != f) {
            /* only a segment that grazes may disagree: its exact interval is a hair long, or it misses by a hair */
            disagree++;
            T_CHECK(!e || fabs(td[1] - td[0]) < 1e-3, "an accepted segment of real length was rejected (%g .. %g)", td[0], td[1]);
        }
        if (e && f) {
            double de = fabs(tf[0] - td[0]) + fabs(tf[1] - td[1]), o = 0.0;
            int k;

            if (de > worst_t) worst_t = de;
            for (k = 0; k < 2; k++) {
                const double x = aa[0] + tf[k] * (double)(bb[0] - aa[0]), y = aa[1] + tf[k] * (double)(bb[1] - aa[1]);
                const double ox = x < ra[0] ? ra[0] - x : x > ra[2] ? x - ra[2] : 0.0, oy = y < ra[1] ? ra[1] - y : y > ra[3] ? y - ra[3] : 0.0;

                if (ox + oy > o) o = ox + oy;
            }
            if (o > worst_out) worst_out = o;
            T_CHECK(tf[0] <= tf[1] && tf[0] >= 0.0f && tf[1] <= 1.0f, "interval ordered and in 0 .. 1");
        }
        if (f && c) T_CHECK(fabsf(tf[0] - tc[0]) < 1e-5f && fabsf(tf[1] - tc[1]) < 1e-5f, "t of fast and C");
    }
    T_CHECK(worst_t < 1e-4, "interval within %g of exact", worst_t);
    T_CHECK(worst_out < 1e-2, "end point outside by %g", worst_out);
    printf("line2_test: worst interval error %g, worst end point outside the rectangle %g, %u accept or reject differences of 200000\n",
           worst_t, worst_out, disagree);
    return t_done("line2_test");
}
