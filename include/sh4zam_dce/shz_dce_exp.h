/* SH4ZAM-DCE: exponentials with one code path
   shz_dce_exp.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM
*/

/** \file    shz_dce_exp.h
    \brief   2^p and e^p to a float's last bit or two, the same code whether the argument is known at compile time or not.

    SH4ZAM's shz_expf and shz_pow2f build the answer from the float's bit pattern: straight lines between the powers of two, a
    relative error of up to 3.9 percent (exp(0) reads about 0.971). Both also return the compiler's exact builtin when the argument is
    a compile-time constant, so the same call is exact on a constant and 3.9 percent off on a variable: two calls that look alike can
    differ, and a test that folds one and not the other disagrees with itself. These two have no such branch: the argument is split
    into a whole number n and a fraction f in [0, 1), 2^f is a degree-5 polynomial in f (Horner, five multiply-adds), and 2^n is made
    by writing n into the exponent bits. A constant argument that the compiler folds gives the same float the run-time code gives.

    shz_dce_exp2f(p): 2^p. Exact at every whole p (the polynomial's first term is exactly 1). Relative error under 2e-7 in the host
                      test (a float's own rounding is 6e-8). p is held to [-126, 127]: below -126 the answer is the smallest normal
                      float, 2^-126 (about 1.2e-38, which is 0 for any colour); above 127 it is 2^127. A NaN is held to -126 too, except under
                      -ffast-math, which assumes there is none.
    shz_dce_expf(p):  e^p as shz_dce_exp2f(p x log2 e). The product rounds once, so the relative error grows with |p|: under 2e-7
                      near 0, about 4e-6 at |p| = 87. Held to the same range, so e^p is smallest-normal below p = -87.3 and 2^127
                      above p = 88.0.
    Each has a plain-C reference with the _c suffix: the same arithmetic in double precision with the C library's exp2 (host test only,
    never on the console).

    The effect: nothing on screen. Smooth falloffs, fog and absorption terms, any e^-x that a picture or a sum of lights is made of.
    Use it for: where SH4ZAM's shz_expf is too far off, or where a result must not depend on whether the compiler saw the argument.
    Not for: an argument that is always a small whole number (use shz_powif) or a bounded range with a table.
*/

#ifndef SHZ_DCE_EXP_H
#define SHZ_DCE_EXP_H

#include "shz_dce_cdefs.h"

#ifdef __cplusplus
extern "C" {
#endif

/** \brief 2^p, held to p in [-126, 127]. One code path; exact at whole p. */
SHZ_FORCE_INLINE float shz_dce_exp2f(float p) SHZ_NOEXCEPT {
    uint32_t bits;
    float    scale, f, r;
    int32_t  n;

    if (!(p > -126.0f)) p = -126.0f;
    if (p > 127.0f) p = 127.0f;
    n = (int32_t)p;
    n -= (int32_t)(p < (float)n);
    f = p - (float)n;
    r = shz_fmaf(f, 0.001867105146468154f, 0.00901708298533553f);
    r = shz_fmaf(f, r, 0.05579987568265514f);
    r = shz_fmaf(f, r, 0.24016446027605634f);
    r = shz_fmaf(f, r, 0.6931513109975515f);
    r = shz_fmaf(f, r, 1.0f);
    bits = (uint32_t)(n + 127) << 23;
    memcpy(&scale, &bits, sizeof scale);
    return r * scale;
}

/** \brief e^p, held to the range of shz_dce_exp2f. One code path. */
SHZ_FORCE_INLINE float shz_dce_expf(float p) SHZ_NOEXCEPT {
    return shz_dce_exp2f(p * 1.4426950408889634f);
}

/** \brief Plain-C reference of shz_dce_exp2f: the C library's exp2 in double precision, the same hold on p (host test only). */
SHZ_FORCE_INLINE float shz_dce_exp2f_c(float p) SHZ_NOEXCEPT {
    double d = (double)p;

    if (!(d > -126.0)) d = -126.0;
    if (d > 127.0) d = 127.0;
    return (float)__builtin_exp2(d);
}

/** \brief Plain-C reference of shz_dce_expf: the C library's exp in double precision, held to the same range (host test only). */
SHZ_FORCE_INLINE float shz_dce_expf_c(float p) SHZ_NOEXCEPT {
    double d = (double)p * 1.4426950408889634;

    if (!(d > -126.0)) d = -126.0;
    if (d > 127.0) d = 127.0;
    return (float)__builtin_exp2(d);
}

#ifdef __cplusplus
}
#endif

#endif /* SHZ_DCE_EXP_H */
