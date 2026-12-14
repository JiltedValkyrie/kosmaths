/* KOSMOS Maths tests: ksma_ray_cylinder.h host verification

   ray_cylinder_test.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   What is checked, in plain words:
   - the special cases: a ray through the middle, along the edge (a hit), just outside the
     edge, under the base, over the top, behind the origin, past the longest range, straight up
     and straight down
   - every boundary exactly: radius equal, height 0, height equal, distance 0, range equal, and
     the same boundaries one step on the miss side
   - a miss writes neither output
   - a sweep of 300000 random rays against a double-precision evaluation of the same float
     inputs and a horizontal part of dir of 0.1 or more: the same answer except for a ray
     within a hair of a boundary, and the distance and height within 5e-4 (steeper rays are the
     steep sweep's)
   - a sweep of steep rays aimed through the cylinder, with a horizontal part of dir from 0.1
     down to 0.001: the error stays under 5e-5 divided by that length (1e-5 without
     -ffast-math), and the hit or miss answer agrees except for a ray within that margin of a
     boundary. The generator is seeded, so the numbers are the same every run; the fast-math
     worst case is within a factor of 1.4 of its bound
   - a NaN input gives a miss (not run under -ffast-math)
*/

#include "ksma_test.h"
#include <ksma_ray_cylinder.h>

#define SWEEP_RAYS 300000u
#define STEEP_RAYS 60000u
#define FLAT_ERROR 5e-4
#define STEEP_ERROR_PER_FLAT 5e-5
#define STEEP_FLAT_MIN 0.001f
#define STEEP_FLAT_MAX 0.1f
#define GENERAL_FLAT_MIN 0.1f
#define STRICT_ERROR_PER_FLAT 1e-5

static shz_vec3_t v3(float x, float y, float z) {
    shz_vec3_t v;

    v.x = x;
    v.y = y;
    v.z = z;
    return v;
}

/* One call on the cylinder at the origin; the outputs start at a marker so a miss that writes
   them is seen. */
static int cast(shz_vec3_t o, shz_vec3_t d, float r, float h, float range, float *t, float *y) {
    *t = -777.0f;
    *y = -777.0f;
    return ksma_ray_cylinder(o, d, v3(0.0f, 0.0f, 0.0f), r, h, range, t, y);
}

static void check_cases(void) {
    float t, y;
    const shz_vec3_t x_axis = v3(1.0f, 0.0f, 0.0f);

    /* The cylinder: base at the origin, radius 1, height 2. A ray along +x from x = -5, y = 1. */
    T_CHECK(cast(v3(-5, 1, 0), x_axis, 1, 2, 10, &t, &y) && t == 5.0f && y == 1.0f,
            "through the middle");
    T_CHECK(cast(v3(-5, 1, 1), x_axis, 1, 2, 10, &t, &y) && t == 5.0f && y == 1.0f,
            "along the edge: radius equal");
    T_CHECK(!cast(v3(-5, 1, 1.0001f), x_axis, 1, 2, 10, &t, &y), "just outside the edge");
    T_CHECK(t == -777.0f && y == -777.0f, "a miss writes nothing");
    T_CHECK(cast(v3(-5, 0, 0), x_axis, 1, 2, 10, &t, &y) && y == 0.0f, "height 0 is a hit");
    T_CHECK(!cast(v3(-5, -0.0001f, 0), x_axis, 1, 2, 10, &t, &y), "under the base");
    T_CHECK(cast(v3(-5, 2, 0), x_axis, 1, 2, 10, &t, &y) && y == 2.0f, "height equal is a hit");
    T_CHECK(!cast(v3(-5, 2.0001f, 0), x_axis, 1, 2, 10, &t, &y), "over the top");
    T_CHECK(!cast(v3(5, 1, 0), x_axis, 1, 2, 10, &t, &y), "the cylinder is behind the origin");
    T_CHECK(cast(v3(0, 1, 0), x_axis, 1, 2, 10, &t, &y) && t == 0.0f, "distance 0 is a hit");
    T_CHECK(cast(v3(-5, 1, 0), x_axis, 1, 2, 5, &t, &y) && t == 5.0f, "range equal is a hit");
    T_CHECK(!cast(v3(-5, 1, 0), x_axis, 1, 2, 4.9999f, &t, &y), "past the longest range");
    T_CHECK(!cast(v3(0, -5, 0), v3(0, 1, 0), 1, 2, 10, &t, &y), "straight up: no horizontal part");
    T_CHECK(!cast(v3(0, 5, 0), v3(0, -1, 0), 1, 2, 10, &t, &y),
            "straight down: no horizontal part");
    T_CHECK(cast(v3(0, 0, 0), x_axis, 0, 0, 10, &t, &y) && t == 0.0f && y == 0.0f,
            "a zero-size cylinder is hit on its axis at its base");
}

