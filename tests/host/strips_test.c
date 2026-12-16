/* KOSMOS Maths tests: ksma_strips.h on the host (SH4ZAM's software back end)

   strips_test.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   What is checked, on small batches written by hand (a square of vertices in front of the eye):
   - one strip of 3: three vertices, the last with the end-of-strip flag, the screen point, depth,
     u, v and colours in place, one strip and one triangle counted, the budget down by 3
   - a strip of 4: four vertices in one run (the odd triangle is turned round for the facing test,
     so it faces the same way)
   - a triangle facing away ends the run, with or without cull; the reject bits end it the same way
   - a clip bit hands the triangle back (turned round when odd) after the run's end, and the walk
     resumes at the next triangle
   - strips of 0, 1 and 2 indices draw nothing; a count past the list's end stops the walk; the
     budget stops it inside a strip
   - the store-queue form toggles between two 32-byte halves and leaves the same words as the RAM
     form
   - the facing test: a known front face, its mirror, a NaN corner (faces away)
*/

#include <math.h>
#include <ksma_strips.h>

#include "ksma_test.h"

#define NV 8

static float xf[NV * 8];
static uint8_t codes[NV];
static uint32_t argb[NV];
static ksma_strips_vtx_t out[64];

/* vertex k: on a square at depth 4; u = k, v = -k; colour 0xff000000 | k */
static void scene(void) {
    static const float pos[NV][2] = {
        { -1, -1 }, { 1, -1 }, { -1, 1 }, { 1, 1 }, { -1, 3 }, { 1, 3 }, { -1, 5 }, { 1, 5 }
    };
    int k;
    for (k = 0; k < NV; k++) {
        xf[8 * k] = pos[k][0];
        xf[8 * k + 1] = pos[k][1];
        xf[8 * k + 2] = 4.0f;
        xf[8 * k + 3] = (float)k;
        xf[8 * k + 4] = -(float)k;
        argb[k] = 0xff000000u | (uint32_t)k;
        codes[k] = 0;
    }
}

static void init(ksma_strips_t *s, const uint16_t *idx, size_t count, uint32_t budget,
                 uint32_t cull) {
    s->xf = xf;
    s->codes = codes;
    s->argb = argb;
    s->oargb = 0x12345678u;
    s->sx = 100.0f;
    s->sy = 50.0f;
    s->cx = 320.0f;
    s->cy = 240.0f;
    s->zs = 1.0f;
    s->reject_mask = 63u;
    s->clip_mask = 65u;
    s->cull = cull;
    ksma_strips_begin(s, idx, count, budget, 6u);
}

/* walk to RAM until the end, the clipped triangles into clips; returns the vertices written */
static unsigned walk(ksma_strips_t *s, uint32_t clips[][3], unsigned *n_clips) {
    void *d = out;
    unsigned nc = 0;
    while (ksma_strips_capture(s, &d)) {
        if (nc < 8) {
            clips[nc][0] = s->clipped[0];
            clips[nc][1] = s->clipped[1];
            clips[nc][2] = s->clipped[2];
        }
        nc++;
    }
    if (n_clips)
        *n_clips = nc;
    return (unsigned)((ksma_strips_vtx_t *)d - out);
}

static int is(const ksma_strips_vtx_t *o, int k, uint32_t flags) {
    return o->flags == flags && o->u == t_bits((float)k) && o->v == t_bits(-(float)k) &&
           o->argb == (0xff000000u | (uint32_t)k) && o->oargb == 0x12345678u;
}

/* the fan sender to RAM at out: a piece of 4 vertices, 9 floats each */
static ksma_strips_vtx_t *fan(const ksma_strips_t *s, const float *poly, const uint32_t *cols,
                              uint32_t keep) {
    return (ksma_strips_vtx_t *)ksma_strips_fan_send(s, (uintptr_t)out, 0, poly, 9u, 4u, cols,
                                                     keep);
}

