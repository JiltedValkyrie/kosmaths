/* KOSMOS Maths tests: ksma_seam.h on the host (SH4ZAM's software back end)

   seam_test.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   What is checked:
   - the position and the normal of every vertex against the exact value worked in double, with
     the same float weight: each component within 2^-20 of the sum of the absolute terms
   - a normal ignores the translation column of the bones (a leak would be far outside the bound)
   - a vertex on one bone: the position bit for bit shz_xmtrx_transform_point3 after
     shz_xmtrx_load_rows_3x4 of its first bone, and the normal bit for bit the three dot products
     of its 3 x 3 rows
   - weights at the cut: q = KSMA_SKIN_SOLO - 1 blends, q = KSMA_SKIN_SOLO and KSMA_SKIN_ONE take
     the first bone alone, q = 0 takes the second bone alone
   - counts 0, 1, 2 and every count up to 200, with random bones, indices and weights
   - guard bytes: nothing is written past the last position or normal, nor before the start
   - alignment: the output and input pointers on 4 mod 8 (allowed) and on multiples of 8
   - count 0 writes nothing and leaves XMTRX as it was; otherwise XMTRX holds the last vertex's
     first bone after the index rule
*/

#include <ksma_seam.h>

#include "ksma_test.h"

#define MAX_N       200
#define NB          40
#define IN_SPARE    64
#define GUARD_BYTE  0x5au
#define BOUND_UNIT  9.5367431640625e-07 /* 2^-20 */
#define TRIALS      2400
#define COUNT_LIMIT MAX_N

typedef union {
    float f;
    uint32_t u;
} seam_bits_t;

static ksma_skin_bone_t bones[NB] __attribute__((aligned(16)));
static uint8_t in_buf[MAX_N * 32 + IN_SPARE] __attribute__((aligned(8)));
static uint8_t pos_buf[MAX_N * 12 + 64] __attribute__((aligned(8)));
static uint8_t nrm_buf[MAX_N * 16 + 64] __attribute__((aligned(8)));
static float nrm_in[MAX_N * 4] __attribute__((aligned(8)));

static uint32_t stat_solo;
static uint32_t stat_blend;
static uint32_t stat_cut;

static uint32_t bits_of(float f) {
    seam_bits_t b;

    b.f = f;
    return b.u;
}

/* An index in range, or now and then anything from bone_count to 255 (read as 0 or a). */
static uint32_t index_of(uint32_t bone_count) {
    const uint32_t past = t_rand() % 8u == 0u;
    const uint32_t r = t_rand();

    return past ? bone_count + r % (256u - bone_count) : r % bone_count;
}

static void random_bones(uint32_t bone_count) {
    uint32_t i;
    int r;

    for (i = 0; i < bone_count; i++) {
        for (r = 0; r < 3; r++) {
            float *row = &bones[i].row[r].x;
            int c;

            for (c = 0; c < 3; c++) {
                row[c] = t_frand(-1.0f, 1.0f);
            }
            row[3] = t_frand(-20.0f, 20.0f);
        }
    }
}

/* The position and normal of one vertex in double, with the float weight w. */
static void reference(const float s[3], const float n[4], uint32_t a, uint32_t b, float w,
                      int blend, double pos[3], double nrm[3], double bound_p[3],
                      double bound_n[3]) {
    int r;

    for (r = 0; r < 3; r++) {
        const float *ra = &bones[a].row[r].x;
        const float *rb = &bones[b].row[r].x;
        double pa = (double)ra[3], pb = (double)rb[3];
        double sa = fabs((double)ra[3]), sb = fabs((double)rb[3]);
        double na = 0.0, nb = 0.0, sna = 0.0, snb = 0.0;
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
            bound_p[r] = ((double)w * sa + (1.0 - (double)w) * sb) * BOUND_UNIT + BOUND_UNIT;
            bound_n[r] = ((double)w * sna + (1.0 - (double)w) * snb) * BOUND_UNIT + BOUND_UNIT;
        } else {
            pos[r] = pa;
            nrm[r] = na;
            bound_p[r] = sa * BOUND_UNIT + BOUND_UNIT;
            bound_n[r] = sna * BOUND_UNIT + BOUND_UNIT;
        }
    }
}

