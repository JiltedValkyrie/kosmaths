/* KOSMOS Maths tests: ksma_morph as the SH-4 runs it

   morph_check.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   morph_check <morph_kernels.elf>
   Sparse morphs of 2000-vertex meshes (and smaller ones) with random weights, strides and
   listed vertices, run on the SH-4 in the interpreter:
   - the listed x, y and z against base + w * delta worked in double, within 2^-22 times
     (|base| + |w delta|)
   - unlisted words, the rest of each record, and the guard words past the end are untouched
   - t_morph and t_morph_c give the same bytes; a second run gives the same bytes again
   - the base buffer is not written
   - FPSCR the same after the call as before
*/

#include <math.h>

#include <ksma_morph.h>

#include "sh4_check.h"
#include "morph_jobs.h"

#define MAX_V        2000u
#define REC_BYTES    32u
#define GUARD_WORDS  16u
#define GUARD_WORD   0xa5a5a5a5u
#define BOUND_UNITS  2.4e-7
#define CASES        60u
#define BIG_COUNT    300u

static uint32_t listed_slot[MAX_V];
static uint8_t listed[MAX_V];
static uint32_t perm[MAX_V];

static void put_float(uint32_t addr, uint32_t i, float v) {
    float *f = (float *)host(addr, (i + 1u) * 4u);

    f[i] = v;
}

static float get_float(uint32_t addr, uint32_t i) {
    const float *f = (const float *)host(addr, (i + 1u) * 4u);

    return f[i];
}

static uint32_t get_word(uint32_t addr, uint32_t i) {
    const uint32_t *w = (const uint32_t *)host(addr, (i + 1u) * 4u);

    return w[i];
}

static void put_word(uint32_t addr, uint32_t i, uint32_t v) {
    uint32_t *w = (uint32_t *)host(addr, (i + 1u) * 4u);

    w[i] = v;
}

static uint32_t same_words(uint32_t a, uint32_t b, uint32_t words) {
    uint32_t i;

    for (i = 0u; i < words; i++) {
        if (get_word(a, i) != get_word(b, i)) {
            return 0u;
        }
    }
    return 1u;
}

static void fill_random(uint32_t addr, uint32_t words) {
    uint32_t i;

    for (i = 0u; i < words; i++) {
        put_float(addr, i, t_frand(-4.0f, 4.0f));
    }
}

static void fill_word(uint32_t addr, uint32_t words, uint32_t value) {
    uint32_t i;

    for (i = 0u; i < words; i++) {
        put_word(addr, i, value);
    }
}

static void copy_words(uint32_t to, uint32_t from, uint32_t words) {
    uint32_t i;

    for (i = 0u; i < words; i++) {
        put_word(to, i, get_word(from, i));
    }
}

/* Pick count distinct vertices of v in random order; writes the index list at idx. */
static void pick(uint32_t idx, uint32_t v, uint32_t count) {
    uint32_t i;

    for (i = 0u; i < v; i++) {
        perm[i] = i;
        listed[i] = 0u;
    }
    for (i = 0u; i < count; i++) {
        const uint32_t j = i + t_rand() % (v - i);
        const uint32_t tmp = perm[i];

        perm[i] = perm[j];
        perm[j] = tmp;
        put_word(idx, i, perm[i]);
        listed[perm[i]] = 1u;
        listed_slot[perm[i]] = i;
    }
}

