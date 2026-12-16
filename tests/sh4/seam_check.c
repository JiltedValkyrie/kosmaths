/* KOSMOS Maths tests: ksma_seam_blend as the SH-4 runs it

   seam_check.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   seam_check <seam_kernels.elf>
   Random records of 16, 24 or 32 bytes with random skin words, bones (rotation and
   translation) and unit normals, run on the SH-4 (t_seam), in its plain C form on the SH-4
   (t_seam_c), and in double on the host:
   - the positions and normals against the double reference, each component within the bound
     the header states, plus 2^-20 for the final store (as seam_test.c does); the worst error
     and the worst share of its bound are printed
   - the routine against its C form: bit for bit for a vertex on one bone; a blended vertex may
     differ in its last bits (the header says so) and must differ by no more than twice its
     bound; the number of such vertices is printed
   - the fourth float of each normal written as 0 in both forms
   - nothing written past the end of either output, in both forms
   - count 0 writes nothing and leaves XMTRX as it was; otherwise XMTRX holds the last
     vertex's first bone, with the row of 0 0 0 1 for the fourth row
   - out_pos on 4 mod 8 and out_nrm on 0 mod 8, as the test allocates them
   - a caller with FPSCR PR = 1: the routine's FPSCR is the one the caller set, and the
     caller's FPSCR is back after the call; its outputs are compared with the PR = 0 outputs
     and with the reference, and printed (the check does not fail on them)
*/

#include <ksma_seam.h>

#include "sh4_check.h"
#include "seam_jobs.h"

#define MAX_N        200u
#define MAX_BONES    40u
#define TRIALS       300u
#define GUARD_BYTES  64u
#define GUARD_BYTE   0x5au
#define BOUND_UNIT   9.5367431640625e-07 /* 2^-20 */
#define POS_BYTES    12u
#define NRM_BYTES    16u
#define NRM_JUNK     7.0f
#define FPSCR_PR     0x00080000u
#define PR_COUNT     50u
#define CHECK_SEED   0x5eed5ea1u
#define WORD_FIRST   12u
#define WEIGHT_SCALE (1.0f / 32767.0f)

static const uint32_t strides[] = { 24u, 32u, 16u };
static const uint32_t stride_count = sizeof strides / sizeof strides[0];

/* XMTRX before each call, so a routine that leaves it alone is seen */
static float sentinel[16];

typedef union {
    float f;
    uint32_t u;
} seam_bits_t;

typedef struct {
    uint32_t count;
    uint32_t bone_count;
    uint32_t stride;
    uint32_t word_at;
    uint32_t job;
    uint32_t bones;
    uint32_t in;
    uint32_t nrm_in;
    uint32_t pos;
    uint32_t nrm;
    uint32_t pos_c;
    uint32_t nrm_c;
    uint32_t pos_pr;
    uint32_t nrm_pr;
    const ksma_skin_bone_t *bn;
    const uint8_t *in_h;
    const float *nrm_h;
} trial_t;

/* The exact position and normal of one vertex, worked in double, and the bound on each
   component. */
typedef struct {
    int blend;
    int cut;
    double pos[3];
    double nrm[3];
    double bp[3];
    double bn[3];
} vertex_ref_t;

typedef struct {
    double worst_err;
    double worst_share;
    double worst_c_share;
    uint32_t vertices;
    uint32_t solo;
    uint32_t blended;
    uint32_t cut;
    uint32_t blend_bit_diffs;
} stats_t;

static stats_t st;

static uint32_t bits_of(float f) {
    seam_bits_t b;

    b.f = f;
    return b.u;
}

static void put_u32(uint8_t *at, uint32_t value) {
    *(uint32_t *)(void *)at = value;
}

static void put_float(uint8_t *at, float value) {
    put_u32(at, bits_of(value));
}

static void fill_bytes(uint32_t addr, uint32_t bytes, uint8_t value) {
    uint8_t *p = (uint8_t *)host(addr, bytes);
    uint32_t i;

    for (i = 0; i < bytes; i++) {
        p[i] = value;
    }
}

