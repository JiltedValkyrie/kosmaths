/* KOSMOS Maths: round-to-nearest-even float to int32

   ksma_round.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM
*/

/** \file    ksma_round.h
    \brief   Converts a single-precision float to a 32-bit signed integer using IEEE-754
             round-to-nearest, ties-to-even.

    Values that are NaN, infinite, or outside [-2147483648.5, 2147483647.5) return
    INT32_MIN (0x80000000). The range and NaN checks inspect the raw IEEE-754 bit pattern
    so they remain intact when compiled with -ffast-math.

    Bit-identical to IEEE-754 FE_TONEAREST / x87 fistp for all 32-bit float inputs: YES.
    Alignment: scalar by-value; no pointer access.
    Overwrites: nothing.
    Version: v0.10
*/

#ifndef KSMA_ROUND_H
#define KSMA_ROUND_H

#include <stdint.h>
#include <limits.h>
#include "ksma_cdefs.h"

#ifdef __cplusplus
extern "C" {
#endif

/** \brief Plain-C reference: IEEE-754 round-to-nearest, ties-to-even float to int32_t.
    Returns INT32_MIN for NaN, Inf, or out-of-range inputs. Bit-identical on host and SH-4. */
SHZ_FORCE_INLINE int32_t ksma_round_even_i32_c(float x) SHZ_NOEXCEPT {
    union {
        float f;
        uint32_t u;
    } cvt;
    cvt.f = x;
    const uint32_t bits = cvt.u;

    const uint32_t sign = bits >> 31;
    const uint32_t exp = (bits >> 23) & 0xFFu;
    const uint32_t frac = bits & 0x007FFFFFu;

    /* NaN or Inf (exp == 0xFF) or magnitude >= 2^31 (exp >= 127 + 31 = 158). */
    if (exp >= 158u) {
        return INT32_MIN;
    }

    /* Magnitude < 0.5 (exp < 126): rounds to 0. */
    if (exp < 126u) {
        return 0;
    }

    /* Magnitude in [0.5, 1.0) (exp == 126): ties-to-even -> 0 at 0.5, +-1 strictly above. */
    if (exp == 126u) {
        if (frac == 0u) {
            return 0;
        }
        return sign ? -1 : 1;
    }

    const uint32_t mant = 0x00800000u | frac;
    const uint32_t e = exp - 127u; /* 0 .. 30 */

    uint32_t mag;
    if (e >= 23u) {
        /* Already an exact integer. */
        mag = mant << (e - 23u);
    } else {
        const uint32_t shift = 23u - e; /* 1 .. 23 */
        const uint32_t half = 1u << (shift - 1u);
        const uint32_t rem_mask = (1u << shift) - 1u;
        const uint32_t rem = mant & rem_mask;
        mag = mant >> shift;
        if (rem > half || (rem == half && (mag & 1u) != 0u)) {
            mag += 1u;
        }
    }

    if (sign) {
        if (mag > 0x80000000u) {
            return INT32_MIN;
        }
        return (int32_t)(0u - mag);
    }
    if (mag >= 0x80000000u) {
        return INT32_MIN;
    }
    return (int32_t)mag;
}

/** \brief IEEE-754 round-to-nearest, ties-to-even float to int32_t.
    Inputs: finite or special float. Output: rounded int32_t, or INT32_MIN if out of range/NaN.
    Alignment: scalar. Error bound: exact (0 ulp). Bit-identical to ksma_round_even_i32_c: YES. */
/* kosmos:node
   id: ksma.round.even_i32
   title: Round ties-to-even i32
   call: ksma_round_even_i32
   stage: pure
   arg: x float "Value" default=0
   out: return int "Rounded"
   see: README.md
*/
SHZ_FORCE_INLINE int32_t ksma_round_even_i32(float x) SHZ_NOEXCEPT {
    return ksma_round_even_i32_c(x);
}

#ifdef __cplusplus
}
#endif

#endif /* KSMA_ROUND_H */
