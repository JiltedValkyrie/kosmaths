/* SH4ZAM-DCE tests: shz_dce_vec2.h host verification

   vec2_test.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   What is checked, in plain words:
   - the left and right perpendicular are exact: (-y, x) and (y, -x), bit for bit, over random, huge, tiny and zero inputs
   - the plain-C references give the same bits as the vector forms, and may write over their input
   - one turn then the other gives the input back; four left turns give the input back
   - the dot of a vector with its perpendicular is zero, and its length is unchanged
   - a NaN or an infinity moves with its lane and never reaches the other one
   - against SH4ZAM's rotation by a quarter turn (16384): within the sine's error, never exact in general
*/

#include "shz_dce_test.h"
#include <sh4zam_dce/shz_dce_vec2.h>

static uint32_t bits(float f) { uint32_t u; memcpy(&u, &f, sizeof u); return u; }

static int same(float a, float b) { return bits(a) == bits(b); }

int main(void) {
    static const float edge[] = { 0.0f, -0.0f, 1.0f, -1.0f, 1e-30f, -1e30f, 3.0e38f, -3.0e38f, 123.456f };
    size_t i, j;
    double worst_rot = 0.0;

    for (i = 0u; i < sizeof edge / sizeof edge[0]; i++)
        for (j = 0u; j < sizeof edge / sizeof edge[0]; j++) {
            const shz_vec2_t v = shz_vec2_init(edge[i], edge[j]);
            const shz_vec2_t l = shz_dce_vec2_perp(v), r = shz_dce_vec2_perp_cw(v);
            float a[2] = { edge[i], edge[j] }, b[2] = { edge[i], edge[j] };

            T_CHECK(same(l.x, -edge[j]) && same(l.y, edge[i]), "perp (%g, %g)", edge[i], edge[j]);
            T_CHECK(same(r.x, edge[j]) && same(r.y, -edge[i]), "perp_cw (%g, %g)", edge[i], edge[j]);
            shz_dce_vec2_perp_c(a, a);
            shz_dce_vec2_perp_cw_c(b, b);
            T_CHECK(same(a[0], l.x) && same(a[1], l.y), "perp_c in place (%g, %g)", edge[i], edge[j]);
            T_CHECK(same(b[0], r.x) && same(b[1], r.y), "perp_cw_c in place (%g, %g)", edge[i], edge[j]);
        }

    for (i = 0u; i < 20000u; i++) {
        const shz_vec2_t v = shz_vec2_init(t_frand(-100.0f, 100.0f), t_frand(-100.0f, 100.0f));
        const shz_vec2_t l = shz_dce_vec2_perp(v), r = shz_dce_vec2_perp_cw(v);
        const shz_vec2_t back = shz_dce_vec2_perp_cw(l), four = shz_dce_vec2_perp(shz_dce_vec2_perp(l));
        const shz_vec2_t twice = shz_dce_vec2_perp(shz_dce_vec2_perp(v));
        const shz_vec2_t rot = shz_vec2_rotate_u16(v, 16384u);
        const double dot = (double)v.x * l.x + (double)v.y * l.y;
        double e;

        T_CHECK(same(back.x, v.x) && same(back.y, v.y), "cw undoes ccw");
        T_CHECK(same(twice.x, -v.x) && same(twice.y, -v.y), "two turns negate");
        T_CHECK(same(four.x, r.x) && same(four.y, r.y), "three left turns are one right turn");
        T_CHECK(same(r.x, -l.x) && same(r.y, -l.y), "the two perpendiculars are opposite");
        T_CHECK(dot == 0.0, "dot with perp is zero (%g)", dot);
        T_CHECK(same(l.x * l.x + l.y * l.y, v.x * v.x + v.y * v.y), "length unchanged");
        e = fabs((double)rot.x - l.x) + fabs((double)rot.y - l.y);
        if (e > worst_rot) worst_rot = e;
    }
    /* the rotation by a quarter turn is the perpendicular to within the sine and cosine's error (about 1e-4 of the length here) */
    T_CHECK(worst_rot < 0.05, "rotation by 16384 is within %g of the perp", worst_rot);
    printf("vec2_test: worst |rotate_u16(v, 16384) - perp(v)| over 20000 vectors of length up to 141: %g\n", worst_rot);

    {
        const shz_vec2_t n = shz_dce_vec2_perp(shz_vec2_init(NAN, 2.0f));
        const shz_vec2_t m = shz_dce_vec2_perp(shz_vec2_init(1.0f, INFINITY));

        T_CHECK(same(n.x, -2.0f) && (bits(n.y) & 0x7fffffffu) > 0x7f800000u, "NaN stays in its lane");
        T_CHECK(bits(m.x) == 0xff800000u && same(m.y, 1.0f), "infinity stays in its lane, sign flipped");
    }
    return t_done("vec2_test");
}