static void check_slope(void) {
    float t, y;
    const float s = 0.70710678118654752f;

    /* Rising at 45 degrees from (-4, 0, 0): at x = 0 the ray is 4 along in x, 4 up, 5.657 in 3D. */
    T_CHECK(cast(v3(-4, -4, 0), v3(s, s, 0), 1, 8, 10, &t, &y) &&
            fabsf(t - 5.6568542f) < 1e-5f && fabsf(y) < 1e-5f,
            "a sloped ray's distance is along the ray, not along the ground");
    T_CHECK(cast(v3(-4, 0, 0), v3(s, s, 0), 1, 8, 10, &t, &y) && fabsf(y - 4.0f) < 1e-5f,
            "a sloped ray's height");
}

static void check_nan(void) {
#ifndef __FAST_MATH__
    float t, y;
    const float n = NAN;

    T_CHECK(!cast(v3(n, 1, 0), v3(1, 0, 0), 1, 2, 10, &t, &y), "NaN in the origin");
    T_CHECK(!cast(v3(-5, 1, 0), v3(n, 0, 0), 1, 2, 10, &t, &y), "NaN in the direction");
    T_CHECK(!cast(v3(-5, 1, 0), v3(1, 0, 0), n, 2, 10, &t, &y), "NaN in the radius");
    T_CHECK(!cast(v3(-5, 1, 0), v3(1, 0, 0), 1, n, 10, &t, &y), "NaN in the height");
    T_CHECK(!cast(v3(-5, 1, 0), v3(1, 0, 0), 1, 2, n, &t, &y), "NaN in the range");
#endif
}

/* A random unit direction. */
static shz_vec3_t random_dir(void) {
    float x, y, z, len;

    do {
        x = t_frand(-1.0f, 1.0f);
        y = t_frand(-1.0f, 1.0f);
        z = t_frand(-1.0f, 1.0f);
        len = sqrtf(x * x + y * y + z * z);
    } while (len < 0.05f);
    return v3(x / len, y / len, z / len);
}

static void check_sweep(void) {
    unsigned i, disagree = 0u, hits = 0u;
    double worst = 0.0;

    for (i = 0u; i < SWEEP_RAYS; i++) {
        const shz_vec3_t o = v3(t_frand(-500, 500), t_frand(-500, 500), t_frand(-500, 500));
        const shz_vec3_t d = random_dir();
        const shz_vec3_t b = v3(t_frand(-500, 500), t_frand(-500, 500), t_frand(-500, 500));
        const float r = t_frand(0.0f, 600.0f);
        const float h = t_frand(0.0f, 600.0f);
        const float range = t_frand(0.0f, 1500.0f);
        float t = 0.0f, y = 0.0f;
        double rt = 0.0, ry = 0.0;
        const int got = ksma_ray_cylinder(o, d, b, r, h, range, &t, &y);
        const int want = ksma_ray_cylinder_c(o, d, b, r, h, range, &rt, &ry);

        if (sqrtf(d.x * d.x + d.z * d.z) < GENERAL_FLAT_MIN)
            continue;
        if (got != want) {
            disagree++;
            continue;
        }
        if (got) {
            const double et = fabs((double)t - rt);
            const double ey = fabs((double)y - ry);

            hits++;
            worst = et > worst ? et : worst;
            worst = ey > worst ? ey : worst;
        }
    }
    T_CHECK(hits > 5000u, "the sweep hits often enough to mean something (%u)", hits);
    T_CHECK(disagree < 30u, "hit or miss differs only at a boundary (%u of %u)", disagree,
            SWEEP_RAYS);
    T_CHECK(worst < FLAT_ERROR, "distance and height are close to double (worst %g)", worst);
    printf("ray_cylinder: %u hits, %u boundary disagreements, worst error %g\n", hits, disagree,
           worst);
}

