/* SH4ZAM-DCE: the perpendicular of a 2D vector
   shz_dce_vec2.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM
*/

/** \file    shz_dce_vec2.h
    \brief   A quarter turn of a 2D vector, left or right, with no angle.

    SH4ZAM has shz_vec3_perp and a rotation of a 2D vector by a 16-bit angle (shz_vec2_rotate_u16), but no 2D perpendicular. A
    quarter turn through the rotation takes a sine and cosine lookup and four multiplies and gives the swap only to within their
    rounding (the test prints how far). The perpendicular itself is a swap and one negate: exact, no angle, no arithmetic that rounds.

    shz_dce_vec2_perp:    (x, y) -> (-y, x), a quarter turn counter-clockwise (y up). The left-hand normal of a line direction.
    shz_dce_vec2_perp_cw: (x, y) -> (y, -x), a quarter turn clockwise. The right-hand normal.

    The two are exact: the output holds the input's own floats, with a sign flipped. A NaN or an infinity moves with its lane.
    Applying one then the other gives the input back, and the dot of a vector with its perpendicular is zero (a product of a
    float with its own negation: exactly 0 for a finite input, up to the sign of the zero).
    Each has a plain-C reference with the _c suffix, which is the same code: there is no asm, the compiler's FNEG and moves are the
    whole cost.

    The effect: nothing on screen. The normal of a screen-space line or a 2D edge for a ribbon, a thick line or a 2D clip.
    Use it for: the offset of a line's two sides, a wall's normal in a plan view, a strafe direction from a facing.
*/

#ifndef SHZ_DCE_VEC2_H
#define SHZ_DCE_VEC2_H

#include "shz_dce_cdefs.h"

#ifdef __cplusplus
extern "C" {
#endif

/** \brief The left-hand perpendicular of `v`: (-y, x). Exact. */
SHZ_FORCE_INLINE shz_vec2_t shz_dce_vec2_perp(shz_vec2_t v) SHZ_NOEXCEPT {
    return shz_vec2_init(-v.y, v.x);
}

/** \brief The right-hand perpendicular of `v`: (y, -x). Exact. */
SHZ_FORCE_INLINE shz_vec2_t shz_dce_vec2_perp_cw(shz_vec2_t v) SHZ_NOEXCEPT {
    return shz_vec2_init(v.y, -v.x);
}

/** \brief Plain-C reference of shz_dce_vec2_perp, on floats in an array (x, y), out may be in. */
SHZ_FORCE_INLINE void shz_dce_vec2_perp_c(float out[2], const float in[2]) SHZ_NOEXCEPT {
    const float x = in[0], y = in[1];

    out[0] = -y;
    out[1] = x;
}

/** \brief Plain-C reference of shz_dce_vec2_perp_cw, on floats in an array (x, y), out may be in. */
SHZ_FORCE_INLINE void shz_dce_vec2_perp_cw_c(float out[2], const float in[2]) SHZ_NOEXCEPT {
    const float x = in[0], y = in[1];

    out[0] = y;
    out[1] = -x;
}

#ifdef __cplusplus
}
#endif

#endif /* SHZ_DCE_VEC2_H */
