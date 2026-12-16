/* KOSMOS Maths tests: ksma_light2_pass.h on the host (SH4ZAM's software back end)

   light2pass_test.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   What is checked:
   - ksma_light2_pass_c over every count from 0 to 64, with the word step 4 and 32 bytes:
     each colour word is within one byte step of the formula worked in double, alpha exact,
     and the words the pass does not own (the gaps between the colour words and the two words
     after the last one) keep their guard value
   - random unit normals, a normal facing away from both lights (the ambient bytes exactly),
     and zero normals (the ambient bytes exactly)
   The host test runs the C pass only; the SH-4 loop is run by light2pass_check.c.
*/

#include <ksma_light2_pass.h>

#include "ksma_test.h"

#define MAX_COUNT      64u
#define STRIDE_SHORT   4u
#define STRIDE_MESH    32u
#define GUARD_WORDS    2u
#define GUARD_WORD     0xa5a5a5a5u
#define LIGHTS         24u
#define BYTE_STEP      1u
#define FACE_TRIES     64u
#define WORDS_MAX      (MAX_COUNT * STRIDE_MESH / 4u + GUARD_WORDS + 1u)

static float normals[MAX_COUNT][4] __attribute__((aligned(8)));
static ksma_mesh_light2_t light __attribute__((aligned(8)));
static uint32_t buf[WORDS_MAX] __attribute__((aligned(8)));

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

static uint32_t byte_reference(double amb, double c0, double c1, double d0, double d1) {
    double c = amb + c0 * d0 + c1 * d1;

    c = c > 1.0 ? 1.0 : c;
    return (uint32_t)(c * 255.0);
}

/* The colour word of normal n, worked in double; returns the worst channel difference. */
static unsigned check_word(uint32_t got, const float n[4], unsigned *away) {
    double d0 = (double)n[0] * light.l0.x + (double)n[1] * light.l0.y + (double)n[2] * light.l0.z;
    double d1 = (double)n[0] * light.l1.x + (double)n[1] * light.l1.y + (double)n[2] * light.l1.z;
    unsigned worst = 0u;
    unsigned k;

    d0 = d0 > 0.0 ? d0 : 0.0;
    d1 = d1 > 0.0 ? d1 : 0.0;
    *away += d0 == 0.0 && d1 == 0.0;
    T_CHECK((got & KSMA_MESH_LIT2_ALPHA_MASK) == light.alpha, "alpha %08x, want %08x",
            (unsigned)got, (unsigned)light.alpha);
    for (k = 0; k < 3u; k++) {
        const unsigned shift = KSMA_MESH_LIT2_RED - KSMA_MESH_LIT2_GREEN * k;
        const uint32_t g = (got >> shift) & 0xffu;
        const uint32_t w = byte_reference(light.amb[k], light.c0[k], light.c1[k], d0, d1);
        const unsigned diff = g > w ? g - w : w - g;

        worst = diff > worst ? diff : worst;
        T_CHECK(diff <= BYTE_STEP, "channel %u: %u against %u", k, (unsigned)g, (unsigned)w);
        if (d0 == 0.0 && d1 == 0.0) {
            const uint32_t want = byte_reference(light.amb[k], 0.0, 0.0, 0.0, 0.0);

            T_CHECK(g == want, "facing away, channel %u: %u want %u", k, (unsigned)g,
                    (unsigned)want);
        }
    }
    return worst;
}

static uint32_t words_used(uint32_t count, uint32_t stride) {
    return (count * stride) / 4u + GUARD_WORDS + 1u;
}

/* The buffer holds count colour words stride bytes apart, then GUARD_WORDS guard words past
   the last one. Every word that is not a colour word must still hold GUARD_WORD. */
static int guard_intact(uint32_t count, uint32_t stride) {
    const uint32_t total = words_used(count, stride);
    uint32_t w;

    for (w = 0; w < total; w++) {
        const uint32_t byte = w * 4u;

        if (byte % stride == 0u && byte < count * stride) {
            continue;
        }
        if (buf[w] != GUARD_WORD) {
            return 0;
        }
    }
    return 1;
}

