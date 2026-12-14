/* KOSMOS Maths tests: ksma_planes.h as the SH-4 runs it

   planes_check.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   planes_check <planes_kernels.elf>
   The ELF is planes_kernels.c built by sh-elf-gcc; tests/sh4run executes it instruction by instruction. For each routine:
   - the SH-4 loop against the plain C form of the same routine, both on the SH-4: bit for bit (they share FTRV / FIPR)
   - the SH-4 results against the exact value, inside the bound the header states
   - every call twice, the scratch registers seeded differently (NaNs the second time): the results must not change
   - the interpreter itself stops a run on an unaligned load or store, a callee-saved register or FPSCR mode bit not put back, a cache
     line allocated and not filled: so a pass here is also the "alignment: checked" of every instruction the routine executed
   Data is placed on the weakest alignment a routine's comment allows (points on a multiple of 4 that is not one of 8, and so on).
*/

#include <ksma_planes.h>

#include "planes_jobs.h"
#include "sh4_check.h"

#define BOUND 4.76837158203125e-07   /* 2^-21 */

/* Byte loops for the test buffers: the game rules forbid the libc copy and fill calls. */
static void fill_bytes(void *dst, uint8_t value, size_t bytes) {
    uint8_t *d = (uint8_t *)dst;
    size_t i;

    for (i = 0; i < bytes; i++)
        d[i] = value;
}

static void copy_bytes(void *dst, const void *src, size_t bytes) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    size_t i;

    for (i = 0; i < bytes; i++)
        d[i] = s[i];
}