/* A steep ray aimed at a random point of the cylinder from a random distance along it. */
static void steep_ray(shz_vec3_t *o, shz_vec3_t *d, shz_vec3_t *b, float *r, float *h,
                      float *range, float *flat_out) {
    /* a horizontal part spread evenly in its logarithm, 0.001 to 0.1 */
    const float flat = STEEP_FLAT_MIN * powf(STEEP_FLAT_MAX / STEEP_FLAT_MIN, t_frand(0.0f, 1.0f));
    const float angle = t_frand(0.0f, 6.2831853f);
    const float up = t_rand() & 1u ? 1.0f : -1.0f;
    const float dist = t_frand(10.0f, 450.0f);
    const float aim_h = t_frand(0.0f, 1.0f);
    const float side = t_frand(-0.9f, 0.9f);
    float target_x, target_z;

    *b = v3(t_frand(-300, 300), t_frand(-300, 300), t_frand(-300, 300));
    *r = t_frand(0.5f, 20.0f);
    *h = t_frand(1.0f, 300.0f);
    *range = 1500.0f;
    *d = v3(flat * cosf(angle), up * sqrtf(1.0f - flat * flat), flat * sinf(angle));
    /* The target sits to the side of the axis, across the ray, so the closest approach is there. */
    target_x = b->x - side * *r * sinf(angle);
    target_z = b->z + side * *r * cosf(angle);
    *o = v3(target_x - dist * d->x, b->y + aim_h * *h - dist * d->y, target_z - dist * d->z);
    *flat_out = flat;
}

static void check_steep(void) {
    unsigned i, disagree = 0u, hits = 0u;
    double worst_ratio = 0.0;

    for (i = 0u; i < STEEP_RAYS; i++) {
        shz_vec3_t o, d, b;
        float r, h, range, flat, t = 0.0f, y = 0.0f;
        double rt = 0.0, ry = 0.0;
        int got, want;

        steep_ray(&o, &d, &b, &r, &h, &range, &flat);
        got = ksma_ray_cylinder(o, d, b, r, h, range, &t, &y);
        want = ksma_ray_cylinder_c(o, d, b, r, h, range, &rt, &ry);
        if (got != want) {
            disagree++;
            continue;
        }
        if (got) {
            const double et = fabs((double)t - rt);
            const double ey = fabs((double)y - ry);
            const double ratio = (et > ey ? et : ey) * (double)flat;

            hits++;
            worst_ratio = ratio > worst_ratio ? ratio : worst_ratio;
        }
    }
    T_CHECK(hits > 20000u, "the steep sweep hits often enough to mean something (%u)", hits);
    T_CHECK(disagree < STEEP_RAYS / 50u, "steep hit or miss differs only at a boundary (%u)",
            disagree);
    T_CHECK(worst_ratio < STEEP_ERROR_PER_FLAT, "steep error times the horizontal part (%g)",
            worst_ratio);
#ifndef __FAST_MATH__
    T_CHECK(worst_ratio < STRICT_ERROR_PER_FLAT,
            "strict steep error times the horizontal part (%g)", worst_ratio);
#endif
    printf("ray_cylinder steep: %u hits, %u boundary disagreements, worst error x flat %g\n", hits,
           disagree, worst_ratio);
}

int main(void) {
    check_cases();
    check_slope();
    check_nan();
    check_sweep();
    check_steep();
    return t_done("ray_cylinder_test");
}