/* Writes a skin word (a, b, q) at the record's word_at. */
static void put_word(uint8_t *rec, uint32_t word_at, uint32_t word) {
    uint32_t *w = (uint32_t *)(void *)(rec + word_at);

    *w = word;
}

static void put_float(uint8_t *rec, uint32_t at, float value) {
    seam_bits_t b;

    b.f = value;
    *(uint32_t *)(void *)(rec + at) = b.u;
}

/* One run: count vertices from random input, or with the weights taken from qs (nq of them,
   cycled). pos_off is 0 or 4: the input and the position output start at that offset. */
static void run_case(uint32_t count, uint32_t in_stride, uint32_t word_at, uint32_t bone_count,
                     const uint32_t *qs, uint32_t nq, uint32_t pos_off) {
    uint8_t *ib = in_buf + pos_off;
    uint8_t *pb = pos_buf + pos_off;
    float *on = (float *)(void *)nrm_buf;
    uint32_t k;
    uint32_t i;
    uint32_t last_a = 0u;
    uint32_t a = 0u;
    uint32_t left = 0u;
    shz_mat4x4_t before;
    shz_mat4x4_t after;

    for (i = 0; i < sizeof pos_buf; i++) {
        pos_buf[i] = GUARD_BYTE;
    }
    for (i = 0; i < sizeof nrm_buf; i++) {
        nrm_buf[i] = GUARD_BYTE;
    }
    for (i = 0; i < 4u * MAX_N; i++) {
        nrm_in[i] = t_frand(-1.0f, 1.0f);
    }
    for (k = 0; k < count; k++) {
        uint8_t *rec = ib + k * in_stride;
        uint32_t b;
        uint32_t q;
        uint32_t word;

        if (!left) {
            a = index_of(bone_count);
            left = 1u + t_rand() % 20u;
        }
        left--;
        put_float(rec, 0, t_frand(-25.0f, 25.0f));
        put_float(rec, 4, t_frand(-25.0f, 25.0f));
        put_float(rec, 8, t_frand(-25.0f, 25.0f));
        b = t_rand() % 10u == 0u ? a : index_of(bone_count);
        if (qs) {
            q = qs[k % nq];
        } else if (t_rand() % 2u) {
            q = t_rand() % KSMA_SKIN_SOLO;
        } else {
            q = t_rand() % (KSMA_SKIN_ONE + 1u);
        }
        word = a | (b << 8) | (q << 16);
        put_word(rec, word_at, word);
        last_a = ksma_skin_a(word, bone_count);
    }
    for (k = 0; k < 16; k++) {
        before.elem[k] = (float)k * 0.5f - 3.0f;
    }
    shz_xmtrx_load_4x4(&before);

    ksma_seam_blend((float *)(void *)pb, on, ib, in_stride, word_at, nrm_in, bones, bone_count,
                    count);

    shz_xmtrx_store_4x4(&after);
    if (!count) {
        T_CHECK(!memcmp(&after, &before, sizeof after), "count 0 changed XMTRX");
    }
    for (k = 0; k < count; k++) {
        const uint8_t *rec = ib + k * in_stride;
        const float *s = (const float *)(const void *)rec;
        const float *n = nrm_in + 4 * k;
        const float *op = (const float *)(const void *)(pb + 12 * k);
        const float *onk = on + 4 * k;
        uint32_t word;
        uint32_t ia;
        uint32_t ib2;
        uint32_t q;
        int blend;
        int cut;
        float w;
        double pos[3];
        double nrm[3];
        double bp[3];
        double bn[3];
        int r;

        word = *(const uint32_t *)(const void *)(rec + word_at);
        ia = ksma_skin_a(word, bone_count);
        ib2 = ksma_skin_b(word, bone_count);
        q = word >> 16;
        blend = q < KSMA_SKIN_SOLO && ib2 != ia;
        cut = q >= KSMA_SKIN_SOLO && ib2 != ia;
        w = (float)q * (1.0f / 32767.0f);
        reference(s, n, ia, blend ? ib2 : ia, w, blend, pos, nrm, bp, bn);
        if (blend) {
            stat_blend++;
        } else {
            stat_solo++;
            stat_cut += (uint32_t)cut;
            {
                shz_vec3_t want_p;
                shz_vec3_t want_n;
                shz_vec3_t dir = shz_vec3_init(n[0], n[1], n[2]);

                shz_xmtrx_load_rows_3x4(&bones[ia].row[0], &bones[ia].row[1],
                                        &bones[ia].row[2]);
                want_p = shz_xmtrx_transform_point3(shz_vec3_init(s[0], s[1], s[2]));
                want_n = ksma_seam_turn_(&bones[ia], dir);
                T_CHECK(!memcmp(op, &want_p, 12), "vertex %u on one bone: position bits",
                        (unsigned)k);
                T_CHECK(!memcmp(onk, &want_n, 12), "vertex %u on one bone: normal bits",
                        (unsigned)k);
            }
        }
        for (r = 0; r < 3; r++) {
            const double dp = fabs((double)op[r] - pos[r]);
            const double dn = fabs((double)onk[r] - nrm[r]);

            T_CHECK(dp <= bp[r], "vertex %u axis %d position: %.9g against %.9g",
                    (unsigned)k, r, (double)op[r], pos[r]);
            T_CHECK(dn <= bn[r], "vertex %u axis %d normal: %.9g against %.9g",
                    (unsigned)k, r, (double)onk[r], nrm[r]);
        }
        T_CHECK(bits_of(onk[3]) == 0u, "vertex %u: normal's fourth float is not 0", (unsigned)k);
        last_a = ia;
    }
    for (i = (uint32_t)(pos_off + 12u * count); i < sizeof pos_buf; i++) {
        T_CHECK(pos_buf[i] == GUARD_BYTE, "position written past vertex %u", (unsigned)count);
    }
    for (i = 0; i < pos_off; i++) {
        T_CHECK(pos_buf[i] == GUARD_BYTE, "position written before the start");
    }
    for (i = (uint32_t)(16u * count); i < sizeof nrm_buf; i++) {
        T_CHECK(nrm_buf[i] == GUARD_BYTE, "normal written past vertex %u", (unsigned)count);
    }
    if (count) {
        int r;

        for (r = 0; r < 3; r++) {
            const float *row = &bones[last_a].row[r].x;

            T_CHECK(after.elem[r] == row[0] && after.elem[4 + r] == row[1]
                        && after.elem[8 + r] == row[2] && after.elem[12 + r] == row[3],
                    "XMTRX row %d is not the last first bone's", r);
        }
    }
}