static double exact_dist(const float pl[4], const float p[3], double *pmax) {
    const double t[4] = { (double)pl[0] * p[0], (double)pl[1] * p[1], (double)pl[2] * p[2], (double)pl[3] };
    int k;
    *pmax = 0.0;
    for (k = 0; k < 4; k++) if (fabs(t[k]) > *pmax) *pmax = fabs(t[k]);
    return t[0] + t[1] + t[2] + t[3];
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

static void test_planes4(void) {
    static const uint32_t strides[] = { 12, 16, 32 };
    int trial, band = 0;
    for (trial = 0; trial < 300; trial++) {
        const uint32_t stride = strides[trial % 3], count = t_rand() % 41u;
        const uint32_t aj = ram(sizeof(job_planes4_t), 4, 0), ap = ram(64, 16, trial & 1 ? 8 : 0), apt = ram(count * stride + 4, 8, 4);
        const uint32_t ac1 = ram(count + 2, 1, 0), ac2 = ram(count + 2, 1, 0);
        job_planes4_t *j = (job_planes4_t *)host(aj, sizeof *j);
        float *pts = (float *)host(apt, count * stride + 4), x[16], pl[4][4];
        uint8_t *c1 = (uint8_t *)host(ac1, count + 2), *c2 = (uint8_t *)host(ac2, count + 2), keep[64];
        ksma_planes4_t four;
        uint32_t k, ret1;
        int i;
        for (i = 0; i < 4; i++) random_plane(pl[i], 4.0f);
        ksma_planes4_set(&four, shz_vec4_init(pl[0][0], pl[0][1], pl[0][2], pl[0][3]), shz_vec4_init(pl[1][0], pl[1][1], pl[1][2], pl[1][3]),
                            shz_vec4_init(pl[2][0], pl[2][1], pl[2][2], pl[2][3]), shz_vec4_init(pl[3][0], pl[3][1], pl[3][2], pl[3][3]));
        copy_bytes(host(ap, 64), &four, 64);
        for (k = 0; k < count * stride / 4; k++) pts[k] = t_frand(-6, 6);
        for (k = 0; k < count; k += 3) {   /* every third point put on a plane as nearly as floats allow: the vector unit's last bits decide its side */
            float *p = (float *)((char *)pts + k * stride);
            const float *q = pl[k % 4u];
            double pm;
            const double e = exact_dist(q, p, &pm);
            p[0] = (float)(p[0] - e * q[0]); p[1] = (float)(p[1] - e * q[1]); p[2] = (float)(p[2] - e * q[2]);
        }
        j->planes = ap; j->points = apt; j->stride = stride; j->count = count; j->codes_asm = ac1; j->codes_c = ac2;
        fill_bytes(c1, 0xee, count + 2); fill_bytes(c2, 0xee, count + 2);
        call("_t_planes4", aj);
        T_CHECK(!memcmp(c1, c2, count + 2), "planes4 stride %u count %u: the SH-4 loop and the C form differ", (unsigned)stride, (unsigned)count);
        T_CHECK(j->ret_asm == j->ret_c, "planes4: returned %x, C form %x", (unsigned)j->ret_asm, (unsigned)j->ret_c);
        T_CHECK(c1[count] == 0xee && c1[count + 1] == 0xee, "planes4: the SH-4 loop wrote past its last code");
        sh4_xmtrx_get(S, x);
        T_CHECK(!memcmp(x, &four, 64), "planes4: XMTRX does not hold the planes after the batch");
        copy_bytes(keep, c1, count < 64 ? count : 64); ret1 = j->ret_asm;
        call("_t_planes4", aj);   /* again, other garbage in the scratch registers */
        T_CHECK(!memcmp(keep, c1, count < 64 ? count : 64) && ret1 == j->ret_asm, "planes4: a second run gave other codes (a register read before it was written)");
        for (k = 0; k < count; k++) {   /* against the exact side of each plane: a bit may differ only inside the bound */
            const float *p = (const float *)((const char *)pts + k * stride);
            unsigned e_code = 0u, unsure = 0u;
            for (i = 0; i < 4; i++) {
                double pm;
                const double e = exact_dist(pl[i], p, &pm);
                if (e < 0.0) e_code |= 1u << i;
                if (fabs(e) <= (pm + fabs(e)) * BOUND) unsure |= 1u << i;
            }
            T_CHECK(!((c1[k] ^ e_code) & ~unsure), "planes4: code %x, exact %x, outside the bound", c1[k], e_code);
            if ((c1[k] ^ e_code) & unsure) band++;
        }
        sh4_alloc_reset(S);
    }
    printf("planes4: SH-4 loop == C form on the SH-4; %d codes differed from the exact side, all inside the bound\n", band);
}

static void test_planes6(void) {
    static const uint32_t strides[] = { 16, 20, 32 };
    int trial;
    for (trial = 0; trial < 300; trial++) {
        const uint32_t stride = strides[trial % 3], count = t_rand() % 33u;
        const uint32_t aj = ram(sizeof(job_planes6_t), 4, 0), ap = ram(96, 16, trial & 1 ? 8 : 0), as = ram(count * stride + 4, 8, 4);
        const uint32_t ao1 = ram(count + 2, 1, 0), ao2 = ram(count + 2, 1, 0), asg = ram(count * 4 + 4, 4, 0);
        job_planes6_t *j = (job_planes6_t *)host(aj, sizeof *j);
        float *sp = (float *)host(as, count * stride + 4), pl[6][4];
        uint8_t *o1 = (uint8_t *)host(ao1, count + 2), *o2 = (uint8_t *)host(ao2, count + 2), keep[64];
        uint32_t *single = (uint32_t *)host(asg, count * 4 + 4), k;
        shz_vec4_t pv[6];
        uint8_t *sim = (uint8_t *)host(ap, 96);
        int i;
        for (i = 0; i < 6; i++) { random_plane(pl[i], 4.0f); pv[i] = shz_vec4_init(pl[i][0], pl[i][1], pl[i][2], pl[i][3]); }
        {   /* the SH-4 layout: 16 floats column major, then the two cap planes */
            ksma_planes4_t four;
            ksma_planes4_set(&four, pv[0], pv[1], pv[2], pv[3]);
            copy_bytes(sim, &four, 64);
            copy_bytes(sim + 64, pl[4], 16);
            copy_bytes(sim + 80, pl[5], 16);
        }
        for (k = 0; k < count * stride / 4; k++) sp[k] = t_frand(-8, 8);
        for (k = 0; k < count; k++) {
            float *s = (float *)((char *)sp + k * stride);
            s[3] = t_frand(0.0f, 3.0f);
            if (k % 3u == 0u) {   /* every third sphere touching a plane as nearly as floats allow */
                double pm;
                s[3] = (float)fabs(exact_dist(pl[k % 6u], s, &pm));
            }
        }
        j->planes = ap; j->spheres = as; j->stride = stride; j->count = count; j->out_asm = ao1; j->out_c = ao2; j->single = asg;
        fill_bytes(o1, 0xee, count + 2); fill_bytes(o2, 0xee, count + 2);
        call("_t_planes6", aj);
        T_CHECK(!memcmp(o1, o2, count + 2), "planes6 stride %u count %u: the SH-4 loop and the C form differ", (unsigned)stride, (unsigned)count);
        T_CHECK(o1[count] == 0xee, "planes6: the SH-4 loop wrote past its last mask");
        copy_bytes(keep, o1, count < 64 ? count : 64);
        call("_t_planes6", aj);
        T_CHECK(!memcmp(keep, o1, count < 64 ? count : 64), "planes6: a second run gave other masks");
        for (k = 0; k < count; k++) {
            const float *s = (const float *)((const char *)sp + k * stride);
            unsigned out_e = 0u, cross_e = 0u, unsure = 0u;
            for (i = 0; i < 6; i++) {
                double pm;
                const double e = exact_dist(pl[i], s, &pm), bound = (pm + fabs(e)) * BOUND;
                if (e < -(double)s[3]) out_e |= 1u << i;
                else if (e <= (double)s[3]) cross_e |= 1u << i;
                if (fabs(e + s[3]) <= bound || fabs(e - s[3]) <= bound) unsure |= 1u << i;
            }
            T_CHECK(o1[k] == KSMA_SPHERE_OUT(single[k]), "planes6: batch mask %02x, single %02x", o1[k], (unsigned)KSMA_SPHERE_OUT(single[k]));
            T_CHECK(!((KSMA_SPHERE_OUT(single[k]) ^ out_e) & ~unsure), "planes6: OUT %02x, exact %02x, outside the bound", (unsigned)KSMA_SPHERE_OUT(single[k]), out_e);
            T_CHECK(!((KSMA_SPHERE_CROSS(single[k]) ^ cross_e) & ~unsure), "planes6: CROSS %02x, exact %02x, outside the bound", (unsigned)KSMA_SPHERE_CROSS(single[k]), cross_e);
        }
        sh4_alloc_reset(S);
    }
    printf("planes6: SH-4 loop == C form == single routine on the SH-4; classes exact outside the bound\n");
}

/* -- the camera's planes (ksma_planes6_from_view) as the SH-4 builds them, against a
   double-precision build -- */

/* The view in double: V[r][c] is row r of column c of the record's column-major matrix. */
static void view_double(const float *v16, double V[4][4]) {
    int c, r;

    for (c = 0; c < 4; c++)
        for (r = 0; r < 4; r++)
            V[r][c] = (double)v16[4 * c + r];
}

/* The six planes in double: each view-space plane q, its world part V^T q, scaled to a unit
   normal. */
static void ref_view_planes(const double V[4][4], double kx, double ky, double near, double far,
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
static void random_view_rotation(double R[3][3]) {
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

static void test_view(void) {
    /* 2^-20: the bound is this, times 1 + far + 200 */
    static const double BOUND_UNIT = 9.5367431640625e-07;
    double worst = 0.0;
    unsigned fails = 0;
    int trial;

    for (trial = 0; trial < 300; trial++) {
        const uint32_t aj = ram(sizeof(job_planes6_view_t), 4, 0);
        job_planes6_view_t *job = (job_planes6_view_t *)host(aj, sizeof *job);
        double R[3][3], t[3], V[4][4], ref[6][4], scale;
        float keep[24];
        uint32_t c, r;
        int i, k;

        random_view_rotation(R);
        for (i = 0; i < 3; i++)
            t[i] = (double)t_frand(-50.0f, 50.0f);
        for (c = 0; c < 3; c++)
            for (r = 0; r < 3; r++)
                job->view[4 * c + r] = (float)R[r][c];
        for (r = 0; r < 3; r++)
            job->view[12 + r] = (float)t[r];
        job->view[3] = 0.0f;
        job->view[7] = 0.0f;
        job->view[11] = 0.0f;
        job->view[15] = 1.0f;
        job->focal = t_frand(100.0f, 800.0f);
        job->half_w = t_frand(100.0f, 400.0f);
        job->half_h = t_frand(80.0f, 300.0f);
        job->near = t_frand(0.05f, 5.0f);
        job->far = job->near + t_frand(5.0f, 1000.0f);

        /* the reference from the float values the SH-4 is given: only the routine's own error is
           measured */
        view_double(job->view, V);
        ref_view_planes(V, (double)job->half_w / (double)job->focal,
                        (double)job->half_h / (double)job->focal,
                        (double)job->near, (double)job->far, ref);
        scale = (1.0 + (double)job->far + 200.0) * BOUND_UNIT;

        for (k = 0; k < 24; k++)
            job->out[k] = 1234.5f;
        call("_t_planes6_from_view", aj);
        copy_bytes(keep, job->out, sizeof keep);
        for (k = 0; k < 24; k++)
            job->out[k] = -77.0f;   /* a second run from other garbage gives the same bits */
        call("_t_planes6_from_view", aj);
        T_CHECK(!memcmp(keep, job->out, sizeof keep),
                "planes6_from_view: a second run gave other bits");

        for (i = 0; i < 6; i++) {
            for (k = 0; k < 4; k++) {
                /* planes 0..3 are the four rows (column k holds component k of each); planes 4,
                   5 the caps */
                const float got = i < 4 ? job->out[4 * k + i] : job->out[16 + 4 * (i - 4) + k];
                const double e = fabs((double)got - ref[i][k]) / scale;

                if (e > worst)
                    worst = e;
                if (e > 1.0)
                    fails++;
            }
        }
        sh4_alloc_reset(S);
    }
    T_CHECK(fails == 0, "planes6_from_view: %u parts outside the 2^-20 bound", fails);
    printf("planes6_from_view: SH-4 worst part %g of the 2^-20 bound\n", worst);
}


int main(int argc, char **argv) {
    const int rc = check_open(argc, argv);
    if (rc) return rc;
    test_planes4();
    test_planes6();
    test_view();
    return t_done("planes_check");
}