/* An index in range, or now and then anything from bone_count to 255 (read as 0 or a). */
static uint32_t index_of(uint32_t bone_count) {
    const uint32_t past = t_rand() % 8u == 0u;
    const uint32_t r = t_rand();

    return past ? bone_count + r % (256u - bone_count) : r % bone_count;
}

static void random_bones(ksma_skin_bone_t *bn, uint32_t bone_count) {
    uint32_t i;
    int r;

    for (i = 0; i < bone_count; i++) {
        for (r = 0; r < 3; r++) {
            float *row = &bn[i].row[r].x;
            int c;

            for (c = 0; c < 3; c++) {
                row[c] = t_frand(-1.0f, 1.0f);
            }
            row[3] = t_frand(-20.0f, 20.0f);
        }
    }
}

/* A unit direction; its fourth float is set to a value the routine must not read. */
static void random_normal(float *n) {
    double len;
    float d[3];

    do {
        d[0] = t_frand(-1.0f, 1.0f);
        d[1] = t_frand(-1.0f, 1.0f);
        d[2] = t_frand(-1.0f, 1.0f);
        len = sqrt((double)d[0] * d[0] + (double)d[1] * d[1] + (double)d[2] * d[2]);
    } while (len < 0.1);
    n[0] = (float)((double)d[0] / len);
    n[1] = (float)((double)d[1] / len);
    n[2] = (float)((double)d[2] / len);
    n[3] = NRM_JUNK;
}

/* The position and normal of one vertex in double, with the float weight w. blend: both bones
   are used; otherwise only bone a. The normal uses the 3 x 3 part of each bone only. */
static void reference(const ksma_skin_bone_t *bn, const float s[3], const float n[3],
                      uint32_t a, uint32_t b, float w, int blend, double pos[3], double nrm[3],
                      double bp[3], double bnn[3]) {
    int r;

    for (r = 0; r < 3; r++) {
        const float *ra = &bn[a].row[r].x;
        const float *rb = &bn[b].row[r].x;
        double pa = (double)ra[3];
        double pb = (double)rb[3];
        double sa = fabs((double)ra[3]);
        double sb = fabs((double)rb[3]);
        double na = 0.0;
        double nb = 0.0;
        double sna = 0.0;
        double snb = 0.0;
        int c;

        for (c = 0; c < 3; c++) {
            const double ta = (double)ra[c] * (double)s[c];
            const double tb = (double)rb[c] * (double)s[c];
            const double ma = (double)ra[c] * (double)n[c];
            const double mb = (double)rb[c] * (double)n[c];

            pa += ta;
            pb += tb;
            sa += fabs(ta);
            sb += fabs(tb);
            na += ma;
            nb += mb;
            sna += fabs(ma);
            snb += fabs(mb);
        }
        if (blend) {
            pos[r] = (double)w * pa + (1.0 - (double)w) * pb;
            nrm[r] = (double)w * na + (1.0 - (double)w) * nb;
            bp[r] = ((double)w * sa + (1.0 - (double)w) * sb) * BOUND_UNIT + BOUND_UNIT;
            bnn[r] = ((double)w * sna + (1.0 - (double)w) * snb) * BOUND_UNIT + BOUND_UNIT;
        } else {
            pos[r] = pa;
            nrm[r] = na;
            bp[r] = sa * BOUND_UNIT + BOUND_UNIT;
            bnn[r] = sna * BOUND_UNIT + BOUND_UNIT;
        }
    }
}

/* Vertex k of the trial, read back from the record the check wrote. */
static void vertex_ref(const trial_t *t, uint32_t k, vertex_ref_t *v) {
    const uint8_t *rec = t->in_h + k * t->stride;
    const float *s = (const float *)(const void *)rec;
    const float *n = t->nrm_h + 4 * k;
    const uint32_t word = *(const uint32_t *)(const void *)(rec + t->word_at);
    const uint32_t a = ksma_skin_a(word, t->bone_count);
    const uint32_t b = ksma_skin_b(word, t->bone_count);
    const uint32_t q = word >> 16;
    const float w = (float)q * WEIGHT_SCALE;

    v->blend = q < KSMA_SKIN_SOLO && b != a;
    v->cut = q >= KSMA_SKIN_SOLO && b != a;
    reference(t->bn, s, n, a, v->blend ? b : a, w, v->blend, v->pos, v->nrm, v->bp, v->bn);
}

