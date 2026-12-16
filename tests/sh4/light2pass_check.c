/* KOSMOS Maths tests: ksma_light2_pass as the SH-4 runs it

   light2pass_check.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   light2pass_check <light2pass_kernels.elf>
   Counts 0 to 64 of normals (unit, zero and facing away from both lights), with the word step
   4 and 32 bytes, under random lights, run three ways in the interpreter:
   - t_pass: the SH-4 loop. Each colour word is within one byte step of the C pass (t_pass_c,
     also run on the SH-4), channel by channel, and alpha is exact.
   - t_pass_pr: the same loop entered with FPSCR.PR = 1. Its colour words are checked the same
     way, its FPSCR after the call is the one it was entered with, and the caller's FPSCR is
     given back.
   - t_pass_c: the C pass, checked for its guard words only.
   In each run the words the pass does not own (the gaps between colour words and the guard
   words after the last one) must keep their guard value.
*/

#include <ksma_light2_pass.h>

#include "sh4_check.h"
#include "light2pass_jobs.h"

#define MAX_COUNT      64u
#define STRIDE_SHORT   4u
#define STRIDE_MESH    32u
#define GUARD_WORDS    2u
#define GUARD_WORD     0xa5a5a5a5u
#define LIGHTS         12u
#define BYTE_STEP      1u
#define FACE_TRIES     64u
#define PR1_FPSCR      0x00080000u
#define DST_WORDS      (MAX_COUNT * STRIDE_MESH / 4u + GUARD_WORDS + 1u)
#define DST_BYTES      (DST_WORDS * 4u)
#define NORMAL_BYTES   (MAX_COUNT * 16u)

enum { DST_SH4, DST_C, DST_PR, DST_COUNT };

static float normals[MAX_COUNT][4] __attribute__((aligned(8)));
static ksma_mesh_light2_t light __attribute__((aligned(8)));
static uint32_t job_addr;
static uint32_t dst_addr[DST_COUNT];
static uint32_t normals_addr;
static uint32_t light_addr;
static unsigned worst;
static unsigned away_count;

static shz_vec3_t random_dir(void) {
    double len;
    float d[3];

    do {
        d[0] = t_frand(-1.0f, 1.0f);
        d[1] = t_frand(-1.0f, 1.0f);
        d[2] = t_frand(-1.0f, 1.0f);
        len = sqrt((double)d[0] * d[0] + (double)d[1] * d[1] + (double)d[2] * d[2]);
    } while (len < 0.1);
    return shz_vec3_init((float)(d[0] / len), (float)(d[1] / len), (float)(d[2] / len));
}

static void random_light(float most) {
    float amb[3];
    float c0[3];
    float c1[3];
    unsigned k;

    for (k = 0; k < 3u; k++) {
        amb[k] = t_frand(0.0f, most);
        c0[k] = t_frand(0.0f, most);
        c1[k] = t_frand(0.0f, most);
    }
    ksma_mesh_light2_make(&light, random_dir(), random_dir(), 1.0f, amb, c0, c1, 0xff000000u);
}

static void unit_normal(float n[4]) {
    const shz_vec3_t d = random_dir();

    n[0] = d.x;
    n[1] = d.y;
    n[2] = d.z;
    n[3] = 0.0f;
}

static void zero_normal(float n[4]) {
    n[0] = 0.0f;
    n[1] = 0.0f;
    n[2] = 0.0f;
    n[3] = 0.0f;
}

/* A unit normal with both dot products <= 0, or a zero normal when none turns up. */
static void away_normal(float n[4]) {
    unsigned t;

    for (t = 0; t < FACE_TRIES; t++) {
        double d0;
        double d1;

        unit_normal(n);
        d0 = (double)n[0] * light.l0.x + (double)n[1] * light.l0.y + (double)n[2] * light.l0.z;
        d1 = (double)n[0] * light.l1.x + (double)n[1] * light.l1.y + (double)n[2] * light.l1.z;
        if (d0 <= 0.0 && d1 <= 0.0) {
            return;
        }
    }
    zero_normal(n);
}

/* The normals of one light: zero, facing away and unit normals in turn. */
static void make_normals(void) {
    unsigned j;

    for (j = 0; j < MAX_COUNT; j++) {
        if (j % 7u == 3u) {
            zero_normal(normals[j]);
        } else if (j % 5u == 1u) {
            away_normal(normals[j]);
        } else {
            unit_normal(normals[j]);
        }
    }
}

static void put_normals(void) {
    float (*h)[4] = (float (*)[4])host(normals_addr, NORMAL_BYTES);
    unsigned j;
    unsigned k;

    for (j = 0; j < MAX_COUNT; j++) {
        for (k = 0; k < 4u; k++) {
            h[j][k] = normals[j][k];
        }
    }
}

static void put_light(void) {
    const uint32_t *s = (const uint32_t *)(const void *)&light;
    uint32_t *d = (uint32_t *)host(light_addr, sizeof light);
    unsigned k;

    for (k = 0; k < sizeof light / 4u; k++) {
        d[k] = s[k];
    }
}

static uint32_t words_used(uint32_t count, uint32_t stride) {
    return (count * stride) / 4u + GUARD_WORDS + 1u;
}

static void fill_dst(uint32_t at) {
    uint32_t *w = (uint32_t *)host(at, DST_BYTES);
    uint32_t k;

    for (k = 0; k < DST_WORDS; k++) {
        w[k] = GUARD_WORD;
    }
}

static uint32_t word_at(uint32_t at, uint32_t k, uint32_t stride) {
    return *(const uint32_t *)host(at + k * stride, 4u);
}

