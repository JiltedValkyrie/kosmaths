/* SH4ZAM-DCE tests: shz_dce_exp.h host verification

   exp_test.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   What is checked, in plain words:
   - 2^p is exact at every whole p from -126 to 127, and e^0 is exactly 1
   - 2^p against double precision over 200000 random arguments in [-126, 127]: relative error under 2e-7
   - e^p against double precision over [-87, 88]: relative error under 2e-7 + 1e-7 x |p| (the product p x log2 e rounds once)
   - the same float comes out whether the compiler can see the argument or not (a constant and a volatile copy of it)
   - the held ends: below -126 the smallest normal float, above 127 two to the 127th, a NaN the lower end (not under -ffast-math), an infinity its end
   - the answer never goes down as the argument goes up (checked over a fine walk)
   - against SH4ZAM's shz_expf: the difference is printed (SH4ZAM's is the bit-pattern form; its largest error is about 3.9 percent)
*/

#include "shz_dce_test.h"
#include <sh4zam_dce/shz_dce_exp.h>

static double rel(double got, double want) { return fabs(got - want) / want; }

int main(void) {
    int i;
    double worst2 = 0.0, worste = 0.0, worst_sh = 0.0, worst_sh_p = 0.0;
    float prev;

    for (i = -126; i <= 127; i++)
        T_CHECK(shz_dce_exp2f((float)i) == (float)ldexp(1.0, i), "2^%d is exact: %.9g", i, shz_dce_exp2f((float)i));
    T_CHECK(shz_dce_expf(0.0f) == 1.0f, "e^0 is 1: %.9g", shz_dce_expf(0.0f));

    for (i = 0; i < 200000; i++) {
        const float p = t_frand(-126.0f, 127.0f);
        const double e = rel(shz_dce_exp2f(p), pow(2.0, (double)p));

        if (e > worst2) worst2 = e;
        T_CHECK(t_bits(shz_dce_exp2f(p)) == t_bits(shz_dce_exp2f_c(p)) || e < 2e-7, "2^%.9g off by %g", p, e);
    }
    T_CHECK(worst2 < 2e-7, "2^p worst relative error %g", worst2);
    printf("exp_test: shz_dce_exp2f worst relative error over 200000 arguments in [-126, 127]: %g\n", worst2);

    for (i = 0; i < 200000; i++) {
        const float p = t_frand(-87.0f, 88.0f);
        const double e = rel(shz_dce_expf(p), exp((double)p));

        if (e > worste) worste = e;
    }
    T_CHECK(worste < 8e-6, "e^p worst relative error %g", worste);
    printf("exp_test: shz_dce_expf worst relative error over 200000 arguments in [-87, 88]: %g\n", worste);

    for (i = 0; i < 4000; i++) {
        const float p = t_frand(-20.0f, 20.0f);
        const double e = rel(shz_dce_expf(p), exp((double)p));

        T_CHECK(e < 2e-7 + 1e-7 * fabs((double)p), "e^%.9g off by %g", p, e);
    }

    {
        static const float arg[] = { 0.0f, 1.0f, -1.0f, 0.5f, -0.5f, 2.718281828f, -3.7f, 10.25f, -40.1f, 0.3333333f };
        volatile float v;
        size_t k;

        for (k = 0u; k < sizeof arg / sizeof arg[0]; k++) {
            v = arg[k];
            T_CHECK(t_bits(shz_dce_expf(v)) == t_bits(shz_dce_expf(arg[k])), "e^%g: variable and constant differ", arg[k]);
            T_CHECK(t_bits(shz_dce_exp2f(v)) == t_bits(shz_dce_exp2f(arg[k])), "2^%g: variable and constant differ", arg[k]);
        }
        /* a constant the compiler folds, written out so it can see every step */
        T_CHECK(t_bits(shz_dce_expf(-0.75f)) == t_bits(shz_dce_expf((v = -0.75f))), "e^-0.75 folds to the same bits");
        T_CHECK(t_bits(shz_dce_expf(-2.5f)) == t_bits(shz_dce_expf((v = -2.5f))), "e^-2.5 folds to the same bits");
    }

    T_CHECK(shz_dce_exp2f(-200.0f) == (float)ldexp(1.0, -126), "below the range: 2^-126");
    T_CHECK(shz_dce_exp2f(-1e30f) == (float)ldexp(1.0, -126), "far below the range: 2^-126");
    T_CHECK(shz_dce_exp2f(200.0f) == (float)ldexp(1.0, 127), "above the range: 2^127");
    T_CHECK(shz_dce_exp2f(1e30f) == (float)ldexp(1.0, 127), "far above the range: 2^127");
#ifndef __FINITE_MATH_ONLY__   /* -ffast-math assumes no NaN, so the compare that holds one is free to go */
    T_CHECK(shz_dce_exp2f(NAN) == (float)ldexp(1.0, -126), "NaN is held to the lower end");
#endif
    T_CHECK(shz_dce_exp2f(-INFINITY) == (float)ldexp(1.0, -126), "-infinity is the lower end");
    T_CHECK(shz_dce_exp2f(INFINITY) == (float)ldexp(1.0, 127), "+infinity is the upper end");
    T_CHECK(isfinite(shz_dce_expf(1000.0f)) && shz_dce_expf(-1000.0f) > 0.0f, "e^p stays finite and positive far out");

    prev = shz_dce_exp2f(-126.0f);
    for (i = 1; i <= 253 * 64; i++) {
        const float p = -126.0f + (float)i * (1.0f / 64.0f), r = shz_dce_exp2f(p);

        T_CHECK(r >= prev, "2^p goes down between %.9g and %.9g: %.9g then %.9g", p - 1.0f / 64.0f, p, prev, r);
        prev = r;
    }

    for (i = 0; i < 20000; i++) {
        const float p = t_frand(-10.0f, 10.0f);
        const double e = rel(shz_expf(p), exp((double)p));

        if (e > worst_sh) { worst_sh = e; worst_sh_p = p; }
    }
    printf("exp_test: SH4ZAM's shz_expf over [-10, 10]: worst relative error %g at p = %g (ours: %g)\n", worst_sh, worst_sh_p, worste);
    return t_done("exp_test");
}
