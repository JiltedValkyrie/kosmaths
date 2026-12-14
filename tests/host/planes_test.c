/* KOSMOS Maths tests: ksma_planes.h on the host (SH4ZAM's software back end)

   planes_test.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   What is checked:
   - every distance against the exact inner product (in double), inside the bound the header states: (P + |R|) x 2^-21
   - an outcode bit is the sign of its distance; a zero of either sign leaves it clear (and a NaN, in a build that keeps NaNs)
   - the batch routines give the bits of the per-point and per-sphere routines, for every stride and count, odd counts included
   - against the EXACT side of each plane an outcode or a cull bit may differ only inside the bound: the header's "not bit-identical"
     is measured (the count is printed), and nothing outside the bound is ever misjudged
   - the six-plane sphere classes (behind, crossing, in front) and the cull batch
*/

#include <ksma_planes.h>

#include "ksma_test.h"

#define BOUND 4.76837158203125e-07   /* 2^-21 */

/* Byte loops for the test buffers: the game rules forbid the libc copy and fill calls. */
static void fill_bytes(void *dst, uint8_t value, size_t bytes) {
    uint8_t *d = (uint8_t *)dst;
    size_t i;

    for (i = 0; i < bytes; i++)
        d[i] = value;
}

static void random_plane(float pl[4], float reach) {
    float n[3], len;
    do {
        n[0] = t_frand(-1, 1); n[1] = t_frand(-1, 1); n[2] = t_frand(-1, 1);
        len = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    } while (len < 0.1f);
    pl[0] = n[0] / len; pl[1] = n[1] / len; pl[2] = n[2] / len;
    pl[3] = t_frand(-reach, reach);
}

/* the exact distance, the largest of the four products (P) */
static double exact(const float pl[4], const float p[3], double *pmax) {
    const double t[4] = { (double)pl[0] * p[0], (double)pl[1] * p[1], (double)pl[2] * p[2], (double)pl[3] };
    int k;
    *pmax = 0.0;
    for (k = 0; k < 4; k++) if (fabs(t[k]) > *pmax) *pmax = fabs(t[k]);
    return t[0] + t[1] + t[2] + t[3];
}

/* -- the camera's frustum planes (ksma_planes6_from_view), against a double-precision build of
   the same planes -- */

/* Column-major float matrix of a rigid view: rotation R (the rows of the matrix), translation t. */
static void make_view(shz_mat4x4_t *m, const double R[3][3], const double t[3]) {
    int j;

    for (j = 0; j < 3; j++)
        m->col[j] = shz_vec4_init((float)R[0][j], (float)R[1][j], (float)R[2][j], 0.0f);
    m->col[3] = shz_vec4_init((float)t[0], (float)t[1], (float)t[2], 1.0f);
}

/* The same matrix in double: V[k][j] is row k, column j. */
static void to_double(const shz_mat4x4_t *m, double V[4][4]) {
    const float *cols = (const float *)(const void *)m->col;
    int j, k;

    for (j = 0; j < 4; j++)
        for (k = 0; k < 4; k++)
            V[k][j] = (double)cols[4 * j + k];
}

/* The six planes in double: each view-space plane q, its world part V^T q, scaled to a unit
   normal. */