int main(void) {
    /* the strip 0 1 2 3 4 5 zigzags up the squares; every triangle of it, odd ones turned round,
       faces the eye */
    static const uint16_t one3[] = { 3, 0, 1, 2 };
    static const uint16_t one4[] = { 4, 0, 1, 2, 3 };
    static const uint16_t back3[] = { 3, 0, 2, 1 };
    static const uint16_t short_ones[] = { 0, 1, 5, 2, 5, 6, 3, 0, 1, 2 };
    static const uint16_t past[] = { 3, 0, 1, 2, 9, 2, 3 };
    static const uint16_t long6[] = { 6, 0, 1, 2, 3, 4, 5 };
    uint32_t clips[8][3];
    unsigned n, nc;
    ksma_strips_t s;

    scene();
    T_CHECK(ksma_strips_front_c(&xf[0], &xf[16], &xf[8]) !=
                ksma_strips_front_c(&xf[0], &xf[8], &xf[16]),
            "a face and its mirror");
    T_CHECK(ksma_strips_front_c(&xf[0], &xf[8], &xf[16]) &&
                ksma_strips_front_c(&xf[16], &xf[8], &xf[24]) &&
                ksma_strips_front_c(&xf[16], &xf[24], &xf[32]),
            "the strip faces the eye");
    {
        const float a[3] = { 0, 0, 1 }, b[3] = { 1, 0, 1 }, c[3] = { 0, 1, 1 };
        const float bad[3] = { NAN, 0, 1 };
        T_CHECK(ksma_strips_front_c(a, b, c) == (0 * 1 + 0 * -1 + 1 * 1 > 0),
                "a known face: a . (b x c) = 1");
        T_CHECK(!ksma_strips_front_c(bad, b, c), "a NaN corner faces away");
    }

    /* one strip of 3 */
    init(&s, one3, 4, 1000, 1);
    n = walk(&s, clips, &nc);
    T_CHECK(n == 3 && nc == 0, "one3: %u vertices, %u clipped", n, nc);
    T_CHECK(is(&out[0], 0, KSMA_STRIPS_VERTEX) && is(&out[1], 1, KSMA_STRIPS_VERTEX) &&
                is(&out[2], 2, KSMA_STRIPS_VERTEX_EOL),
            "one3: the words");
    T_CHECK(fabsf(out[0].x - (320.0f - 100.0f / 4.0f)) < 1e-3f &&
                fabsf(out[0].y - (240.0f + 50.0f / 4.0f)) < 1e-3f &&
                fabsf(out[0].z - 0.25f) < 1e-6f,
            "one3: the screen point (%g %g %g)", out[0].x, out[0].y, out[0].z);
    T_CHECK(s.triangles == 1 && s.strips == 1 && s.budget == 997,
            "one3: counts %u %u budget %u", (unsigned)s.triangles, (unsigned)s.strips,
            (unsigned)s.budget);

    /* a strip of 4: one run */
    init(&s, one4, 5, 1000, 1);
    n = walk(&s, clips, &nc);
    T_CHECK(n == 4 && is(&out[3], 3, KSMA_STRIPS_VERTEX_EOL) && is(&out[2], 2, KSMA_STRIPS_VERTEX),
            "one4: %u vertices", n);
    T_CHECK(s.triangles == 2 && s.strips == 1 && s.budget == 996, "one4: counts");

    /* facing away: nothing with cull, drawn without */
    init(&s, back3, 4, 1000, 1);
    T_CHECK(walk(&s, clips, &nc) == 0, "back3 culled");
    init(&s, back3, 4, 1000, 0);
    T_CHECK(walk(&s, clips, &nc) == 3, "back3 without cull");

    /* a strip of 6 (4 triangles); the third (2 3 4) rejected: its three codes share a bit.
       The fourth (3 4 5) is odd and opens a run, so it goes out alone, turned round: 4 3 5. */
    codes[2] = codes[3] = codes[4] = 2;
    init(&s, long6, 7, 1000, 1);
    n = walk(&s, clips, &nc);
    T_CHECK(n == 7 && is(&out[3], 3, KSMA_STRIPS_VERTEX_EOL) &&
                is(&out[4], 4, KSMA_STRIPS_VERTEX) &&
                is(&out[5], 3, KSMA_STRIPS_VERTEX) && is(&out[6], 5, KSMA_STRIPS_VERTEX_EOL),
            "long6 with a rejected triangle: %u vertices", n);
    T_CHECK(s.triangles == 3 && s.strips == 2, "long6: counts %u %u", (unsigned)s.triangles,
            (unsigned)s.strips);
    codes[2] = codes[3] = codes[4] = 0;

    /* a clip bit on vertex 3: the odd triangle (1 2 3) is handed back as (2 1 3) after the run 0 1
       2 ends */
    codes[3] = 1;
    init(&s, one4, 5, 1000, 1);
    n = walk(&s, clips, &nc);
    T_CHECK(n == 3 && nc == 1 && clips[0][0] == 2 && clips[0][1] == 1 && clips[0][2] == 3 &&
                is(&out[2], 2, KSMA_STRIPS_VERTEX_EOL),
            "clip: %u vertices, %u clipped (%u %u %u)", n, nc, (unsigned)clips[0][0],
            (unsigned)clips[0][1], (unsigned)clips[0][2]);
    codes[3] = 0;

    /* short strips draw nothing; the strip after them draws */
    init(&s, short_ones, 10, 1000, 1);
    T_CHECK(walk(&s, clips, &nc) == 3 && s.strips == 1, "short strips");

    /* a count past the end */
    init(&s, past, 7, 1000, 1);
    T_CHECK(walk(&s, clips, &nc) == 3 && s.next == past + 7 && s.strip_end == past + 7,
            "a count past the end");

    /* the budget: 10 with a reserve of 6: the first triangle spends 3, the second 1, then the walk
       stops and ends the run */
    init(&s, long6, 7, 10, 1);
    n = walk(&s, clips, &nc);
    T_CHECK(n == 4 && s.budget == 6 && is(&out[3], 3, KSMA_STRIPS_VERTEX_EOL),
            "budget: %u vertices, %u left", n, (unsigned)s.budget);
    init(&s, long6, 7, 6, 1);
    T_CHECK(walk(&s, clips, &nc) == 0, "no budget");

    /* the store-queue form: the same words, in the two halves of a 64-byte block in turn */
    {
        static ksma_strips_vtx_t ring[2] __attribute__((aligned(64)));
        uint32_t q;
        init(&s, one4, 5, 1000, 1);
        q = (uint32_t)(uintptr_t)ring;
        if ((uintptr_t)ring == q) {
            T_CHECK(!ksma_strips_send(&s, &q), "send: walked");
            T_CHECK(q == (uint32_t)(uintptr_t)&ring[0] && !memcmp(&ring[0], &out[3], 32) &&
                        !memcmp(&ring[1], &out[2], 32),
                    "send: the last two vertices in the two halves");
        }
    }

    /* the clipper's pieces: the square 0 1 3 2 as a fan of two triangles */
    {
        static const unsigned quad[4] = { 0, 1, 3, 2 };
        static ksma_strips_vtx_t ring[2] __attribute__((aligned(64)));
        float poly[4 * 9];
        uint32_t cols[4];
        ksma_strips_vtx_t *o;
        unsigned k;

        for (k = 0; k < 4u; k++) {
            memcpy(&poly[9 * k], &xf[8 * quad[k]], 8 * sizeof(float));
            poly[9 * k + 8] = 0.0f;
            cols[k] = argb[quad[k]];
        }
        init(&s, one3, 4, 1000, 1);
        o = fan(&s, poly, cols, 3u);
        T_CHECK(o == out + 6 && is(&out[0], 0, KSMA_STRIPS_VERTEX)
                    && is(&out[1], 1, KSMA_STRIPS_VERTEX) && is(&out[2], 3, KSMA_STRIPS_VERTEX_EOL)
                    && is(&out[3], 0, KSMA_STRIPS_VERTEX) && is(&out[4], 3, KSMA_STRIPS_VERTEX)
                    && is(&out[5], 2, KSMA_STRIPS_VERTEX_EOL),
                "fan: two triangles, %d vertices", (int)(o - out));
        T_CHECK(fabsf(out[0].x - (320.0f - 100.0f / 4.0f)) < 1e-3f
                    && fabsf(out[0].y - (240.0f + 50.0f / 4.0f)) < 1e-3f
                    && fabsf(out[0].z - 0.25f) < 1e-6f,
                "fan: the screen point (%g %g %g)", out[0].x, out[0].y, out[0].z);
        o = fan(&s, poly, cols, 2u);
        T_CHECK(o == out + 3 && is(&out[0], 0, KSMA_STRIPS_VERTEX)
                    && is(&out[1], 3, KSMA_STRIPS_VERTEX) && is(&out[2], 2, KSMA_STRIPS_VERTEX_EOL),
                "fan: the first triangle dropped");
        o = fan(&s, poly, cols, 0u);
        T_CHECK(o == out, "fan: nothing kept, nothing sent");
        {
            uint32_t q = (uint32_t)(uintptr_t)ring;
            if ((uintptr_t)ring == q) {
                q = (uint32_t)ksma_strips_fan_send(&s, q, 1, poly, 9u, 4u, cols, 1u);
                T_CHECK(q == (uint32_t)(uintptr_t)&ring[1]
                            && is(&ring[1], 3, KSMA_STRIPS_VERTEX_EOL)
                            && is(&ring[0], 1, KSMA_STRIPS_VERTEX),
                        "fan: the store-queue form alternates halves");
            }
        }
    }
    return t_done("strips_test");
}
