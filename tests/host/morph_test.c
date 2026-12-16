/* KOSMOS Maths tests: ksma_morph.h on the host (SH4ZAM's software back end)

   morph_test.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   What is checked:
   - for every listed vertex, the first three floats of its record equal base + w * delta,
     worked in double, within 2^-22 times (|base| + |w delta|), for vertex strides of 12, 16
     and 32 bytes and delta strides of 12 and 16 bytes
   - every count from 0 up to 64 of a 64-vertex mesh, with each stride combination, against
     that reference; the listed vertices are a random set in random order
   - a 2000-vertex mesh morphed with 300 listed vertices (the sparse morph of the move bench)
   - the vertices that are not listed, and the words of a listed record after x, y and z, keep
     their value from before the call; the guard words past the last vertex are untouched; the
     base buffer is not written when out and base are different buffers
   - ksma_morph gives the same bytes as ksma_morph_c, with out and base in two buffers and
     with out == base (in place)
   - every buffer starts 4 bytes past a 32-byte boundary: the weakest alignment the header asks
     for
   - count 0 changes nothing
*/

#include <math.h>

#include <ksma_morph.h>

#include "ksma_test.h"

#define SMALL_V        64u
#define BIG_V          2000u
#define BIG_COUNT      300u
#define REC_BYTES_MAX  32u
#define GUARD_BYTES    64u
#define SENTINEL       0xa5a5a5a5u
#define BOUND_UNITS    2.4e-7
#define POOL_BYTES     (BIG_V * REC_BYTES_MAX + GUARD_BYTES + 16u)
#define POOL_WORDS     (POOL_BYTES / 4u)
#define PAIR_STRIDES   3u
#define DELTA_STRIDES  2u

static uint32_t base_pool[POOL_WORDS] __attribute__((aligned(32)));
static uint32_t base_copy_pool[POOL_WORDS] __attribute__((aligned(32)));
static uint32_t delta_pool[POOL_WORDS] __attribute__((aligned(32)));
static uint32_t out_a_pool[POOL_WORDS] __attribute__((aligned(32)));
static uint32_t out_b_pool[POOL_WORDS] __attribute__((aligned(32)));
static uint32_t idx_pool[BIG_V] __attribute__((aligned(32)));
static uint32_t perm[BIG_V];
static uint8_t listed[BIG_V];
static uint32_t listed_slot[BIG_V];

static unsigned cases;
static unsigned plain_diffs;
static double worst_ratio;

/* The buffer starts 4 bytes into its pool: on a multiple of 4, not of 8. */
static uint8_t *buf(uint32_t *pool) {
    return (uint8_t *)pool + 4;
}

static uint32_t word_at(const uint8_t *p, uint32_t i) {
    const uint32_t *w = (const uint32_t *)(const void *)p;

    return w[i];
}

static float float_at(const uint8_t *p, uint32_t i) {
    const float *f = (const float *)(const void *)p;

    return f[i];
}

static void put_word(uint8_t *p, uint32_t i, uint32_t value) {
    uint32_t *w = (uint32_t *)(void *)p;

    w[i] = value;
}

static void put_float(uint8_t *p, uint32_t i, float value) {
    float *f = (float *)(void *)p;

    f[i] = value;
}

static void fill_random(uint8_t *p, uint32_t words) {
    uint32_t i;

    for (i = 0u; i < words; i++) {
        put_float(p, i, t_frand(-4.0f, 4.0f));
    }
}

static void fill_sentinel(uint8_t *p, uint32_t words) {
    uint32_t i;

    for (i = 0u; i < words; i++) {
        put_word(p, i, SENTINEL);
    }
}

static void copy_words(uint8_t *to, const uint8_t *from, uint32_t words) {
    uint32_t i;

    for (i = 0u; i < words; i++) {
        put_word(to, i, word_at(from, i));
    }
}

static uint32_t all_words(const uint8_t *p, uint32_t words, uint32_t value) {
    uint32_t i;

    for (i = 0u; i < words; i++) {
        if (word_at(p, i) != value) {
            return 0u;
        }
    }
    return 1u;
}

static uint32_t same_words(const uint8_t *a, const uint8_t *b, uint32_t words) {
    uint32_t i;

    for (i = 0u; i < words; i++) {
        if (word_at(a, i) != word_at(b, i)) {
            return 0u;
        }
    }
    return 1u;
}

/* Pick count distinct vertices out of v, in random order, into idx_pool and listed. */
static void pick_listed(uint32_t v, uint32_t count) {
    uint32_t i;

    for (i = 0u; i < v; i++) {
        perm[i] = i;
        listed[i] = 0u;
        listed_slot[i] = 0u;
    }
    for (i = 0u; i < count; i++) {
        const uint32_t j = i + t_rand() % (v - i);
        const uint32_t tmp = perm[i];

        perm[i] = perm[j];
        perm[j] = tmp;
        idx_pool[i] = perm[i];
        listed[perm[i]] = 1u;
        listed_slot[perm[i]] = i;
    }
}

/* Each word of out: a listed vertex's x, y or z against the double reference; every other word
   against orig (the words it held before the call) or, when orig is NULL, the sentinel. */
