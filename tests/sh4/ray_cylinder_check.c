/* KOSMOS Maths tests: ksma_ray_cylinder.h as the SH-4 runs it

   ray_cylinder_check.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   ray_cylinder_check <ray_cylinder_kernels.elf>
   The ELF is ray_cylinder_kernels.c built by sh-elf-gcc; tests/sh4run executes it instruction by
   instruction and stops on a misaligned access. Checked:
   - the boundary cases (radius equal, height 0, height equal, distance 0, range equal) are hits,
     and a step past each is a miss;
   - 4000 random rays with a horizontal part of dir of 0.1 or more: the SH-4 answer is the
     double-precision answer (hit or miss, then the distance and height within 5e-4), except for
     a ray within a hair of a boundary;
   - 4000 steep rays aimed through the cylinder, with a horizontal part of dir from 0.1 down to
     0.001: the error times that part stays under 5e-5, and the answer agrees except at a
     boundary. The SH-4 may fuse multiply-adds, so this runs here too.
*/

#include <ksma_ray_cylinder.h>

#include "ray_cylinder_jobs.h"
#include "sh4_check.h"

#define RANDOM_RAYS 4000u
#define WORST_ERROR 5e-4
#define BOUNDARY_SLACK 8u
#define STEEP_RAYS 4000u
#define GENERAL_FLAT_MIN 0.1f
#define STEEP_ERROR_PER_FLAT 5e-5
#define STEEP_SLACK 80u

static uint32_t seed = 0x2468aceu;

static float frand(float lo, float hi) {
    seed = seed * 1664525u + 1013904223u;
    return lo + (hi - lo) * (float)(seed >> 8) * (1.0f / 16777216.0f);
}

/* One call on the SH-4; returns the job as the SH-4 left it. */
static job_ray_cylinder_t run(const job_ray_cylinder_t *in) {
    const uint32_t aj = ram(sizeof(job_ray_cylinder_t), 4, 0);
    job_ray_cylinder_t *job = host(aj, sizeof(job_ray_cylinder_t));
    job_ray_cylinder_t out;

    *job = *in;
    job->hit = 99u;
    call("_t_ray_cylinder", aj);
    out = *job;
    sh4_alloc_reset(S);
    return out;
}

/* A ray along +x at height y and sideways offset z, against the cylinder at the origin (radius 1,
   height 2); the start is x0 and the longest range is range. */
static uint32_t along_x(float x0, float y, float z, float range) {
    job_ray_cylinder_t j;

    j.origin[0] = x0;
    j.origin[1] = y;
    j.origin[2] = z;
    j.dir[0] = 1.0f;
    j.dir[1] = 0.0f;
    j.dir[2] = 0.0f;
    j.base[0] = 0.0f;
    j.base[1] = 0.0f;
    j.base[2] = 0.0f;
    j.radius = 1.0f;
    j.height = 2.0f;
    j.max_range = range;
    j.hit = 0u;
    j.distance = 0.0f;
    j.hit_height = 0.0f;
    return run(&j).hit;
}

static void check_boundaries(void) {
    T_CHECK(along_x(-5.0f, 1.0f, 0.0f, 10.0f) == 1u, "through the middle");
    T_CHECK(along_x(-5.0f, 1.0f, 1.0f, 10.0f) == 1u, "radius equal");
    T_CHECK(along_x(-5.0f, 1.0f, 1.001f, 10.0f) == 0u, "past the radius");
    T_CHECK(along_x(-5.0f, 0.0f, 0.0f, 10.0f) == 1u, "height 0");
    T_CHECK(along_x(-5.0f, -0.001f, 0.0f, 10.0f) == 0u, "under the base");
    T_CHECK(along_x(-5.0f, 2.0f, 0.0f, 10.0f) == 1u, "height equal");
    T_CHECK(along_x(-5.0f, 2.001f, 0.0f, 10.0f) == 0u, "over the top");
    T_CHECK(along_x(0.0f, 1.0f, 0.0f, 10.0f) == 1u, "distance 0");
    T_CHECK(along_x(0.001f, 1.0f, 0.0f, 10.0f) == 0u, "behind the origin");
    T_CHECK(along_x(-5.0f, 1.0f, 0.0f, 5.0f) == 1u, "range equal");
    T_CHECK(along_x(-5.0f, 1.0f, 0.0f, 4.999f) == 0u, "past the range");
}

/* A random unit direction. */
static void random_dir(float d[3]) {
    float len;

    do {
        d[0] = frand(-1.0f, 1.0f);
        d[1] = frand(-1.0f, 1.0f);
        d[2] = frand(-1.0f, 1.0f);
        len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    } while (len < 0.05f);
    d[0] /= len;
    d[1] /= len;
    d[2] /= len;
}