static void update_worst(double *worst, double value) {
    if (value > *worst) {
        *worst = value;
    }
}

/* Each output against the reference. enforce: check it and count the vertex kinds. Returns
   the worst share of a bound. */
static double check_reference(const trial_t *t, const float *op, const float *on, int enforce) {
    double worst = 0.0;
    uint32_t k;

    for (k = 0; k < t->count; k++) {
        vertex_ref_t v;
        int r;

        vertex_ref(t, k, &v);
        if (enforce) {
            st.vertices++;
            st.blended += (uint32_t)v.blend;
            st.solo += (uint32_t)!v.blend;
            st.cut += (uint32_t)v.cut;
        }
        for (r = 0; r < 3; r++) {
            const double dp = fabs((double)op[3 * k + r] - v.pos[r]);
            const double dn = fabs((double)on[4 * k + r] - v.nrm[r]);

            update_worst(&worst, dp / v.bp[r]);
            update_worst(&worst, dn / v.bn[r]);
            if (enforce) {
                update_worst(&st.worst_err, dp);
                update_worst(&st.worst_err, dn);
                T_CHECK(dp <= v.bp[r], "vertex %u axis %d position: %.9g against %.9g",
                        (unsigned)k, r, (double)op[3 * k + r], v.pos[r]);
                T_CHECK(dn <= v.bn[r], "vertex %u axis %d normal: %.9g against %.9g",
                        (unsigned)k, r, (double)on[4 * k + r], v.nrm[r]);
            }
        }
        if (enforce) {
            T_CHECK(bits_of(on[4 * k + 3]) == 0u, "vertex %u: normal's fourth float is not 0",
                    (unsigned)k);
        }
    }
    return worst;
}

/* The routine against its C form, both on the SH-4. */
static void check_c_form(const trial_t *t, const float *op, const float *on, const float *cp,
                         const float *cn) {
    uint32_t k;

    for (k = 0; k < t->count; k++) {
        vertex_ref_t v;
        int r;

        vertex_ref(t, k, &v);
        for (r = 0; r < 3; r++) {
            const double dp = fabs((double)op[3 * k + r] - (double)cp[3 * k + r]);
            const double dn = fabs((double)on[4 * k + r] - (double)cn[4 * k + r]);

            if (!v.blend) {
                T_CHECK(bits_of(op[3 * k + r]) == bits_of(cp[3 * k + r]),
                        "vertex %u on one bone: position %d differs from the C form",
                        (unsigned)k, r);
                T_CHECK(bits_of(on[4 * k + r]) == bits_of(cn[4 * k + r]),
                        "vertex %u on one bone: normal %d differs from the C form",
                        (unsigned)k, r);
            } else {
                st.blend_bit_diffs += (uint32_t)(bits_of(op[3 * k + r]) != bits_of(cp[3 * k + r]));
                st.blend_bit_diffs += (uint32_t)(bits_of(on[4 * k + r]) != bits_of(cn[4 * k + r]));
                update_worst(&st.worst_c_share, dp / (2.0 * v.bp[r]));
                update_worst(&st.worst_c_share, dn / (2.0 * v.bn[r]));
                T_CHECK(dp <= 2.0 * v.bp[r], "blended vertex %u position %d: C form differs by %g",
                        (unsigned)k, r, dp);
                T_CHECK(dn <= 2.0 * v.bn[r], "blended vertex %u normal %d: C form differs by %g",
                        (unsigned)k, r, dn);
            }
        }
        T_CHECK(bits_of(cn[4 * k + 3]) == 0u, "C form: vertex %u normal's fourth float",
                (unsigned)k);
    }
}