static void check_result(const uint8_t *out, const uint8_t *orig, const uint8_t *base_now,
                         const uint8_t *delta, uint32_t v, uint32_t vs, uint32_t ds, float w) {
    uint32_t words = v * vs / 4u;
    uint32_t i;

    for (i = 0u; i < words; i++) {
        const uint32_t byte = i * 4u;
        const uint32_t vert = byte / vs;
        const uint32_t off = byte % vs;
        const float got = float_at(out, i);

        if (vert < v && listed[vert] && off < KSMA_MORPH_XYZ_BYTES) {
            const uint32_t slot = listed_slot[vert];
            const uint32_t at = (vert * vs + off) / 4u;
            const double bv = (double)float_at(base_now, at);
            const double dv = (double)float_at(delta, (slot * ds + off) / 4u);
            const double wd = (double)w * dv;
            const double want = bv + wd;
            const double bound = BOUND_UNITS * (fabs(bv) + fabs(wd));
            const double err = fabs((double)got - want);

            T_CHECK(err <= bound, "vertex %u word %u: %g against %g", (unsigned)vert,
                    (unsigned)(off / 4u), (double)got, want);
            if (err > 0.0) {
                plain_diffs++;
            }
            if (bound > 0.0 && err / bound > worst_ratio) {
                worst_ratio = err / bound;
            }
        } else {
            const uint32_t want = orig ? word_at(orig, i) : SENTINEL;

            T_CHECK(word_at(out, i) == want, "word %u changed outside the morph", (unsigned)i);
        }
    }
}

/* One morph into two buffers: out_a with ksma_morph_c, out_b with ksma_morph. */
static void check_separate(uint32_t v, uint32_t count, uint32_t vs, uint32_t ds) {
    const uint32_t words = v * vs / 4u;
    uint8_t *base = buf(base_pool);
    uint8_t *base_copy = buf(base_copy_pool);
    uint8_t *delta = buf(delta_pool);
    uint8_t *out_a = buf(out_a_pool);
    uint8_t *out_b = buf(out_b_pool);
    const float w = t_frand(-2.0f, 2.0f);

    pick_listed(v, count);
    fill_random(base, words + GUARD_BYTES / 4u);
    fill_random(delta, count * ds / 4u + ds / 4u + GUARD_BYTES / 4u);
    copy_words(base_copy, base, words);
    fill_sentinel(out_a, words + GUARD_BYTES / 4u);
    fill_sentinel(out_b, words + GUARD_BYTES / 4u);
    ksma_morph_c(out_a, base, delta, idx_pool, count, w, vs, ds);
    ksma_morph(out_b, base, delta, idx_pool, count, w, vs, ds);
    T_CHECK(same_words(out_a, out_b, words), "ksma_morph and ksma_morph_c differ (v %u, count "
            "%u, strides %u %u)", (unsigned)v, (unsigned)count, (unsigned)vs, (unsigned)ds);
    T_CHECK(all_words(out_a + words * 4u, GUARD_BYTES / 4u, SENTINEL)
            && all_words(out_b + words * 4u, GUARD_BYTES / 4u, SENTINEL),
            "a write went past the last vertex");
    T_CHECK(same_words(base, base_copy, words), "base was written");
    check_result(out_b, NULL, base, delta, v, vs, ds, w);
    cases++;
}

/* The same morph with out == base: the base is first copied into the buffer, morphed in
   place by ksma_morph_c, then copied back and morphed in place by ksma_morph. */
static void check_in_place(uint32_t v, uint32_t count, uint32_t vs, uint32_t ds) {
    const uint32_t words = v * vs / 4u;
    uint8_t *base = buf(base_pool);
    uint8_t *base_copy = buf(base_copy_pool);
    uint8_t *delta = buf(delta_pool);
    uint8_t *out_a = buf(out_a_pool);
    uint8_t *out_b = buf(out_b_pool);
    const float w = t_frand(-2.0f, 2.0f);

    pick_listed(v, count);
    fill_random(base, words);
    fill_random(delta, count * ds / 4u + ds / 4u);
    copy_words(base_copy, base, words);
    copy_words(out_a, base, words);
    copy_words(out_b, base, words);
    ksma_morph_c(out_a, out_a, delta, idx_pool, count, w, vs, ds);
    ksma_morph(out_b, out_b, delta, idx_pool, count, w, vs, ds);
    T_CHECK(same_words(out_a, out_b, words), "in place: ksma_morph and _c differ (v %u, count "
            "%u)", (unsigned)v, (unsigned)count);
    check_result(out_b, base_copy, base_copy, delta, v, vs, ds, w);
    cases++;
}

static void check_small(void) {
    static const uint32_t vs_set[PAIR_STRIDES] = { 12u, 16u, 32u };
    static const uint32_t ds_set[DELTA_STRIDES] = { 12u, 16u };
    uint32_t count;
    unsigned a;
    unsigned b;

    for (count = 0u; count <= SMALL_V; count++) {
        for (a = 0u; a < PAIR_STRIDES; a++) {
            for (b = 0u; b < DELTA_STRIDES; b++) {
                check_separate(SMALL_V, count, vs_set[a], ds_set[b]);
                check_in_place(SMALL_V, count, vs_set[a], ds_set[b]);
            }
        }
    }
}

static void check_big(void) {
    check_separate(BIG_V, BIG_COUNT, 32u, 12u);
    check_in_place(BIG_V, BIG_COUNT, 32u, 12u);
    check_separate(BIG_V, 1u, 12u, 12u);
    check_separate(BIG_V, BIG_V, 32u, 12u);
}

static void check_count_zero(void) {
    uint8_t *out = buf(out_a_pool);
    uint8_t *base = buf(base_pool);
    uint8_t *before = buf(base_copy_pool);

    fill_random(base, 8u * 8u);
    fill_sentinel(out, 8u * 8u);
    copy_words(before, out, 8u * 8u);
    pick_listed(8u, 0u);
    ksma_morph(out, base, base, idx_pool, 0u, 1.5f, 32u, 12u);
    T_CHECK(same_words(out, before, 8u * 8u), "count 0 wrote to out");
}

int main(void) {
    check_small();
    check_big();
    check_count_zero();
    printf("morph: %u cases; %u results differ from the double sum; worst error %.3f of the "
           "bound\n", cases, plain_diffs, worst_ratio);
    return t_done("morph_test");
}
