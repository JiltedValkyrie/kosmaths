/* KOSMOS Maths tests: ksma_seam_pair.h on the host, the plain C form (SH4ZAM's software back end)

   seam_pair_test.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   What is checked:
   - ksma_seam_pair_c for every count from 0 to 40. Each run uses random bones (a rotation, a
     scale and a translation each), random positions and normals, and weights that cycle
     through 0, 1 and random values.
   - each position and normal component is within BOUND_MARGIN times 2^-21 (SA + SB) of the
     value worked in double: w A p + (1 - w) B p with the same float w. SA and SB are the sums
     of the absolute values of the terms of A p and B p. A normal uses the 3 x 3 parts only.
   - the fourth float of a position is exactly 1 and of a normal exactly 0
   - the output rows the call does not own (one guard row before the outputs and every row
     after the last one) keep their guard value, count 0 included
   The SH-4 loop is run by seam_pair_check.c.
*/

#include <ksma_seam_pair.h>

#include "ksma_test.h"

#define MAX_COUNT    40u
#define POOL_BONES   4u
#define TRIALS       48u
#define ROWS         (MAX_COUNT + 2u)
#define GUARD_BITS   0xa5a5a5a5u
#define BOUND_UNIT   4.76837158203125e-07 /* 2^-21 */
#define BOUND_MARGIN 2.0
#define SELF_EVERY   5u

static float pos_in[MAX_COUNT][4] __attribute__((aligned(8)));
static float nrm_in[MAX_COUNT][4] __attribute__((aligned(8)));
static float weight_in[MAX_COUNT] __attribute__((aligned(8)));
static float out_pos_buf[ROWS][4] __attribute__((aligned(8)));
static float out_nrm_buf[ROWS][4] __attribute__((aligned(8)));
static ksma_skin_bone_t pool[POOL_BONES] __attribute__((aligned(16)));
static double worst_ratio;

/* A bone: a random rotation (from a unit quaternion), a scale in [0.5, 2] and a translation. */
static void random_bone(ksma_skin_bone_t *bone) {
    double q[4];
    double len;
    double scale = t_frand(0.5f, 2.0f);
    double m[3][3];
    unsigned k;
    int r;
    int c;

    do {
        len = 0.0;
        for (k = 0; k < 4u; k++) {
            q[k] = t_frand(-1.0f, 1.0f);
            len += q[k] * q[k];
        }
    } while (len < 0.01);
    len = sqrt(len);
    for (k = 0; k < 4u; k++) {
        q[k] /= len;
    }
    m[0][0] = 1.0 - 2.0 * (q[2] * q[2] + q[3] * q[3]);
    m[0][1] = 2.0 * (q[1] * q[2] - q[3] * q[0]);
    m[0][2] = 2.0 * (q[1] * q[3] + q[2] * q[0]);
    m[1][0] = 2.0 * (q[1] * q[2] + q[3] * q[0]);
    m[1][1] = 1.0 - 2.0 * (q[1] * q[1] + q[3] * q[3]);
    m[1][2] = 2.0 * (q[2] * q[3] - q[1] * q[0]);
    m[2][0] = 2.0 * (q[1] * q[3] - q[2] * q[0]);
    m[2][1] = 2.0 * (q[2] * q[3] + q[1] * q[0]);
    m[2][2] = 1.0 - 2.0 * (q[1] * q[1] + q[2] * q[2]);
    for (r = 0; r < 3; r++) {
        float *row = &bone->row[r].x;

        for (c = 0; c < 3; c++) {
            row[c] = (float)(scale * m[r][c]);
        }
        row[3] = t_frand(-20.0f, 20.0f);
    }
}

/* The weight of vertex k: 0, then 1, then a random value in [0, 1]. */
static float weight_for(unsigned k) {
    if (k % 3u == 0u) {
        return 0.0f;
    }
    if (k % 3u == 1u) {
        return 1.0f;
    }
    return t_frand(0.0f, 1.0f);
}

static void random_inputs(unsigned count) {
    unsigned k;
    unsigned c;

    for (k = 0; k < count; k++) {
        for (c = 0; c < 3u; c++) {
            pos_in[k][c] = t_frand(-10.0f, 10.0f);
            nrm_in[k][c] = t_frand(-1.0f, 1.0f);
        }
        pos_in[k][3] = 1.0f;
        nrm_in[k][3] = 0.0f;
        weight_in[k] = weight_for(k);
    }
}

/* One vertex worked in double: the exact position and normal, and the sums of the absolute
   terms that set the bound. */