static void fill_buf(uint32_t count, uint32_t stride) {
    const uint32_t total = words_used(count, stride);
    uint32_t w;

    for (w = 0; w < total; w++) {
        buf[w] = GUARD_WORD;
    }
}

static uint32_t word_at(uint32_t k, uint32_t stride) {
    return *(const uint32_t *)(const void *)((const uint8_t *)buf + k * stride);
}

static void check_stride(uint32_t count, uint32_t stride, unsigned *worst, unsigned *away) {
    unsigned k;

    fill_buf(count, stride);
    ksma_light2_pass((uint32_t *)buf, stride, normals, &light, count);
    for (k = 0; k < count; k++) {
        const unsigned w = check_word(word_at(k, stride), normals[k], away);

        *worst = w > *worst ? w : *worst;
    }
    T_CHECK(guard_intact(count, stride), "count %u, stride %u: a word outside the colours was "
            "written", (unsigned)count, (unsigned)stride);
}

static void check_pass(void) {
    unsigned count;
    unsigned l;
    unsigned worst = 0u;
    unsigned away = 0u;
    unsigned cases = 0u;

    for (l = 0; l < LIGHTS; l++) {
        random_light(l % 4u == 0u ? 1.5f : 0.5f);
        for (count = 0; count <= MAX_COUNT; count++) {
            unsigned j;

            for (j = 0; j < count; j++) {
                if (j % 7u == 3u) {
                    zero_normal(normals[j]);
                } else if (j % 5u == 1u) {
                    away_normal(normals[j]);
                } else {
                    unit_normal(normals[j]);
                }
            }
            check_stride(count, STRIDE_SHORT, &worst, &away);
            check_stride(count, STRIDE_MESH, &worst, &away);
            cases += 2u;
        }
    }
    printf("pass: %u cases over counts 0 .. %u, strides %u and %u, worst channel difference %u, "
           "%u normals facing away from both lights\n", cases, MAX_COUNT, STRIDE_SHORT,
           STRIDE_MESH, worst, away);
}

static void check_zero(void) {
    const float amb[3] = { 0.25f, 0.5f, 1.5f };
    const float c[3] = { 0.5f, 0.5f, 0.5f };
    const shz_vec3_t none = shz_vec3_init(0.0f, 0.0f, 0.0f);
    const uint32_t want = 0xff000000u | 63u << KSMA_MESH_LIT2_RED | 127u << KSMA_MESH_LIT2_GREEN
                          | 255u;
    unsigned k;

    ksma_mesh_light2_make(&light, random_dir(), random_dir(), 1.0f, amb, c, c, 0xff000000u);
    for (k = 0; k < 4u; k++) {
        zero_normal(normals[k]);
    }
    fill_buf(4u, STRIDE_MESH);
    ksma_light2_pass((uint32_t *)buf, STRIDE_MESH, normals, &light, 4u);
    for (k = 0; k < 4u; k++) {
        T_CHECK(word_at(k, STRIDE_MESH) == want, "zero normal %u: %08x want %08x", k,
                (unsigned)word_at(k, STRIDE_MESH), (unsigned)want);
    }
    T_CHECK(guard_intact(4u, STRIDE_MESH), "zero normals: a guard word was written");

    ksma_mesh_light2_make(&light, none, none, 1.0f, amb, c, c, 0xff000000u);
    unit_normal(normals[0]);
    fill_buf(1u, STRIDE_SHORT);
    ksma_light2_pass((uint32_t *)buf, STRIDE_SHORT, normals, &light, 1u);
    T_CHECK(word_at(0u, STRIDE_SHORT) == want, "zero-length lights: %08x want %08x",
            (unsigned)word_at(0u, STRIDE_SHORT), (unsigned)want);
    T_CHECK(guard_intact(1u, STRIDE_SHORT), "zero-length lights: a guard word was written");
}

int main(void) {
    check_pass();
    check_zero();
    return t_done("light2pass_test");
}