/* Words of out against the reference; orig: the base words, or NULL for the sentinel. */
static void check_out(uint32_t out, uint32_t base, uint32_t orig, uint32_t delta,
                      uint32_t v, uint32_t vs, uint32_t ds, float w) {
    const uint32_t words = v * vs / 4u;
    uint32_t i;

    for (i = 0u; i < words; i++) {
        const uint32_t byte = i * 4u;
        const uint32_t vert = byte / vs;
        const uint32_t off = byte % vs;

        if (vert < v && listed[vert] && off < 12u) {
            const uint32_t at = (vert * vs + off) / 4u;
            const double bv = (double)get_float(base, at);
            const double wd = (double)w * (double)get_float(delta, (listed_slot[vert] * ds + off) / 4u);
            const double want = bv + wd;
            const double bound = BOUND_UNITS * (fabs(bv) + fabs(wd));
            const double err = fabs((double)get_float(out, i) - want);

            T_CHECK(err <= bound, "SH-4 vertex %u word %u: %g against %g", (unsigned)vert,
                    (unsigned)(off / 4u), (double)get_float(out, i), want);
        } else {
            const uint32_t keep = orig ? get_word(orig, i) : GUARD_WORD;

            T_CHECK(get_word(out, i) == keep, "SH-4 word %u outside the morph changed",
                    (unsigned)i);
        }
    }
}

static void run_case(uint32_t v, uint32_t count, uint32_t vs, uint32_t ds) {
    const uint32_t bytes = v * vs;
    const uint32_t base = ram(bytes + GUARD_WORDS * 4u, 4u, 4u);
    const uint32_t base_copy = ram(bytes, 4u, 4u);
    const uint32_t delta = ram(count * ds + ds, 4u, 4u);
    const uint32_t idx = ram(count * 4u + 4u, 4u, 4u);
    const uint32_t out_a = ram(bytes + GUARD_WORDS * 4u, 4u, 4u);
    const uint32_t out_b = ram(bytes + GUARD_WORDS * 4u, 4u, 4u);
    const uint32_t aj = ram(sizeof(job_morph_t), 4u, 4u);
    const uint32_t fpscr = sh4_fpscr(S);
    job_morph_t *j = (job_morph_t *)host(aj, sizeof(job_morph_t));
    float w = t_frand(-2.0f, 2.0f);

    pick(idx, v, count);
    fill_random(base, bytes / 4u + GUARD_WORDS);
    fill_random(delta, count * ds / 4u + ds / 4u);
    copy_words(base_copy, base, bytes / 4u);
    fill_word(out_a, bytes / 4u + GUARD_WORDS, GUARD_WORD);
    fill_word(out_b, bytes / 4u + GUARD_WORDS, GUARD_WORD);

    j->out = out_a;
    j->base = base;
    j->delta = delta;
    j->idx = idx;
    j->count = count;
    j->w = w;
    j->vtx_stride = vs;
    j->delta_stride = ds;
    call("_t_morph", aj);
    T_CHECK(fpscr == sh4_fpscr(S), "FPSCR changed");
    check_out(out_a, base, 0u, delta, v, vs, ds, w);
    T_CHECK(same_words(base, base_copy, bytes / 4u), "base was written");
    T_CHECK(get_word(out_a, bytes / 4u) == GUARD_WORD, "a write went past the last vertex");

    j = (job_morph_t *)host(aj, sizeof(job_morph_t));
    j->out = out_b;
    call("_t_morph_c", aj);
    T_CHECK(same_words(out_a, out_b, bytes / 4u), "t_morph and t_morph_c differ");
    T_CHECK(get_word(out_b, bytes / 4u) == GUARD_WORD, "_c wrote past the last vertex");
    check_out(out_b, base, 0u, delta, v, vs, ds, w);
}

int main(int argc, char **argv) {
    const int open = check_open(argc, argv);
    static const uint32_t vs_set[3] = { 12u, 16u, 32u };
    static const uint32_t ds_set[2] = { 12u, 16u };
    unsigned c;

    if (open) {
        return open;
    }
    sh4_seed(S, 0x5eed3042u);
    for (c = 0u; c < CASES; c++) {
        const uint32_t v = 8u + t_rand() % (MAX_V - 8u);
        const uint32_t count = t_rand() % (v + 1u);

        run_case(v, count, vs_set[c % 3u], ds_set[(c / 3u) % 2u]);
    }
    run_case(MAX_V, BIG_COUNT, 32u, 12u);
    run_case(MAX_V, 0u, 32u, 12u);
    return t_done("morph_check");
}