/* The seam cut and the ends of the weight, one vertex each, at a fixed pair of bones. */
static void check_cut(void) {
    static const uint32_t qs[7] = {
        0u, KSMA_SKIN_SOLO - 1u, KSMA_SKIN_SOLO, KSMA_SKIN_ONE - 1u, KSMA_SKIN_ONE, 16384u, 1u
    };
    uint32_t i;

    random_bones(2u);
    for (i = 0; i < 7u; i++) {
        run_case(1u, 16u, 12u, 2u, &qs[i], 1u, 0u);
        run_case(2u, 16u, 12u, 2u, &qs[i], 1u, 4u);
    }
}

static void check_small(void) {
    uint32_t count;

    for (count = 0; count <= COUNT_LIMIT; count++) {
        const uint32_t bone_count = 1u + count % NB;

        random_bones(bone_count);
        run_case(count, 16u, 12u, bone_count, NULL, 0u, 0u);
        if (count < 3u) {
            run_case(count, 20u, 12u, bone_count, NULL, 0u, 4u);
        }
    }
}

int main(void) {
    static const uint32_t layouts[3][2] = { { 16u, 12u }, { 20u, 16u }, { 32u, 28u } };
    uint32_t trial;

    T_CHECK(KSMA_SKIN_SOLO == 32735u && KSMA_SKIN_ONE == 32767u, "weight cut values");

    for (trial = 0; trial < TRIALS; trial++) {
        const uint32_t bone_count = 1u + t_rand() % NB;
        const uint32_t count = t_rand() % (MAX_N + 1u);
        const uint32_t stride = layouts[trial % 3u][0];
        const uint32_t word_at = layouts[trial % 3u][1];

        random_bones(bone_count);
        run_case(count, stride, word_at, bone_count, NULL, 0u, 0u);
    }
    check_small();
    check_cut();
    printf("seam: %u vertices on one bone (%u at the cut), %u blended\n", (unsigned)stat_solo,
           (unsigned)stat_cut, (unsigned)stat_blend);
    return t_done("seam_test");
}