/* Everything past the end of an output, which the routine must not touch. */
static void check_guard(uint32_t addr, uint32_t used, uint32_t total, const char *what) {
    const uint8_t *p = (const uint8_t *)host(addr, total);
    uint32_t i;

    for (i = used; i < total; i++) {
        if (p[i] != GUARD_BYTE) {
            T_CHECK(0, "%s: byte %u past the end is %02x", what, (unsigned)i, (unsigned)p[i]);
            return;
        }
    }
    t_checks++;
}

/* XMTRX after a call: unchanged for count 0; otherwise the last vertex's first bone. Element
   c * 4 + r is row r, column c, as the loader puts the rows in. */
static void check_xmtrx(const trial_t *t, const float xm[16]) {
    uint32_t k;

    if (!t->count) {
        for (k = 0; k < 16u; k++) {
            T_CHECK(bits_of(xm[k]) == bits_of(sentinel[k]), "count 0 changed XMTRX element %u",
                    (unsigned)k);
        }
        return;
    }
    {
        const uint8_t *rec = t->in_h + (t->count - 1u) * t->stride;
        const uint32_t word = *(const uint32_t *)(const void *)(rec + t->word_at);
        const uint32_t a = ksma_skin_a(word, t->bone_count);
        uint32_t c;
        uint32_t r;

        for (c = 0; c < 4u; c++) {
            for (r = 0; r < 4u; r++) {
                float want;

                if (r < 3u) {
                    want = (&t->bn[a].row[r].x)[c];
                } else {
                    want = c == 3u ? 1.0f : 0.0f;
                }
                T_CHECK(bits_of(xm[c * 4u + r]) == bits_of(want),
                        "XMTRX row %u column %u: %g, the bone's %g", (unsigned)r, (unsigned)c,
                        (double)xm[c * 4u + r], (double)want);
            }
        }
    }
}

static void prepare(trial_t *t) {
    const uint32_t bc = t->bone_count;
    const uint32_t stride = t->stride;
    uint32_t left = 0u;
    uint32_t a = 0u;
    uint32_t k;

    t->job = ram(sizeof(job_seam_t), 4u, 0u);
    t->bones = ram(bc * (uint32_t)sizeof(ksma_skin_bone_t), 8u, 4u);
    t->bn = (const ksma_skin_bone_t *)host(t->bones, bc * (uint32_t)sizeof(ksma_skin_bone_t));
    random_bones((ksma_skin_bone_t *)(void *)t->bn, bc);

    t->in = ram(t->count * stride + 4u, 8u, 4u);
    t->in_h = (const uint8_t *)host(t->in, t->count * stride + 4u);
    for (k = 0; k < t->count; k++) {
        uint8_t *rec = (uint8_t *)(void *)(t->in_h + k * stride);
        uint32_t word_i;
        uint32_t b;
        uint32_t q;

        for (word_i = 0; word_i < stride / 4u; word_i++) {
            put_u32(rec + 4u * word_i, t_rand());
        }
        put_float(rec + 0, t_frand(-25.0f, 25.0f));
        put_float(rec + 4, t_frand(-25.0f, 25.0f));
        put_float(rec + 8, t_frand(-25.0f, 25.0f));
        if (!left) {
            a = index_of(bc);
            left = 1u + t_rand() % 20u;
        }
        left--;
        b = t_rand() % 10u == 0u ? a : index_of(bc);
        if (t_rand() % 2u) {
            q = t_rand() % KSMA_SKIN_SOLO;
        } else {
            q = t_rand() % (KSMA_SKIN_ONE + 1u);
        }
        put_u32(rec + t->word_at, a | (b << 8) | (q << 16));
    }

    t->nrm_in = ram(t->count * NRM_BYTES + 8u, 8u, 0u);
    t->nrm_h = (const float *)host(t->nrm_in, t->count * NRM_BYTES + 8u);
    for (k = 0; k < t->count; k++) {
        random_normal((float *)(void *)(t->nrm_h + 4 * k));
    }

    t->pos = ram(t->count * POS_BYTES + GUARD_BYTES, 8u, 4u);
    t->nrm = ram(t->count * NRM_BYTES + GUARD_BYTES, 8u, 0u);
    t->pos_c = ram(t->count * POS_BYTES + GUARD_BYTES, 8u, 4u);
    t->nrm_c = ram(t->count * NRM_BYTES + GUARD_BYTES, 8u, 0u);
    t->pos_pr = ram(t->count * POS_BYTES + GUARD_BYTES, 8u, 4u);
    t->nrm_pr = ram(t->count * NRM_BYTES + GUARD_BYTES, 8u, 0u);
}

