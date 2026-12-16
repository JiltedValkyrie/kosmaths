/* KOSMOS Maths tests: ksma_seam_pair as the SH-4 runs it

   seam_pair_check.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   seam_pair_check <seam_pair_kernels.elf>
   Counts 1 to 40 of vertices, with random bones (a rotation, a scale and a translation each),
   random positions and normals, and weights that cycle through 0, 1 and random values. Each
   case runs four ways in the interpreter:
   - t_pair: the SH-4 loop. Each position and normal component is within BOUND_MARGIN times
     2^-21 (SA + SB) of the value worked in double, w A p + (1 - w) B p with the same float w.
     The fourth float of a position is exactly 1, of a normal exactly 0.
   - t_pair_c: the plain C form, run on the SH-4, checked the same way.
   - t_pair_pr: the SH-4 loop entered with FPSCR.PR = 1. Its results must match the t_pair
     results bit for bit, its FPSCR after the call is the one it was entered with, and the
     caller's FPSCR is given back.
   - t_pair_pr with FPSCR.FR = 1 as well: its results must match the PR = 1 run bit for bit.
   The SH-4 loop and the C form must agree with each other to twice the bound.
   In each run the output rows the call does not own (one guard row before the outputs and the
   rows after the last one) must keep their guard value.
*/

#include <ksma_seam_pair.h>

#include "sh4_check.h"
#include "seam_pair_jobs.h"

#define MAX_COUNT    40u
#define POOL_BONES   4u
#define SH4_TRIALS   6u
#define ROWS         (MAX_COUNT + 2u)
#define BUF_BYTES    (ROWS * 16u)
#define GUARD_BITS   0xa5a5a5a5u
#define BOUND_UNIT   4.76837158203125e-07 /* 2^-21 */
#define BOUND_MARGIN 2.0
#define BONE_BYTES   48u
#define BONE_FLOATS  12u
#define PR1_FPSCR    0x00080000u
#define FR1_FPSCR    0x00200000u
#define SELF_EVERY   5u

enum { RUN_SH4, RUN_C, RUN_PR, RUN_PR_FR, RUN_COUNT };

static const char *const run_call[RUN_COUNT] = { "_t_pair", "_t_pair_c", "_t_pair_pr",
                                                 "_t_pair_pr" };
static const uint32_t run_fpscr[RUN_COUNT] = { 0u, 0u, PR1_FPSCR, PR1_FPSCR | FR1_FPSCR };
static const char *const run_name[RUN_COUNT] = { "SH-4 loop", "C form", "SH-4 loop, PR = 1",
                                                 "SH-4 loop, PR = 1 and FR = 1" };

static float pos_in[MAX_COUNT][4] __attribute__((aligned(8)));
static float nrm_in[MAX_COUNT][4] __attribute__((aligned(8)));
static float weight_in[MAX_COUNT] __attribute__((aligned(8)));
static ksma_skin_bone_t pool[POOL_BONES] __attribute__((aligned(16)));

static uint32_t job_addr;
static uint32_t bones_addr;
static uint32_t pos_addr;
static uint32_t nrm_addr;
static uint32_t weight_addr;
static uint32_t out_pos_addr[RUN_COUNT];
static uint32_t out_nrm_addr[RUN_COUNT];
static unsigned ia;
static unsigned ib;
static double worst[RUN_COUNT];
static double worst_cross;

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

/* One component: got against want, within BOUND_MARGIN times BOUND_UNIT times sum. The worst
   error, in units of BOUND_UNIT times sum, is kept in *slot. */
static void check_value(double got, double want, double sum, double *slot, const char *what,
                        unsigned k, int c) {
    const double err = fabs(got - want);
    const double unit = BOUND_UNIT * sum;
    const double limit = BOUND_MARGIN * unit;

    if (sum > 0.0 && err / unit > *slot) {
        *slot = err / unit;
    }
    T_CHECK(err <= limit, "%s, vertex %u, component %d: got %.9g, want %.9g, bound %.3g",
            what, k, c, got, want, limit);
}

static float (*rows_of(uint32_t addr))[4] {
    return (float (*)[4])host(addr, BUF_BYTES);
}