/* Every word the pass does not own must still hold the guard value. */
static void check_guard(uint32_t at, uint32_t count, uint32_t stride, const char *what) {
    const uint32_t *w = (const uint32_t *)host(at, DST_BYTES);
    const uint32_t total = words_used(count, stride);
    uint32_t k;

    for (k = 0; k < total; k++) {
        const uint32_t byte = k * 4u;

        if (byte % stride == 0u && byte < count * stride) {
            continue;
        }
        T_CHECK(w[k] == GUARD_WORD, "%s, count %u, stride %u: word %u written", what,
                (unsigned)count, (unsigned)stride, (unsigned)k);
    }
}

/* Each colour word of the SH-4 result against the C result: the three channels within one
   byte step, alpha exact. Returns the worst channel difference. */
static unsigned check_colours(uint32_t at, uint32_t count, uint32_t stride, const char *what) {
    unsigned w_worst = 0u;
    uint32_t k;

    for (k = 0; k < count; k++) {
        const uint32_t got = word_at(at, k, stride);
        const uint32_t want = word_at(dst_addr[DST_C], k, stride);
        unsigned c;

        T_CHECK((got & KSMA_MESH_LIT2_ALPHA_MASK) == (want & KSMA_MESH_LIT2_ALPHA_MASK),
                "%s, normal %u: alpha %08x, the C form %08x", what, (unsigned)k,
                (unsigned)got, (unsigned)want);
        for (c = 0; c < 3u; c++) {
            const unsigned shift = KSMA_MESH_LIT2_RED - KSMA_MESH_LIT2_GREEN * c;
            const uint32_t g = (got >> shift) & 0xffu;
            const uint32_t w = (want >> shift) & 0xffu;
            const unsigned diff = g > w ? g - w : w - g;

            w_worst = diff > w_worst ? diff : w_worst;
            T_CHECK(diff <= BYTE_STEP, "%s, normal %u, channel %u: %u, the C form %u", what,
                    (unsigned)k, c, (unsigned)g, (unsigned)w);
        }
    }
    return w_worst;
}

static void set_job(uint32_t dst, uint32_t count, uint32_t stride) {
    job_light2pass_t *j = (job_light2pass_t *)host(job_addr, sizeof *j);

    j->dst = dst;
    j->stride = stride;
    j->count = count;
    j->normals = normals_addr;
    j->light = light_addr;
    j->fpscr_in = PR1_FPSCR;
    j->fpscr_out = 0u;
}

static void run_case(uint32_t count, uint32_t stride) {
    const job_light2pass_t *j;
    unsigned c;
    unsigned k;

    for (k = 0; k < DST_COUNT; k++) {
        fill_dst(dst_addr[k]);
    }
    set_job(dst_addr[DST_SH4], count, stride);
    call("_t_pass", job_addr);
    set_job(dst_addr[DST_C], count, stride);
    call("_t_pass_c", job_addr);
    set_job(dst_addr[DST_PR], count, stride);
    call("_t_pass_pr", job_addr);

    j = (const job_light2pass_t *)host(job_addr, sizeof *j);
    T_CHECK(j->fpscr_out == PR1_FPSCR, "count %u, stride %u: FPSCR %08x after, the entry %08x",
            (unsigned)count, (unsigned)stride, (unsigned)j->fpscr_out, (unsigned)PR1_FPSCR);

    c = check_colours(dst_addr[DST_SH4], count, stride, "SH-4 loop");
    worst = c > worst ? c : worst;
    c = check_colours(dst_addr[DST_PR], count, stride, "SH-4 loop with PR = 1");
    worst = c > worst ? c : worst;
    check_guard(dst_addr[DST_SH4], count, stride, "SH-4 loop");
    check_guard(dst_addr[DST_C], count, stride, "C pass");
    check_guard(dst_addr[DST_PR], count, stride, "SH-4 loop with PR = 1");
}

static void count_away(void) {
    unsigned j;

    for (j = 0; j < MAX_COUNT; j++) {
        const double d0 = (double)normals[j][0] * light.l0.x
                          + (double)normals[j][1] * light.l0.y
                          + (double)normals[j][2] * light.l0.z;
        const double d1 = (double)normals[j][0] * light.l1.x
                          + (double)normals[j][1] * light.l1.y
                          + (double)normals[j][2] * light.l1.z;

        away_count += d0 <= 0.0 && d1 <= 0.0;
    }
}

static void alloc_all(void) {
    uint32_t k;

    job_addr = ram(sizeof(job_light2pass_t), 4u, 0);
    for (k = 0; k < DST_COUNT; k++) {
        dst_addr[k] = ram(DST_BYTES, 4u, 0);
    }
    normals_addr = ram(NORMAL_BYTES, 8u, 0);
    light_addr = ram(sizeof light, 8u, 0);
}

int main(int argc, char **argv) {
    const int open = check_open(argc, argv);
    unsigned l;
    unsigned count;

    if (open) {
        return open;
    }
    sh4_seed(S, 0x5eed1173u);
    alloc_all();
    for (l = 0; l < LIGHTS; l++) {
        random_light(l % 4u == 0u ? 1.5f : 0.5f);
        put_light();
        make_normals();
        put_normals();
        count_away();
        for (count = 0; count <= MAX_COUNT; count++) {
            run_case(count, STRIDE_SHORT);
            run_case(count, STRIDE_MESH);
        }
    }
    printf("light2pass: %u lights, counts 0 .. %u, strides %u and %u; worst channel difference "
           "%u; %u normals facing away from both lights\n", LIGHTS, MAX_COUNT, STRIDE_SHORT,
           STRIDE_MESH, worst, away_count);
    return t_done("light2pass_check");
}
