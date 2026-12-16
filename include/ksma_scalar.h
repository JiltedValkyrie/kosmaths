/* KOSMOS Maths: plain single-precision scalar operations

   ksma_scalar.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM
*/

/** \file    ksma_scalar.h
    \brief   ksma_mulf: one IEEE single-precision multiply, a * b, as a function that inlines.

    Use a plain C expression if it is enough. This routine exists so that the code which names
    the other ksma_ scalar routines can name a multiply too, and so the tests have one name to
    check against a * b.

    Alignment: none (values in registers).
    Error bound: none. The result is the correctly rounded product of the two inputs, the same
      as the C expression a * b under strict IEEE flags. Special values follow the FPU's own
      rules, the same as the C expression.
    Bit-identical to a * b: yes, except for the payload of a NaN, which is a NaN in both. The
      host test (tests/host/scalar_test.c) checks it over random floats and the special values.
      The SH-4 check (tests/sh4/scalar_check.c) checks the SH-4 build over arrays.
    Disassembly. Two functions were compiled with sh-elf-gcc -ml -m4-single -O2 -S:
      f1(a, b) { return ksma_mulf(a, b); }
      f2(a, b) { return shz_fmaf(a, b, 0.0f); }
      - Strict flags (-fno-fast-math -ffp-contract=off):
        f1 is fmov fr5,fr0, then fmul fr4,fr0 in the rts delay slot. Two FPU instructions.
        f2 is fmov fr5,fr0, fldi0 fr1, fmac fr0,fr4,fr1 (fr1 += fr0 * fr4), then fmov fr1,fr0
        in the rts delay slot. Four FPU instructions: FMAC needs its multiplicand in fr0, and
        the zero load is the addend.
      - -ffast-math -ffp-contract=fast: f1 and f2 are the same: fmov fr5,fr0, then fmul fr4,fr0
        in the rts delay slot. The compiler drops the + 0.0f in f2 under these flags.
    Cycles: not timed.

    Version: v0.10
    The effect: the product of two floats as one FMUL, with no extra work around it.
    Use it for: code that wants the multiply under a ksma_ name next to the other scalar
      routines. Do not use it in place of a * b where a * b is clear.
*/

#ifndef KSMA_SCALAR_H
#define KSMA_SCALAR_H

#include "ksma_cdefs.h"

#ifdef __cplusplus
extern "C" {
#endif

/** \brief The product a * b, rounded to single precision, for the SH-4 and the host.
    Inputs: any floats. Output: a * b. No alignment. Bit-identical to a * b: yes. */
SHZ_FORCE_INLINE float ksma_mulf(float a, float b) SHZ_NOEXCEPT {
    return a * b;
}

#ifdef __cplusplus
}
#endif

#endif /* KSMA_SCALAR_H */
