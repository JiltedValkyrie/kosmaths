/* KOSMOS Maths: a ray against an upright cylinder
   ksma_ray_cylinder.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM
*/

/** \file    ksma_ray_cylinder.h
    \brief   Does a ray pass through an upright cylinder, and how far along the ray and how high up
             the cylinder is the pass.

    SH4ZAM has no ray or segment test against a cylinder (searched in its headers), so this is new.

    The cylinder stands along Y. `base` is the middle of its bottom disc; it reaches `height` above
    it and has `radius`. The ray starts at `origin` and runs along the unit vector `dir`.

    This is a closest-approach test, not an exact cylinder test: it does not find the point where
    the ray enters the side. Seen from above, the ray is a line; its closest approach to the axis
    is where the ray is judged. A ray that clips the edge is judged at that point, not at the
    point where it enters.

    All four conditions must hold for a hit (every boundary counts as a hit):
    1. The ray has a horizontal part: dir.x and dir.z are not both zero.
    2. The closest horizontal approach to the axis is at most `radius`.
    3. That point is not behind the origin (distance >= 0) and no further than `max_range`.
    4. The height of the ray there, measured from `base`, is between 0 and `height`.

    On a hit the routine returns 1 and writes `*distance` (how far along the ray, in 3D, the closest
    approach is) and `*hit_height` (the height above `base` there). On a miss it returns 0 and
    writes neither. A NaN in an input gives a miss, except under -ffast-math, which assumes there
    is none.

    Error: the compare against the radius is made without a division, and the distance is one
    exact division (C's `/`, FDIV on the SH-4). SH4ZAM's reciprocal forms are approximate and are
    not used, since the answer decides what a shot hits.

    The bound is the error of this float routine against a double-precision evaluation of the
    same float inputs, which is what the host test measures. For inputs inside a 1000 m box and a
    horizontal part of dir (the length of dir.x, dir.z) of 0.1 or more, the distance and height
    are within 5e-4, about three steps of a float at that size (one step is 6e-5 at 1000), and
    the hit or miss answer differs from the double one only for a ray within that margin of a
    boundary. For a steeper ray (an elevation over about 84 degrees) the error grows as the
    horizontal part shrinks, because the distance is divided by the square of that length: it is
    under 5e-5 divided by the horizontal part (5e-4 at 0.1, 5e-3 at 0.01, 5e-2 at 0.001), and
    under 1e-5 divided by it when the code is built without -ffast-math. A ray with no
    horizontal part is a miss.

    No assembly: about a dozen multiply-adds and one divide, and the compiler's code is the cost.
    The plain-C reference with the _c suffix works the same in double precision (host test only).

    The effect: nothing on screen. A shot at a guard, a prop or an animal.
    Use it for: hit tests of rays against upright capsule-like bodies.
    Not for: a ray against a cylinder's exact surface, or against a tilted cylinder.
*/

#ifndef KSMA_RAY_CYLINDER_H
#define KSMA_RAY_CYLINDER_H

#include "ksma_cdefs.h"

#ifdef __cplusplus
extern "C" {
#endif

/** \brief The ray against an upright cylinder. 1 on a hit (distance, hit_height written), else 0.
    \param origin     Where the ray starts. 4-byte aligned.
    \param dir        Unit direction. 4-byte aligned.
    \param base       Middle of the cylinder's bottom disc. 4-byte aligned.
    \param radius     Radius, 0 or more.
    \param height     Height, 0 or more.
    \param max_range  Longest distance along the ray that counts.
    \param distance   Out: distance along the ray of the closest approach. Not written on a miss.
    \param hit_height Out: height above base there. Not written on a miss. */
/* kosmos:node
   id: ksma.ray.cylinder
   title: Ray vs cylinder
   call: ksma_ray_cylinder
   stage: pure
   arg: origin vec3 "Origin"
   arg: dir vec3 "Direction"
   arg: base vec3 "Cylinder base"
   arg: radius float "Radius" min=0 max=50 default=0.5 unit=m
   arg: height float "Height" min=0 max=50 default=2 unit=m
   arg: max_range float "Max range" min=0 max=1000 default=100 unit=m
   out: distance float "Hit distance"
   out: hit_height float "Hit height"
   out: return bool "Hit"
*/
SHZ_INLINE int ksma_ray_cylinder(shz_vec3_t origin, shz_vec3_t dir, shz_vec3_t base,
                                 float radius, float height, float max_range,
                                 float *distance, float *hit_height) SHZ_NOEXCEPT {
    const float ax = base.x - origin.x;
    const float az = base.z - origin.z;
    const float flat2 = dir.x * dir.x + dir.z * dir.z;
    const float along = ax * dir.x + az * dir.z;
    const float side = ax * dir.z - az * dir.x;
    float t, y;

    if (!(flat2 > 0.0f))
        return 0;
    if (!(side * side <= radius * radius * flat2))
        return 0;
    if (!(along >= 0.0f))
        return 0;
    t = along / flat2;
    if (!(t <= max_range))
        return 0;
    y = origin.y + t * dir.y - base.y;
    if (!(y >= 0.0f && y <= height))
        return 0;
    *distance = t;
    *hit_height = y;
    return 1;
}

/** \brief Plain-C reference of ksma_ray_cylinder in double precision (host test only). */
SHZ_INLINE int ksma_ray_cylinder_c(shz_vec3_t origin, shz_vec3_t dir, shz_vec3_t base,
                                   float radius, float height, float max_range,
                                   double *distance, double *hit_height) SHZ_NOEXCEPT {
    const double ax = (double)base.x - (double)origin.x;
    const double az = (double)base.z - (double)origin.z;
    const double flat2 = (double)dir.x * dir.x + (double)dir.z * dir.z;
    const double along = ax * dir.x + az * dir.z;
    const double side = ax * dir.z - az * dir.x;
    double t, y;

    if (!(flat2 > 0.0))
        return 0;
    if (!(side * side <= (double)radius * radius * flat2))
        return 0;
    if (!(along >= 0.0))
        return 0;
    t = along / flat2;
    if (!(t <= (double)max_range))
        return 0;
    y = (double)origin.y + t * dir.y - (double)base.y;
    if (!(y >= 0.0 && y <= (double)height))
        return 0;
    *distance = t;
    *hit_height = y;
    return 1;
}

#ifdef __cplusplus
}
#endif

#endif /* KSMA_RAY_CYLINDER_H */