static void ref_planes(const double V[4][4], double kx, double ky, double near, double far,
                       double out[6][4]) {
    const double q[6][4] = {
        { 1, 0, kx, 0 }, { -1, 0, kx, 0 }, { 0, 1, ky, 0 },
        { 0, -1, ky, 0 }, { 0, 0, 1, -near }, { 0, 0, -1, far },
    };
    int i, j, k;

    for (i = 0; i < 6; i++) {
        double w[4], len;

        for (j = 0; j < 4; j++) {
            w[j] = 0.0;
            for (k = 0; k < 4; k++)
                w[j] += q[i][k] * V[k][j];
        }
        len = sqrt(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
        for (j = 0; j < 4; j++)
            out[i][j] = w[j] / len;
    }
}

/* Random unit quaternion, turned into a rotation matrix. */
static void random_rotation(double R[3][3]) {
    double a, b, c, d, n;

    do {
        a = t_frand(-1, 1);
        b = t_frand(-1, 1);
        c = t_frand(-1, 1);
        d = t_frand(-1, 1);
        n = sqrt(a * a + b * b + c * c + d * d);
    } while (n < 0.1);
    a /= n;
    b /= n;
    c /= n;
    d /= n;
    R[0][0] = 1 - 2 * (c * c + d * d);
    R[0][1] = 2 * (b * c - a * d);
    R[0][2] = 2 * (b * d + a * c);
    R[1][0] = 2 * (b * c + a * d);
    R[1][1] = 1 - 2 * (b * b + d * d);
    R[1][2] = 2 * (c * d - a * b);
    R[2][0] = 2 * (b * d - a * c);
    R[2][1] = 2 * (c * d + a * b);
    R[2][2] = 1 - 2 * (b * b + c * c);
}

static float component(shz_vec4_t v, int k) {
    return k == 0 ? v.x : k == 1 ? v.y : k == 2 ? v.z : v.w;
}

/* Plane i (0..5), part j, as stored: planes 0..3 are the four rows of six.side, planes 4 and 5
   are the caps. */
static float stored(const ksma_planes6_t *p, int i, int j) {
    if (i < 4)
        return component(p->side.rows.col[j], i);
    return component(p->cap[i - 4], j);
}

/* The outcode of a point (a sphere of radius 0) against the stored planes. */
static unsigned sphere_out(const ksma_planes6_t *p, float x, float y, float z) {
    return KSMA_SPHERE_OUT(ksma_planes6_sphere(p, shz_vec3_init(x, y, z), 0.0f));
}

static void test_from_view(void) {
    static ksma_planes6_t six;
    /* in units of 2^-20 of (1 + far + 200): the largest number the build holds */
    double worst_part = 0.0;
    int trial, i, j, dist_fail = 0, points_checked = 0;

    /* a worked case: identity view, focal 1, half sizes 1, near 1, far 3: the left plane is (1,
       0, 1) / sqrt 2 */
    {
        shz_mat4x4_t id;
        double R[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
        double t[3] = { 0, 0, 0 };

        make_view(&id, R, t);
        ksma_planes6_from_view(&six, &id, 1.0f, 1.0f, 1.0f, 1.0f, 3.0f);
        ksma_planes6_load(&six);
        T_CHECK(sphere_out(&six, 0.0f, 0.0f, 2.0f) == 0u, "identity: (0, 0, 2) is inside");
        T_CHECK(sphere_out(&six, 3.0f, 0.0f, 2.0f) == 0x2u,
                "identity: (3, 0, 2) is behind only the right plane (bit 1)");
        T_CHECK(sphere_out(&six, 0.0f, 0.0f, 0.5f) == 0x10u,
                "identity: (0, 0, 0.5) is in front of the near plane (bit 4)");
        T_CHECK(sphere_out(&six, 0.0f, 0.0f, 4.0f) == 0x20u,
                "identity: (0, 0, 4) is past the far plane (bit 5)");
    }

    for (trial = 0; trial < 3000; trial++) {
        shz_mat4x4_t view;
        double R[3][3], t[3], V[4][4], ref[6][4];
        const double focal = (double)t_frand(100.0f, 800.0f);
        const double half_w = (double)t_frand(100.0f, 400.0f);
        const double half_h = (double)t_frand(80.0f, 300.0f);
        const double near = (double)t_frand(0.05f, 5.0f);
        const double far = near + (double)t_frand(5.0f, 1000.0f);
        int n;

        random_rotation(R);
        for (i = 0; i < 3; i++)
            t[i] = (double)t_frand(-50.0f, 50.0f);
        make_view(&view, R, t);
        to_double(&view, V);
        ref_planes(V, half_w / focal, half_h / focal, near, far, ref);
        ksma_planes6_from_view(&six, &view, (float)focal, (float)half_w, (float)half_h,
                               (float)near, (float)far);
        ksma_planes6_load(&six);

        for (i = 0; i < 6; i++) {
            for (j = 0; j < 4; j++) {
                const double scale = 1.0 + far + 200.0;
                const double e = fabs((double)stored(&six, i, j) - ref[i][j])
                                 / (scale * 9.5367431640625e-07);

                if (e > worst_part)
                    worst_part = e;
            }
        }

        /* points well off every plane: the stored planes and the double planes give the same
           verdict */
        for (n = 0; n < 40; n++) {
            const float pf[3] = { t_frand(-300.0f, 300.0f), t_frand(-300.0f, 300.0f),
                                  t_frand(-300.0f, 300.0f) };
            const double ph[4] = { (double)pf[0], (double)pf[1], (double)pf[2], 1.0 };
            double minimum = 1e30;
            int neg = 0, k;
            unsigned out_mask;

            for (i = 0; i < 6; i++) {
                double d = 0.0;

                for (k = 0; k < 4; k++)
                    d += ref[i][k] * ph[k];
                if (d < minimum)
                    minimum = d;
                if (d < 0.0)
                    neg = 1;
            }
            out_mask = KSMA_SPHERE_OUT(
                ksma_planes6_sphere(&six, shz_vec3_init(pf[0], pf[1], pf[2]), 0.0f));
            if (fabs(minimum) > 1e-3) {
                points_checked++;
                if ((out_mask != 0u) != (neg != 0))
                    dist_fail++;
            }
        }
    }

    T_CHECK(worst_part < 1.0, "stored planes: worst part is %g of the 2^-20 bound", worst_part);
    T_CHECK(dist_fail == 0, "points off every plane: stored and double frustum disagree (%d)",
            dist_fail);
    T_CHECK(points_checked > 50000, "the point sweep is large enough (%d points)", points_checked);
    printf("planes6_from_view: %d points away from the planes, %d disagreements; "
           "worst part %g of the 2^-20 bound\n", points_checked, dist_fail, worst_part);
}

int main(void) {
    static ksma_planes6_t six;        /* static: on a multiple of 8 (16 on the host) */
    static ksma_planes4_t four;
    static float pts[600 * 8];
    static uint8_t codes[600], ref[600];
    int trial, near_differs = 0, sphere_band = 0;

    /* -- four planes against a point -- */
    for (trial = 0; trial < 40000; trial++) {
        const float reach = trial % 3 == 0 ? 2.0f : trial % 3 == 1 ? 200.0f : 5000.0f;
        float pl[4][4], p[3];
        shz_vec4_t d;
        unsigned code, exact_code = 0u;
        int i, in_band = 0;
        for (i = 0; i < 4; i++) random_plane(pl[i], reach);
        p[0] = t_frand(-reach, reach); p[1] = t_frand(-reach, reach); p[2] = t_frand(-reach, reach);
        if (trial % 7 == 0) {   /* a point put on plane 1 as nearly as floats allow: the near-plane case */
            double pm;
            const double e = exact(pl[1], p, &pm);
            p[0] = (float)(p[0] - e * pl[1][0]); p[1] = (float)(p[1] - e * pl[1][1]); p[2] = (float)(p[2] - e * pl[1][2]);
        }
        ksma_planes4_set(&four, shz_vec4_init(pl[0][0], pl[0][1], pl[0][2], pl[0][3]), shz_vec4_init(pl[1][0], pl[1][1], pl[1][2], pl[1][3]),
                            shz_vec4_init(pl[2][0], pl[2][1], pl[2][2], pl[2][3]), shz_vec4_init(pl[3][0], pl[3][1], pl[3][2], pl[3][3]));
        ksma_planes4_load(&four);
        d = ksma_planes4_dist(shz_vec3_init(p[0], p[1], p[2]));
        code = ksma_planes4_outcode(shz_vec3_init(p[0], p[1], p[2]));
        for (i = 0; i < 4; i++) {
            double pm;
            const double e = exact(pl[i], p, &pm), bound = (pm + fabs(e)) * BOUND;
            const float got = i == 0 ? d.x : i == 1 ? d.y : i == 2 ? d.z : d.w;
            T_CHECK(fabs((double)got - e) <= bound, "plane %d distance %.9g, exact %.9g, bound %.3g", i, (double)got, e, bound);
            T_CHECK(((code >> i) & 1u) == (unsigned)(got < 0.0f), "outcode bit %d is not the sign of its distance %g", i, (double)got);
            if (e < 0.0) exact_code |= 1u << i;
            if (fabs(e) <= bound) in_band = 1;
        }
        if (code != exact_code) {
            near_differs++;
            T_CHECK(in_band, "outcode %x, exact %x, and no distance is inside the bound", code, exact_code);
        }
    }
    printf("planes4: %d of 40000 points got an outcode other than the exact one, all within the bound of a plane (\"not bit-identical\")\n", near_differs);

    /* -- zeros and NaN -- */
    T_CHECK(ksma_outcode4(shz_vec4_init(0.0f, -0.0f, -1.0f, 1.0f)) == 4u, "zeros of either sign must leave their bits clear");
    T_CHECK(ksma_outcode4(shz_vec4_init(-1e-30f, 1e-30f, -1e30f, -3.0f)) == 13u, "signs");
#if !defined(__FINITE_MATH_ONLY__) || !__FINITE_MATH_ONLY__
    T_CHECK(ksma_outcode4(shz_vec4_init(t_float(0x7fc00000u), t_float(0xffc00000u), -1.0f, 1.0f)) == 4u, "a NaN must leave its bit clear");
#endif

    /* -- the batch against the single routine: strides, counts (0, odd, even), ANY and ALL -- */
    {
        static const size_t strides[] = { 12, 16, 20, 32 };
        float pl[4][4];
        size_t si;
        int i;
        for (i = 0; i < 4; i++) random_plane(pl[i], 3.0f);
        ksma_planes4_set(&four, shz_vec4_init(pl[0][0], pl[0][1], pl[0][2], pl[0][3]), shz_vec4_init(pl[1][0], pl[1][1], pl[1][2], pl[1][3]),
                            shz_vec4_init(pl[2][0], pl[2][1], pl[2][2], pl[2][3]), shz_vec4_init(pl[3][0], pl[3][1], pl[3][2], pl[3][3]));
        ksma_planes4_load(&four);
        for (si = 0; si < sizeof strides / sizeof strides[0]; si++) {
            size_t count;
            for (count = 0; count <= 37; count++) {
                const size_t stride = strides[si];
                unsigned any = 0u, all = 0xfu, r;
                size_t k;
                for (k = 0; k < count * stride / 4; k++) pts[k] = t_frand(-6, 6);
                fill_bytes(codes, 0xee, sizeof codes);
                r = ksma_planes4_outcode_batch(codes, pts, stride, count);
                for (k = 0; k < count; k++) {
                    const float *p = (const float *)((const char *)pts + k * stride);
                    const unsigned c = ksma_planes4_outcode(shz_vec3_init(p[0], p[1], p[2]));
                    T_CHECK(codes[k] == c, "stride %u count %u: point %u code %x, single %x", (unsigned)stride, (unsigned)count, (unsigned)k, codes[k], c);
                    any |= c; all &= c;
                }
                T_CHECK(codes[count] == 0xee, "the batch wrote past its last code");
                T_CHECK(r == (count ? (any | (all << 8)) : 0u), "stride %u count %u: returned %x", (unsigned)stride, (unsigned)count, r);
                T_CHECK(KSMA_OUTCODE_ANY(r) == (count ? any : 0u) && KSMA_OUTCODE_ALL(r) == (count ? all : 0u), "ANY / ALL macros");
            }
        }
    }

    /* -- a sphere against six planes -- */
    for (trial = 0; trial < 30000; trial++) {
        const float reach = trial % 2 ? 50.0f : 4.0f;
        shz_vec4_t pv[6];
        float pl[6][4], c[3], radius, dist[6];
        unsigned r, out_exact = 0u, cross_exact = 0u, unsure = 0u;
        int i;
        for (i = 0; i < 6; i++) { random_plane(pl[i], reach); pv[i] = shz_vec4_init(pl[i][0], pl[i][1], pl[i][2], pl[i][3]); }
        c[0] = t_frand(-reach, reach); c[1] = t_frand(-reach, reach); c[2] = t_frand(-reach, reach);
        radius = t_frand(0.0f, reach * 0.5f);
        if (trial % 5 == 0) {   /* a sphere touching plane 2 as nearly as floats allow */
            double pm;
            radius = (float)fabs(exact(pl[2], c, &pm));
        }
        ksma_planes6_set(&six, pv);
        ksma_planes6_load(&six);
        ksma_planes6_dist(&six, shz_vec3_init(c[0], c[1], c[2]), dist);
        r = ksma_planes6_sphere(&six, shz_vec3_init(c[0], c[1], c[2]), radius);
        for (i = 0; i < 6; i++) {
            double pm;
            const double e = exact(pl[i], c, &pm), bound = (pm + fabs(e)) * BOUND;
            T_CHECK(fabs((double)dist[i] - e) <= bound, "plane %d distance %.9g, exact %.9g", i, (double)dist[i], e);
            if (e < -(double)radius) out_exact |= 1u << i;
            else if (e <= (double)radius) cross_exact |= 1u << i;
            if (fabs(e + radius) <= bound || fabs(e - radius) <= bound) unsure |= 1u << i;
        }
        T_CHECK(!(KSMA_SPHERE_OUT(r) & KSMA_SPHERE_CROSS(r)), "a plane cannot be both behind and crossed");
        T_CHECK(!((KSMA_SPHERE_OUT(r) ^ out_exact) & ~unsure), "sphere OUT %02x, exact %02x, outside the bound", KSMA_SPHERE_OUT(r), out_exact);
        T_CHECK(!((KSMA_SPHERE_CROSS(r) ^ cross_exact) & ~unsure), "sphere CROSS %02x, exact %02x, outside the bound", KSMA_SPHERE_CROSS(r), cross_exact);
        if (unsure) sphere_band++;
    }
    printf("planes6: %d of 30000 spheres were inside the bound of touching a plane\n", sphere_band);

    /* -- the cull batch against the single routine -- */
    {
        static const size_t strides[] = { 16, 20, 32 };
        shz_vec4_t pv[6];
        float pl[4];
        size_t si;
        int i;
        for (i = 0; i < 6; i++) { random_plane(pl, 3.0f); pv[i] = shz_vec4_init(pl[0], pl[1], pl[2], pl[3]); }
        ksma_planes6_set(&six, pv);
        ksma_planes6_load(&six);
        for (si = 0; si < sizeof strides / sizeof strides[0]; si++) {
            size_t count;
            for (count = 0; count <= 33; count++) {
                const size_t stride = strides[si];
                size_t k;
                for (k = 0; k < count * stride / 4; k++) pts[k] = t_frand(-8, 8);
                for (k = 0; k < count; k++) ((float *)((char *)pts + k * stride))[3] = t_frand(0.0f, 3.0f);
                fill_bytes(codes, 0xee, sizeof codes);
                ksma_planes6_cull_batch(codes, &six, pts, stride, count);
                for (k = 0; k < count; k++) {
                    const float *s = (const float *)((const char *)pts + k * stride);
                    ref[k] = (uint8_t)KSMA_SPHERE_OUT(ksma_planes6_sphere(&six, shz_vec3_init(s[0], s[1], s[2]), s[3]));
                    T_CHECK(codes[k] == ref[k], "cull stride %u count %u: sphere %u mask %02x, single %02x", (unsigned)stride, (unsigned)count, (unsigned)k, codes[k], ref[k]);
                }
                T_CHECK(codes[count] == 0xee, "the cull batch wrote past its last mask");
            }
        }
    }

    test_from_view();
    return t_done("planes_test");
}