static void reference(const float p[4], const float n[4], const ksma_skin_bone_t *a,
                      const ksma_skin_bone_t *b, float w, double pos[3], double nrm[3],
                      double sum_p[3], double sum_n[3]) {
    const double wd = (double)w;
    int r;
    int c;

    for (r = 0; r < 3; r++) {
        const float *ra = &a->row[r].x;
        const float *rb = &b->row[r].x;
        double pa = ra[3];
        double pb = rb[3];
        double na = 0.0;
        double nb = 0.0;
        double sp = fabs(ra[3]) + fabs(rb[3]);
        double sn = 0.0;

        for (c = 0; c < 3; c++) {
            const double ta = (double)ra[c] * (double)p[c];
            const double tb = (double)rb[c] * (double)p[c];
            const double ma = (double)ra[c] * (double)n[c];
            const double mb = (double)rb[c] * (double)n[c];

            pa += ta;
            pb += tb;
            na += ma;
            nb += mb;
            sp += fabs(ta) + fabs(tb);
            sn += fabs(ma) + fabs(mb);
        }
        pos[r] = wd * pa + (1.0 - wd) * pb;
        nrm[r] = wd * na + (1.0 - wd) * nb;
        sum_p[r] = sp;
        sum_n[r] = sn;
    }
}

/* One component against its value in double: the error must be within BOUND_MARGIN times
   BOUND_UNIT times the sum. The worst error, in units of BOUND_UNIT times the sum, is kept. */
static void check_value(double got, double want, double sum, const char *what, unsigned k,
                        int c) {
    const double err = fabs(got - want);
    const double unit = BOUND_UNIT * sum;
    const double limit = BOUND_MARGIN * unit;

    if (sum > 0.0 && err / unit > worst_ratio) {
        worst_ratio = err / unit;
    }
    T_CHECK(err <= limit, "%s, vertex %u, component %d: got %.9g, want %.9g, bound %.3g",
            what, k, c, got, want, limit);
}

static void check_vertex(unsigned k, const ksma_skin_bone_t *a, const ksma_skin_bone_t *b,
                         const float (*op)[4], const float (*on)[4]) {
    double want_p[3];
    double want_n[3];
    double sum_p[3];
    double sum_n[3];
    int c;

    reference(pos_in[k], nrm_in[k], a, b, weight_in[k], want_p, want_n, sum_p, sum_n);
    for (c = 0; c < 3; c++) {
        check_value((double)op[k][c], want_p[c], sum_p[c], "position", k, c);
        check_value((double)on[k][c], want_n[c], sum_n[c], "normal", k, c);
    }
    T_CHECK(op[k][3] == 1.0f, "vertex %u: position w %.9g, want 1", k, (double)op[k][3]);
    T_CHECK(on[k][3] == 0.0f, "vertex %u: normal w %.9g, want 0", k, (double)on[k][3]);
}

static void fill_guards(void) {
    unsigned r;
    unsigned c;

    for (r = 0; r < ROWS; r++) {
        for (c = 0; c < 4u; c++) {
            out_pos_buf[r][c] = t_float(GUARD_BITS);
            out_nrm_buf[r][c] = t_float(GUARD_BITS);
        }
    }
}

/* Rows 0 and count + 1 onward are not outputs: they must still hold the guard value. */
static void check_guard(const float (*buf)[4], unsigned count, const char *what) {
    unsigned r;
    unsigned c;

    for (r = 0; r < ROWS; r++) {
        if (r >= 1u && r <= count) {
            continue;
        }
        for (c = 0; c < 4u; c++) {
            T_CHECK(t_bits(buf[r][c]) == GUARD_BITS, "%s, count %u: row %u component %u written",
                    what, count, r, c);
        }
    }
}

static void check_count(unsigned count) {
    unsigned trial;

    for (trial = 0; trial < TRIALS; trial++) {
        unsigned i;
        unsigned ia;
        unsigned ib;
        const ksma_skin_bone_t *a;
        const ksma_skin_bone_t *b;
        float (*op)[4] = out_pos_buf + 1;
        float (*on)[4] = out_nrm_buf + 1;
        unsigned k;

        for (i = 0; i < POOL_BONES; i++) {
            random_bone(&pool[i]);
        }
        ia = t_rand() % POOL_BONES;
        ib = trial % SELF_EVERY == 0u ? ia : t_rand() % POOL_BONES;
        a = &pool[ia];
        b = &pool[ib];
        random_inputs(count);
        fill_guards();
        ksma_seam_pair_c(op, on, pos_in, nrm_in, weight_in, a, b, count);
        for (k = 0; k < count; k++) {
            check_vertex(k, a, b, op, on);
        }
        check_guard(out_pos_buf, count, "position");
        check_guard(out_nrm_buf, count, "normal");
    }
}

int main(void) {
    unsigned count;

    for (count = 0; count <= MAX_COUNT; count++) {
        check_count(count);
    }
    printf("seam_pair: counts 0 .. %u, %u trials each; worst error %.4f of the bound "
           "(margin %.1f)\n", MAX_COUNT, TRIALS, worst_ratio, BOUND_MARGIN);
    return t_done("seam_pair_test");
}