/* Writes the job for one call; the outputs of the routine are out_pos and out_nrm, and the C
   form always writes the trial's own C buffers. */
static void fill_job(const trial_t *t, uint32_t out_pos, uint32_t out_nrm, uint32_t fpscr_in) {
    job_seam_t *j = (job_seam_t *)host(t->job, sizeof *j);

    j->bones = t->bones;
    j->bone_count = t->bone_count;
    j->in = t->in;
    j->in_stride = t->stride;
    j->word_at = t->word_at;
    j->nrm_in = t->nrm_in;
    j->count = t->count;
    j->out_pos = out_pos;
    j->out_nrm = out_nrm;
    j->out_pos_c = t->pos_c;
    j->out_nrm_c = t->nrm_c;
    j->fpscr_in = fpscr_in;
    j->fpscr_out = 0u;
}

static void fill_outputs(const trial_t *t, uint32_t pos, uint32_t nrm) {
    fill_bytes(pos, t->count * POS_BYTES + GUARD_BYTES, GUARD_BYTE);
    fill_bytes(nrm, t->count * NRM_BYTES + GUARD_BYTES, GUARD_BYTE);
}

static void run_public(const trial_t *t, float xm[16]) {
    fill_outputs(t, t->pos, t->nrm);
    fill_job(t, t->pos, t->nrm, 0u);
    sh4_xmtrx_set(S, sentinel);
    call("_t_seam", t->job);
    sh4_xmtrx_get(S, xm);
}

static void run_c(const trial_t *t) {
    fill_outputs(t, t->pos_c, t->nrm_c);
    fill_job(t, t->pos, t->nrm, 0u);
    call("_t_seam_c", t->job);
}

/* The routine with the caller in PR = 1, run once at the end of the check. It is not a pass or
   a fail: the interpreter either returns or stops, and this prints which, with the FPSCR it
   left and the outputs against the PR = 0 run. A stop is reported here, not through call(),
   so the rest of the check is not counted as failed. */
static void run_pr(const trial_t *t) {
    const uint32_t caller = sh4_fpscr(S);
    const uint32_t wanted = caller | FPSCR_PR;
    const float *pos = (const float *)host(t->pos, t->count * POS_BYTES + GUARD_BYTES);
    const float *nrm = (const float *)host(t->nrm, t->count * NRM_BYTES + GUARD_BYTES);
    uint32_t differ = 0u;
    uint32_t i;
    int status;
    const job_seam_t *j;
    const float *pos_pr;
    const float *nrm_pr;

    fill_outputs(t, t->pos_pr, t->nrm_pr);
    fill_job(t, t->pos_pr, t->nrm_pr, wanted);
    status = sh4_call(S, sh4_sym(S, "_t_seam_pr"), t->job, 0, 0, 0);
    j = (const job_seam_t *)host(t->job, sizeof *j);
    pos_pr = (const float *)host(t->pos_pr, t->count * POS_BYTES + GUARD_BYTES);
    nrm_pr = (const float *)host(t->nrm_pr, t->count * NRM_BYTES + GUARD_BYTES);

    printf("PR = 1 caller (%u vertices): %s\n", (unsigned)t->count,
           status ? sh4_error(S) : "the routine returned");
    printf("  FPSCR set %08x, inside the routine %08x, after the call %08x "
           "(the caller had %08x)\n", (unsigned)wanted, (unsigned)j->fpscr_out,
           (unsigned)sh4_fpscr(S), (unsigned)caller);
    for (i = 0; i < t->count * 3u; i++) {
        differ += (uint32_t)(bits_of(pos[i]) != bits_of(pos_pr[i]));
    }
    for (i = 0; i < t->count * 4u; i++) {
        differ += (uint32_t)(bits_of(nrm[i]) != bits_of(nrm_pr[i]));
    }
    printf("  output words differing from the PR = 0 run: %u of %u\n", (unsigned)differ,
           (unsigned)(t->count * 7u));
    printf("  outputs against double: worst share of bound %g\n",
           check_reference(t, pos_pr, nrm_pr, 0));
}