/* Each run's outputs against the double value, its fourth floats exact, the runs that
   enter with PR = 1 equal to the plain run bit for bit, and the SH-4 loop against the C form. */
static void check_vertex(unsigned k, const ksma_skin_bone_t *a, const ksma_skin_bone_t *b) {
    const float (*op[RUN_COUNT])[4];
    const float (*on[RUN_COUNT])[4];
    double want_p[3];
    double want_n[3];
    double sum_p[3];
    double sum_n[3];
    unsigned r;
    int c;

    for (r = 0; r < RUN_COUNT; r++) {
        op[r] = rows_of(out_pos_addr[r]);
        on[r] = rows_of(out_nrm_addr[r]);
    }
    reference(pos_in[k], nrm_in[k], a, b, weight_in[k], want_p, want_n, sum_p, sum_n);
    for (r = 0; r < RUN_COUNT; r++) {
        for (c = 0; c < 3; c++) {
            check_value((double)op[r][k + 1u][c], want_p[c], sum_p[c], &worst[r], run_name[r],
                        k, c);
            check_value((double)on[r][k + 1u][c], want_n[c], sum_n[c], &worst[r], run_name[r],
                        k, c);
        }
        T_CHECK(op[r][k + 1u][3] == 1.0f, "%s, vertex %u: position w %.9g, want 1",
                run_name[r], k, (double)op[r][k + 1u][3]);
        T_CHECK(on[r][k + 1u][3] == 0.0f, "%s, vertex %u: normal w %.9g, want 0",
                run_name[r], k, (double)on[r][k + 1u][3]);
    }
    for (c = 0; c < 3; c++) {
        check_value((double)op[RUN_SH4][k + 1u][c], (double)op[RUN_C][k + 1u][c],
                    2.0 * sum_p[c], &worst_cross, "SH-4 loop against the C form", k, c);
    }
    for (r = RUN_PR; r < RUN_COUNT; r++) {
        for (c = 0; c < 4; c++) {
            T_CHECK(t_bits(op[r][k + 1u][c]) == t_bits(op[RUN_SH4][k + 1u][c]),
                    "%s, vertex %u, position component %d: bits differ from the plain run",
                    run_name[r], k, c);
            T_CHECK(t_bits(on[r][k + 1u][c]) == t_bits(on[RUN_SH4][k + 1u][c]),
                    "%s, vertex %u, normal component %d: bits differ from the plain run",
                    run_name[r], k, c);
        }
    }
}

static void fill_guards(uint32_t addr) {
    float (*rows)[4] = rows_of(addr);
    unsigned r;
    unsigned c;

    for (r = 0; r < ROWS; r++) {
        for (c = 0; c < 4u; c++) {
            rows[r][c] = t_float(GUARD_BITS);
        }
    }
}

/* Rows 0 and count + 1 onward are not outputs: they must still hold the guard value. */
static void check_guard(uint32_t addr, unsigned count, const char *what) {
    const float (*rows)[4] = rows_of(addr);
    unsigned r;
    unsigned c;

    for (r = 0; r < ROWS; r++) {
        if (r >= 1u && r <= count) {
            continue;
        }
        for (c = 0; c < 4u; c++) {
            T_CHECK(t_bits(rows[r][c]) == GUARD_BITS, "%s, count %u: row %u component %u written",
                    what, count, r, c);
        }
    }
}

static void set_job(unsigned run, unsigned count) {
    job_seam_pair_t *j = (job_seam_pair_t *)host(job_addr, sizeof *j);

    j->out_pos = out_pos_addr[run] + 16u;
    j->out_nrm = out_nrm_addr[run] + 16u;
    j->pos = pos_addr;
    j->nrm = nrm_addr;
    j->weight = weight_addr;
    j->bone_a = bones_addr + ia * BONE_BYTES;
    j->bone_b = bones_addr + ib * BONE_BYTES;
    j->count = count;
    j->fpscr_in = run_fpscr[run];
    j->fpscr_out = 0u;
}