static shz_vec3_t vec3_of(const float v[3]) {
    shz_vec3_t out;

    out.x = v[0];
    out.y = v[1];
    out.z = v[2];
    return out;
}

static void check_random(void) {
    unsigned disagree = 0u;
    double worst = 0.0;

    for (unsigned i = 0u; i < RANDOM_RAYS; i++) {
        job_ray_cylinder_t in;
        job_ray_cylinder_t out;
        double rt = 0.0;
        double ry = 0.0;
        int want;

        random_dir(in.dir);
        for (unsigned k = 0u; k < 3u; k++) {
            in.origin[k] = frand(-300.0f, 300.0f);
            in.base[k] = frand(-300.0f, 300.0f);
        }
        in.radius = frand(0.0f, 400.0f);
        in.height = frand(0.0f, 400.0f);
        in.max_range = frand(0.0f, 900.0f);
        in.hit = 0u;
        in.distance = 0.0f;
        in.hit_height = 0.0f;
        out = run(&in);
        want = ksma_ray_cylinder_c(vec3_of(in.origin), vec3_of(in.dir), vec3_of(in.base),
                                   in.radius, in.height, in.max_range, &rt, &ry);
        if (sqrtf(in.dir[0] * in.dir[0] + in.dir[2] * in.dir[2]) < GENERAL_FLAT_MIN)
            continue;
        if ((int)out.hit != want) {
            disagree++;
            continue;
        }
        if (want) {
            const double et = fabs((double)out.distance - rt);
            const double ey = fabs((double)out.hit_height - ry);

            worst = et > worst ? et : worst;
            worst = ey > worst ? ey : worst;
        }
    }
    T_CHECK(disagree <= BOUNDARY_SLACK, "hit or miss differs from double (%u)", disagree);
    T_CHECK(worst < WORST_ERROR, "distance and height are close to double (worst %g)", worst);
}

/* One steep ray aimed at a random point of a cylinder of radius 0.5 to 20 from far away. */
static void steep_job(job_ray_cylinder_t *in, float *flat_out) {
    const float flat = 0.001f * powf(100.0f, frand(0.0f, 1.0f));
    const float angle = frand(0.0f, 6.2831853f);
    const float up = (seed & 0x100u) ? 1.0f : -1.0f;
    const float dist = frand(10.0f, 450.0f);
    const float aim_h = frand(0.0f, 1.0f);
    const float side = frand(-0.9f, 0.9f);
    float dir[3];

    for (unsigned k = 0u; k < 3u; k++)
        in->base[k] = frand(-300.0f, 300.0f);
    in->radius = frand(0.5f, 20.0f);
    in->height = frand(1.0f, 300.0f);
    in->max_range = 1500.0f;
    dir[0] = flat * cosf(angle);
    dir[1] = up * sqrtf(1.0f - flat * flat);
    dir[2] = flat * sinf(angle);
    for (unsigned k = 0u; k < 3u; k++)
        in->dir[k] = dir[k];
    in->origin[0] = in->base[0] - side * in->radius * sinf(angle) - dist * dir[0];
    in->origin[1] = in->base[1] + aim_h * in->height - dist * dir[1];
    in->origin[2] = in->base[2] + side * in->radius * cosf(angle) - dist * dir[2];
    in->hit = 0u;
    in->distance = 0.0f;
    in->hit_height = 0.0f;
    *flat_out = flat;
}

static void check_steep(void) {
    unsigned disagree = 0u;
    unsigned hits = 0u;
    double worst = 0.0;

    for (unsigned i = 0u; i < STEEP_RAYS; i++) {
        job_ray_cylinder_t in;
        job_ray_cylinder_t out;
        double rt = 0.0;
        double ry = 0.0;
        float flat;
        int want;

        steep_job(&in, &flat);
        out = run(&in);
        want = ksma_ray_cylinder_c(vec3_of(in.origin), vec3_of(in.dir), vec3_of(in.base),
                                   in.radius, in.height, in.max_range, &rt, &ry);
        if ((int)out.hit != want) {
            disagree++;
            continue;
        }
        if (want) {
            const double et = fabs((double)out.distance - rt);
            const double ey = fabs((double)out.hit_height - ry);
            const double ratio = (et > ey ? et : ey) * (double)flat;

            hits++;
            worst = ratio > worst ? ratio : worst;
        }
    }
    T_CHECK(hits > 1000u, "the steep rays hit often enough to mean something (%u)", hits);
    T_CHECK(disagree <= STEEP_SLACK, "steep hit or miss differs from double (%u)", disagree);
    T_CHECK(worst < STEEP_ERROR_PER_FLAT, "steep error times the horizontal part (%g)", worst);
}

int main(int argc, char **argv) {
    const int rc = check_open(argc, argv);

    if (rc)
        return rc;
    check_boundaries();
    check_random();
    check_steep();
    return t_done("ray_cylinder_check");
}
