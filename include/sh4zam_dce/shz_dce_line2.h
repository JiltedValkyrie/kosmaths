/* SH4ZAM-DCE: a 2D line segment clipped to a rectangle
   shz_dce_line2.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM
*/

/** \file    shz_dce_line2.h
    \brief   Liang-Barsky clip of a segment against an axis-aligned rectangle, returning the part of the segment that stays as two
             parameters.

    SH4ZAM clips in 3D (the frustum) and has no 2D line clip (searched in its headers), so this is new.

    The segment runs from a to b; a point on it is a + t (b - a), t in 0 .. 1. Each of the rectangle's four edges keeps the part
    of the line on its inner side. Moving along the segment, an edge the segment enters raises the start t0, an edge it leaves lowers
    the end t1. The edges that the segment runs parallel to (their step is zero) keep all of it or none of it, by which side a lies on.
    The result is the interval [t0, t1]; the caller works out the two end points itself, a + t0 (b - a) and a + t1 (b - a). An end that
    was not cut has t = 0 or t = 1 exactly, so a's own bits come back.

    Rectangle: a float[4] (x0, y0, x1, y1), the minimum corner and the maximum corner, BOTH INCLUSIVE, with x0 <= x1 and y0 <= y1.
    Which way y points does not matter (the maths is on the numbers). A segment that only touches the rectangle at a point or along
    an edge is kept (t0 == t1, or a run along the edge). A segment of no length (a == b) inside the rectangle or on its border is kept
    with t0 = 0 and t1 = 1; one outside is rejected.

    Return: 1 when part of the segment is inside (t[0], t[1] set, t[0] <= t[1]), 0 when none is (t is not written). A NaN in an
    end point gives 0 (the rectangle's four numbers must be numbers). An infinite end point gives 0 or a correct interval according to the numbers; do not rely on it.

    Error: each cut t is q x (1 / p) with SH4ZAM's reciprocal (shz_invf, FSRRA based on the SH-4; one reciprocal an axis), so the cut end point can sit a few
    units in the last place of t off the edge, inside or outside it. A caller that must be strictly inside clamps the end point to the
    rectangle. The accepted or rejected answer of a segment that passes within that margin of a corner can differ from the exact one.
    Bit-identical to the plain-division form: NO (the reciprocal rounds differently); the test checks the margin in double.

    No assembly: four reciprocals and compares, and the compiler's code is the cost. The routine has a plain-C reference with the _c
    suffix (SH4ZAM's own divide replaced by the C division), which the host test compares against; the dispatch is the same code as
    the fast form.

    The effect: nothing on screen. A line, a laser, a HUD or a map rule kept inside a window, no vertex drawn off it.
    Use it for: the screen's or a panel's edge, a clipped debug line, a thick line's centre before its two sides are made.
*/

#ifndef SHZ_DCE_LINE2_H
#define SHZ_DCE_LINE2_H

#include "shz_dce_cdefs.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A NaN, tested on its bits (a compare folds away under fast-math). */
SHZ_FORCE_INLINE int shz_dce_line2_nan_(float x) SHZ_NOEXCEPT {
    uint32_t u;

    __builtin_memcpy(&u, &x, sizeof u);
    return (u & 0x7fffffffu) > 0x7f800000u;
}

/* One edge of the clip: p is the step toward the outside, q the distance of a inside it, inv_p the reciprocal of p (unused when p is 0).
   Returns 0 to reject. */
SHZ_FORCE_INLINE int shz_dce_line2_edge_(float p, float q, float inv_p, float *t0, float *t1) SHZ_NOEXCEPT {
    if (p == 0.0f) return q >= 0.0f;                    /* parallel: kept whole if a is on the inner side */
    {
        const float r = q * inv_p;

        if (p < 0.0f) { if (r > *t0) *t0 = r; }
        else          { if (r < *t1) *t1 = r; }
    }
    return 1;
}

/** \brief Clip the segment a to b against `rect` (x0, y0, x1, y1, both ends inclusive). 1 and t[0] <= t[1] when part stays, else 0.
    \param t     Out: the start and end parameters, 0 .. 1. Not written on a 0 return.
    \param a,b   The end points (x, y). Any alignment of 4.
    \param rect  The rectangle's min and max corners. Any alignment of 4. */
SHZ_INLINE int shz_dce_line2_clip(float t[2], const float a[2], const float b[2], const float rect[4]) SHZ_NOEXCEPT {
    const float dx = b[0] - a[0], dy = b[1] - a[1];
    const float ix = dx == 0.0f ? 0.0f : shz_invf(dx), iy = dy == 0.0f ? 0.0f : shz_invf(dy);       /* one reciprocal an axis */
    float t0 = 0.0f, t1 = 1.0f;

    if (shz_dce_line2_nan_(a[0]) | shz_dce_line2_nan_(a[1]) | shz_dce_line2_nan_(b[0]) | shz_dce_line2_nan_(b[1])) return 0;

    if (!shz_dce_line2_edge_(-dx, a[0] - rect[0], -ix, &t0, &t1)) return 0;
    if (!shz_dce_line2_edge_( dx, rect[2] - a[0],  ix, &t0, &t1)) return 0;
    if (!shz_dce_line2_edge_(-dy, a[1] - rect[1], -iy, &t0, &t1)) return 0;
    if (!shz_dce_line2_edge_( dy, rect[3] - a[1],  iy, &t0, &t1)) return 0;
    if (!(t0 <= t1)) return 0;
    t[0] = t0; t[1] = t1;
    return 1;
}

/** \brief Plain-C reference of shz_dce_line2_clip: the same steps with the C division. */
SHZ_INLINE int shz_dce_line2_clip_c(float t[2], const float a[2], const float b[2], const float rect[4]) SHZ_NOEXCEPT {
    const float dx = b[0] - a[0], dy = b[1] - a[1];
    const float p[4] = { -dx, dx, -dy, dy };
    const float q[4] = { a[0] - rect[0], rect[2] - a[0], a[1] - rect[1], rect[3] - a[1] };
    float t0 = 0.0f, t1 = 1.0f;
    unsigned k;

    if (shz_dce_line2_nan_(a[0]) | shz_dce_line2_nan_(a[1]) | shz_dce_line2_nan_(b[0]) | shz_dce_line2_nan_(b[1])) return 0;
    for (k = 0u; k < 4u; k++) {
        if (p[k] == 0.0f) { if (!(q[k] >= 0.0f)) return 0; continue; }
        {
            const float r = q[k] / p[k];

            if (p[k] < 0.0f) { if (r > t0) t0 = r; }
            else             { if (r < t1) t1 = r; }
        }
    }
    if (!(t0 <= t1)) return 0;
    t[0] = t0; t[1] = t1;
    return 1;
}

#ifdef __cplusplus
}
#endif

#endif /* SHZ_DCE_LINE2_H */