static void put_bones(void) {
    float *d = (float *)host(bones_addr, POOL_BONES * BONE_BYTES);
    unsigned i;
    int r;
    int c;

    for (i = 0; i < POOL_BONES; i++) {
        for (r = 0; r < 3; r++) {
            const float *src = &pool[i].row[r].x;

            for (c = 0; c < 4; c++) {
                d[i * BONE_FLOATS + (unsigned)r * 4u + (unsigned)c] = src[c];
            }
        }
    }
}

static void put_inputs(unsigned count) {
    float (*p)[4] = rows_of(pos_addr);
    float (*n)[4] = rows_of(nrm_addr);
    float *w = (float *)host(weight_addr, MAX_COUNT * 4u);
    unsigned k;
    unsigned c;

    for (k = 0; k < count; k++) {
        for (c = 0; c < 4u; c++) {
            p[k][c] = pos_in[k][c];
            n[k][c] = nrm_in[k][c];
        }
        w[k] = weight_in[k];
    }
}

static void run_case(unsigned count) {
    unsigned r;
    unsigned k;

    for (r = 0; r < RUN_COUNT; r++) {
        fill_guards(out_pos_addr[r]);
        fill_guards(out_nrm_addr[r]);
    }
    for (r = 0; r < RUN_COUNT; r++) {
        const job_seam_pair_t *j;

        set_job(r, count);
        call(run_call[r], job_addr);
        j = (const job_seam_pair_t *)host(job_addr, sizeof *j);
        if (r >= RUN_PR) {
            T_CHECK(j->fpscr_out == run_fpscr[r], "%s, count %u: FPSCR %08x after, entered %08x",
                    run_name[r], (unsigned)count, (unsigned)j->fpscr_out,
                    (unsigned)run_fpscr[r]);
        }
    }
    for (k = 0; k < count; k++) {
        check_vertex(k, &pool[ia], &pool[ib]);
    }
    for (r = 0; r < RUN_COUNT; r++) {
        check_guard(out_pos_addr[r], count, run_name[r]);
        check_guard(out_nrm_addr[r], count, run_name[r]);
    }
}

static void alloc_all(void) {
    unsigned r;

    job_addr = ram(sizeof(job_seam_pair_t), 4u, 0);
    bones_addr = ram(POOL_BONES * BONE_BYTES, 4u, 0);
    pos_addr = ram(MAX_COUNT * 16u, 8u, 0);
    nrm_addr = ram(MAX_COUNT * 16u, 8u, 0);
    weight_addr = ram(MAX_COUNT * 4u, 4u, 0);
    for (r = 0; r < RUN_COUNT; r++) {
        out_pos_addr[r] = ram(BUF_BYTES, 8u, 0);
        out_nrm_addr[r] = ram(BUF_BYTES, 8u, 0);
    }
}

int main(int argc, char **argv) {
    const int open = check_open(argc, argv);
    unsigned count;
    unsigned trial;
    unsigned i;
    unsigned cases = 0u;

    if (open) {
        return open;
    }
    sh4_seed(S, 0x5eed1174u);
    alloc_all();
    for (count = 1; count <= MAX_COUNT; count++) {
        for (trial = 0; trial < SH4_TRIALS; trial++) {
            for (i = 0; i < POOL_BONES; i++) {
                random_bone(&pool[i]);
            }
            ia = t_rand() % POOL_BONES;
            ib = trial % SELF_EVERY == 0u ? ia : t_rand() % POOL_BONES;
            random_inputs(count);
            put_bones();
            put_inputs(count);
            run_case(count);
            cases++;
        }
    }
    printf("seam_pair: %u cases, counts 1 .. %u; worst error in units of 2^-21 (SA + SB): "
           "SH-4 loop %.4f, C form %.4f, PR = 1 %.4f, PR = 1 and FR = 1 %.4f; SH-4 against C "
           "%.4f of 2 (SA + SB); bound margin %.1f\n", cases, MAX_COUNT, worst[RUN_SH4],
           worst[RUN_C], worst[RUN_PR], worst[RUN_PR_FR], worst_cross, BOUND_MARGIN);
    return t_done("seam_pair_check");
}