/* A new trial with count random records: the record size, the word's place and the bone count
   are random too. */
static void make_trial(trial_t *t, uint32_t count) {
    const uint32_t stride = strides[t_rand() % stride_count];

    sh4_alloc_reset(S);
    t->count = count;
    t->bone_count = 1u + t_rand() % MAX_BONES;
    t->stride = stride;
    t->word_at = WORD_FIRST + 4u * (t_rand() % ((stride - WORD_FIRST) / 4u));
    prepare(t);
}

static void trial(uint32_t count) {
    trial_t t;
    float xm[16];

    make_trial(&t, count);
    run_public(&t, xm);
    check_xmtrx(&t, xm);
    check_guard(t.pos, count * POS_BYTES, count * POS_BYTES + GUARD_BYTES, "out_pos");
    check_guard(t.nrm, count * NRM_BYTES, count * NRM_BYTES + GUARD_BYTES, "out_nrm");
    T_CHECK((t.pos & 7u) == 4u, "out_pos at %08x: expected 4 mod 8", (unsigned)t.pos);
    T_CHECK((t.nrm & 7u) == 0u, "out_nrm at %08x: expected 0 mod 8", (unsigned)t.nrm);
    {
        const float *op = (const float *)host(t.pos, count * POS_BYTES + GUARD_BYTES);
        const float *on = (const float *)host(t.nrm, count * NRM_BYTES + GUARD_BYTES);

        update_worst(&st.worst_share, check_reference(&t, op, on, 1));

        run_c(&t);
        check_guard(t.pos_c, count * POS_BYTES, count * POS_BYTES + GUARD_BYTES, "C out_pos");
        check_guard(t.nrm_c, count * NRM_BYTES, count * NRM_BYTES + GUARD_BYTES, "C out_nrm");
        check_c_form(&t, op, on,
                     (const float *)host(t.pos_c, count * POS_BYTES + GUARD_BYTES),
                     (const float *)host(t.nrm_c, count * NRM_BYTES + GUARD_BYTES));
    }
}

int main(int argc, char **argv) {
    const int open = check_open(argc, argv);
    uint32_t i;

    if (open) {
        return open;
    }
    sh4_seed(S, CHECK_SEED);
    for (i = 0; i < 16u; i++) {
        sentinel[i] = (float)i * 0.5f - 3.0f;
    }
    trial(0u);
    trial(1u);
    trial(2u);
    trial(MAX_N);
    for (i = 0; i < TRIALS; i++) {
        trial(3u + t_rand() % (MAX_N - 2u));
    }
    printf("vertices: %u (one bone %u, blended %u, cut at the solo weight %u)\n",
           (unsigned)st.vertices, (unsigned)st.solo, (unsigned)st.blended, (unsigned)st.cut);
    printf("against double: worst error %g, worst share of its bound %g\n", st.worst_err,
           st.worst_share);
    printf("against the C form on the SH-4: blended components differing in bits %u, worst "
           "difference as a share of twice the bound %g\n", (unsigned)st.blend_bit_diffs,
           st.worst_c_share);
    {
        trial_t t;
        float xm[16];

        make_trial(&t, PR_COUNT);
        run_public(&t, xm);
        run_pr(&t);
    }
    return t_done("seam_check");
}
