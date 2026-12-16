/* KOSMOS Maths tests: worked answers for the near-plane clip of ksma_strips.h

   near_clip_cases.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   One set of cases, run three ways: on the host (host/near_clip_test.c), on the SH-4 in the
   interpreter (sh4/near_clip_kernels.c) and on a console (a test program that reports through
   the client's own channel). The file that includes this one defines NC_CHECK(cond, what) to
   count and report a check.

   Every answer is worked out by hand. The projection is sx 100, sy 50, cx 320, cy 240, zs 1,
   and the near plane is z = 1, so a cut point projects to x = 320 + 100 x, y = 240 - 50 y.
   - one corner behind: two triangles, 6 vertices returned
   - two corners behind: one triangle, 3 vertices returned
   - no corner behind: the triangle as it is, 3; all behind: nothing, 0
   - each cut point on z = near_z, with x, y, u, v and the colour blended halfway
   - each triangle sent keeps the winding of the triangle it came from
   - two triangles that share an edge, in opposite order, get the same cut point bit for bit
   - the store-queue form leaves the same words as the RAM form
   - the budget guard: a triangle is sent only while the vertices left are above the reserve,
     the count returned is what was written, and no call writes more than the budget
   - the error bound of the header, on 256 edges from a fixed sequence
*/

#ifndef NEAR_CLIP_CASES_H
#define NEAR_CLIP_CASES_H

#include <string.h>
#include <ksma_fill.h>
#include <ksma_strips.h>

#define NC_NEAR_Z  1.0f
#define NC_TOL     1e-4f
#define NC_OARGB   0x12345678u
#define NC_RESERVE 2u
#define NC_BUDGET  1000u        /* a budget that never limits a call */
#define NC_OUT     16u          /* vertices in the RAM destination */
#define NC_EDGES   256u         /* edges in the error-bound sweep */

/* The header's error bound: 2^-20 |out - in| + 2^-23 |value|. */
#define NC_BOUND_EDGE  9.5367431640625e-07
#define NC_BOUND_VALUE 1.1920928955078125e-07

static float nc_xf[8 * 8] __attribute__((aligned(32)));
static uint32_t nc_argb[8];
static ksma_strips_vtx_t nc_out[NC_OUT] __attribute__((aligned(32)));
static uint32_t nc_seed = 0x2468aceu;

typedef union {
    uint32_t w;
    float f;
} nc_word_t;

static void nc_put(unsigned k, float x, float y, float z, float u, float v, uint32_t col) {
    nc_xf[8 * k] = x;
    nc_xf[8 * k + 1] = y;
    nc_xf[8 * k + 2] = z;
    nc_xf[8 * k + 3] = u;
    nc_xf[8 * k + 4] = v;
    nc_argb[k] = col;
}

static void nc_init(ksma_strips_t *s, uint32_t a, uint32_t b, uint32_t c) {
    ksma_zero_bytes(s, sizeof(*s));
    s->xf = nc_xf;
    s->argb = nc_argb;
    s->oargb = NC_OARGB;
    s->sx = 100.0f;
    s->sy = 50.0f;
    s->cx = 320.0f;
    s->cy = 240.0f;
    s->zs = 1.0f;
    s->clipped[0] = a;
    s->clipped[1] = b;
    s->clipped[2] = c;
    s->budget = NC_BUDGET;
    s->reserve = NC_RESERVE;
}

static uint32_t nc_clip(const ksma_strips_t *s) {
    uintptr_t a = (uintptr_t)nc_out;

    ksma_zero_bytes(nc_out, sizeof(nc_out));
    return ksma_strips_near_clip(s, &a, 0, NC_NEAR_Z);
}

static float nc_word_float(uint32_t w) {
    nc_word_t c;

    c.w = w;
    return c.f;
}

static int nc_close(float a, float b) {
    const float d = a - b;

    return d <= NC_TOL && d >= -NC_TOL;
}

static double nc_absd(double x) {
    return x < 0.0 ? -x : x;
}

/* A float in [lo, hi) from a fixed sequence, the same on every back end. */
static float nc_rand(float lo, float hi) {
    nc_seed = nc_seed * 1664525u + 1013904223u;
    return lo + (hi - lo) * (float)(nc_seed >> 8) * (1.0f / 16777216.0f);
}

/* twice the signed screen area of three sent vertices */
static float nc_area(const ksma_strips_vtx_t *v) {
    const float ax = v[1].x - v[0].x;
    const float ay = v[1].y - v[0].y;
    const float bx = v[2].x - v[0].x;
    const float by = v[2].y - v[0].y;

    return ax * by - bx * ay;
}

/* each 8-bit channel within 1 of the answer */
static int nc_colour_close(uint32_t a, uint32_t b) {
    unsigned sh;

    for (sh = 0u; sh < 32u; sh += 8u) {
        const int d = (int)((a >> sh) & 0xffu) - (int)((b >> sh) & 0xffu);

        if (d < -1 || d > 1)
            return 0;
    }
    return 1;
}

/* the vertices written to nc_out: the ones with a vertex flag, counted from the start */
static uint32_t nc_written(void) {
    uint32_t k = 0u;

    while (k < NC_OUT && nc_out[k].flags != 0u)
        k++;
    return k;
}

static void nc_vertex(const ksma_strips_vtx_t *v, float sx, float sy, float sz, float u,
                      float vv, uint32_t col, const char *what) {
    NC_CHECK(nc_close(v->x, sx) && nc_close(v->y, sy) && nc_close(v->z, sz), what);
    NC_CHECK(nc_close(nc_word_float(v->u), u) && nc_close(nc_word_float(v->v), vv), what);
    NC_CHECK(nc_colour_close(v->argb, col), what);
    NC_CHECK(v->oargb == NC_OARGB, what);
}

static void nc_flags(int tris, const char *what) {
    int k;

    for (k = 0; k < 3 * tris; k++) {
        const uint32_t want = (k % 3 == 2) ? KSMA_STRIPS_VERTEX_EOL : KSMA_STRIPS_VERTEX;

        NC_CHECK(nc_out[k].flags == want, what);
    }
    NC_CHECK(nc_out[3 * tris].flags == 0u, what);
}

/* a and b in front at z 3, c behind at z -1 */
static void nc_put_one_behind(void) {
    nc_put(0, -1.0f, -1.0f, 3.0f, 0.0f, 0.0f, 0xff000000u);
    nc_put(1, 1.0f, -1.0f, 3.0f, 1.0f, 0.0f, 0xff0000ffu);
    nc_put(2, 0.0f, 1.0f, -1.0f, 0.0f, 1.0f, 0xff00ff00u);
}

/* a in front at z 3, b and c behind at z -1 */
static void nc_put_two_behind(void) {
    nc_put(0, 0.0f, -1.0f, 3.0f, 0.0f, 0.0f, 0xffff0000u);
    nc_put(1, 1.0f, 1.0f, -1.0f, 1.0f, 1.0f, 0xff0000ffu);
    nc_put(2, -1.0f, 1.0f, -1.0f, 0.0f, 1.0f, 0xff00ff00u);
}

/* each cut halfway along its edge */
static void nc_one_behind(void) {
    const float third = 1.0f / 3.0f;
    ksma_strips_t s;
    float ref;
    int k;

    nc_put_one_behind();
    nc_put(3, 0.0f, 1.0f, 3.0f, 0.0f, 1.0f, 0xff00ff00u);
    nc_init(&s, 0, 1, 2);
    NC_CHECK(nc_clip(&s) == 6u, "one corner behind: vertex count");
    nc_flags(2, "one corner behind: flags");
    nc_vertex(&nc_out[0], 320.0f - 100.0f * third, 240.0f + 50.0f * third, third,
              0.0f, 0.0f, 0xff000000u, "one corner behind: corner a");
    nc_vertex(&nc_out[1], 320.0f + 100.0f * third, 240.0f + 50.0f * third, third,
              1.0f, 0.0f, 0xff0000ffu, "one corner behind: corner b");
    nc_vertex(&nc_out[2], 370.0f, 240.0f, 1.0f, 0.5f, 0.5f, 0xff008080u,
              "one corner behind: cut b-c");
    nc_vertex(&nc_out[3], nc_out[0].x, nc_out[0].y, nc_out[0].z, 0.0f, 0.0f, 0xff000000u,
              "one corner behind: corner a, second triangle");
    nc_vertex(&nc_out[4], 370.0f, 240.0f, 1.0f, 0.5f, 0.5f, 0xff008080u,
              "one corner behind: cut b-c, second triangle");
    nc_vertex(&nc_out[5], 270.0f, 240.0f, 1.0f, 0.0f, 0.5f, 0xff008000u,
              "one corner behind: cut c-a");

    /* the winding of a, b and a corner in front where c was */
    nc_init(&s, 0, 1, 3);
    (void)nc_clip(&s);
    ref = nc_area(nc_out);
    nc_init(&s, 0, 1, 2);
    (void)nc_clip(&s);
    for (k = 0; k < 2; k++)
        NC_CHECK(ref * nc_area(&nc_out[3 * k]) > 0.0f, "one corner behind: winding");
}

static void nc_two_behind(void) {
    ksma_strips_t s;
    float ref;

    nc_put_two_behind();
    nc_put(4, 1.0f, 1.0f, 3.0f, 1.0f, 1.0f, 0xff0000ffu);
    nc_put(5, -1.0f, 1.0f, 3.0f, 0.0f, 1.0f, 0xff00ff00u);
    nc_init(&s, 0, 1, 2);
    NC_CHECK(nc_clip(&s) == 3u, "two corners behind: vertex count");
    nc_flags(1, "two corners behind: flags");
    nc_vertex(&nc_out[0], 320.0f, 240.0f + 50.0f / 3.0f, 1.0f / 3.0f, 0.0f, 0.0f,
              0xffff0000u, "two corners behind: corner a");
    nc_vertex(&nc_out[1], 370.0f, 240.0f, 1.0f, 0.5f, 0.5f, 0xff800080u,
              "two corners behind: cut a-b");
    nc_vertex(&nc_out[2], 270.0f, 240.0f, 1.0f, 0.0f, 0.5f, 0xff808000u,
              "two corners behind: cut c-a");

    nc_init(&s, 0, 4, 5);
    (void)nc_clip(&s);
    ref = nc_area(nc_out);
    nc_init(&s, 0, 1, 2);
    (void)nc_clip(&s);
    NC_CHECK(ref * nc_area(nc_out) > 0.0f, "two corners behind: winding");
}

static void nc_none_and_all(void) {
    ksma_strips_t s;

    nc_put(0, -1.0f, -1.0f, 2.0f, 0.0f, 0.0f, 0xff000000u);
    nc_put(1, 1.0f, -1.0f, 2.0f, 1.0f, 0.0f, 0xff000000u);
    nc_put(2, 0.0f, 1.0f, 1.0f, 0.0f, 1.0f, 0xff000000u);   /* on the plane is in front */
    nc_init(&s, 0, 1, 2);
    NC_CHECK(nc_clip(&s) == 3u, "no corner behind: vertex count");
    nc_flags(1, "no corner behind: flags");
    nc_vertex(&nc_out[2], 320.0f, 190.0f, 1.0f, 0.0f, 1.0f, 0xff000000u,
              "no corner behind: corner c");

    nc_put(0, -1.0f, -1.0f, 0.5f, 0.0f, 0.0f, 0xff000000u);
    nc_put(1, 1.0f, -1.0f, -2.0f, 1.0f, 0.0f, 0xff000000u);
    nc_put(2, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0xff000000u);
    nc_init(&s, 0, 1, 2);
    NC_CHECK(nc_clip(&s) == 0u, "all corners behind: vertex count");
    NC_CHECK(nc_out[0].flags == 0u, "all corners behind: nothing written");
}

/* triangles (0 1 2) and (2 1 3) share the edge 1-2, which crosses the plane at an odd point */
static void nc_shared_edge(void) {
    static ksma_strips_vtx_t first[6];
    ksma_strips_t s;
    unsigned k;

    nc_put(0, -1.3f, -0.7f, 2.7f, 0.1f, 0.2f, 0xff102030u);
    nc_put(1, 0.9f, -1.1f, 5.3f, 0.7f, 0.3f, 0xff405060u);
    nc_put(2, 0.2f, 1.7f, -0.37f, 0.4f, 0.9f, 0xff708090u);
    nc_put(3, 1.9f, 0.8f, 4.1f, 0.8f, 0.6f, 0xffa0b0c0u);
    nc_init(&s, 0, 1, 2);
    (void)nc_clip(&s);
    for (k = 0u; k < 6u; k++)
        first[k] = nc_out[k];
    nc_init(&s, 2, 1, 3);
    (void)nc_clip(&s);
    /* the first piece's cut on 1-2 is its third vertex; the second piece's is its first */
    NC_CHECK(memcmp(&first[2].x, &nc_out[0].x, 28) == 0, "shared edge: the same cut point");
}

/* the store-queue form, into two 32-byte halves in RAM, against the RAM form */
static void nc_store_queue(void) {
    static ksma_strips_vtx_t ram[6] __attribute__((aligned(32)));
    static ksma_strips_vtx_t half[2] __attribute__((aligned(64)));
    ksma_strips_t s;
    uintptr_t a = (uintptr_t)ram;
    uint32_t sq;

    if ((uintptr_t)half != (uintptr_t)(uint32_t)(uintptr_t)half)
        return;   /* a 64-bit host with the buffer above 4 GB: the form takes a 32-bit address */
    nc_put_one_behind();
    nc_init(&s, 0, 1, 2);
    (void)ksma_strips_near_clip(&s, &a, 0, NC_NEAR_Z);
    sq = (uint32_t)(uintptr_t)&half[1];
    NC_CHECK(ksma_strips_near_send(&s, &sq, NC_NEAR_Z) == 6u, "store queue: vertex count");
    NC_CHECK(sq == (uint32_t)(uintptr_t)&half[1], "store queue: address back");
    NC_CHECK(memcmp(&half[0], &ram[4], 32) == 0 && memcmp(&half[1], &ram[5], 32) == 0,
             "store queue: the same words as the RAM form");

    /* no room: nothing sent, the address as it was; then a new batch sends the same words */
    s.budget = NC_RESERVE + 3u;
    sq = (uint32_t)(uintptr_t)&half[1];
    ksma_zero_bytes(half, sizeof(half));
    NC_CHECK(ksma_strips_near_send(&s, &sq, NC_NEAR_Z) == KSMA_STRIPS_NEAR_NO_ROOM,
             "store queue: no room");
    NC_CHECK(sq == (uint32_t)(uintptr_t)&half[1] && half[0].flags == 0u && half[1].flags == 0u,
             "store queue: no room, nothing sent");
    s.budget = NC_RESERVE + 4u;
    NC_CHECK(ksma_strips_near_send(&s, &sq, NC_NEAR_Z) == 6u, "store queue: after a new batch");
    NC_CHECK(memcmp(&half[0], &ram[4], 32) == 0 && memcmp(&half[1], &ram[5], 32) == 0,
             "store queue: after a new batch, the same words");
}

/* The guard at the edge of the budget, worked by hand: reserve 2. */
static void nc_budget_worked(void) {
    static ksma_strips_vtx_t roomy[6];
    ksma_strips_t s;
    uintptr_t a;
    unsigned k;

    nc_put_one_behind();
    nc_init(&s, 0, 1, 2);
    NC_CHECK(nc_clip(&s) == 6u, "roomy: both triangles");
    for (k = 0u; k < 6u; k++)
        roomy[k] = nc_out[k];

    s.budget = 6u;
    NC_CHECK(nc_clip(&s) == 6u, "budget 6: both triangles (3 left is above 2)");
    NC_CHECK(nc_written() == 6u, "budget 6: six vertices written");

    s.budget = 5u;
    a = (uintptr_t)nc_out;
    ksma_zero_bytes(nc_out, sizeof(nc_out));
    NC_CHECK(ksma_strips_near_clip(&s, &a, 0, NC_NEAR_Z) == KSMA_STRIPS_NEAR_NO_ROOM,
             "budget 5: no room for two triangles");
    NC_CHECK(a == (uintptr_t)nc_out && nc_written() == 0u, "budget 5: nothing written");
    NC_CHECK(s.budget == 5u && s.clipped[0] == 0u && s.clipped[1] == 1u && s.clipped[2] == 2u,
             "budget 5: the triangle and the budget kept");

    s.budget = 3u;
    NC_CHECK(nc_clip(&s) == KSMA_STRIPS_NEAR_NO_ROOM, "budget 3: no room");
    s.budget = 0u;
    NC_CHECK(nc_clip(&s) == KSMA_STRIPS_NEAR_NO_ROOM && nc_written() == 0u, "budget 0: no room");

    /* the retry in a new batch gives the roomy call's words */
    s.budget = 6u;
    NC_CHECK(nc_clip(&s) == 6u && memcmp(nc_out, roomy, sizeof(roomy)) == 0,
             "retry: the same words as with room to spare");

    nc_put_two_behind();
    s.budget = 3u;
    NC_CHECK(nc_clip(&s) == 3u, "one triangle, budget 3: sent");
    s.budget = 2u;
    NC_CHECK(nc_clip(&s) == KSMA_STRIPS_NEAR_NO_ROOM && nc_written() == 0u,
             "one triangle, budget 2: no room");

    nc_put(0, 0.0f, 0.0f, -1.0f, 0.0f, 0.0f, 0xff000000u);
    nc_put(1, 1.0f, 0.0f, -1.0f, 0.0f, 0.0f, 0xff000000u);
    nc_put(2, 0.0f, 1.0f, -1.0f, 0.0f, 0.0f, 0xff000000u);
    s.budget = 0u;
    NC_CHECK(nc_clip(&s) == 0u, "all behind, budget 0: 0, not no room");
}

/* Every budget from 0 to 12 and reserve from 2 to 5, for each count of corners behind: the
   whole piece when the budget is above the reserve before each triangle, no room otherwise
   with nothing written; what is returned is what was written, never more than the budget. */
static void nc_budget_sweep(void) {
    static const float z_behind[4][3] = {
        { 3.0f, 3.0f, 3.0f },
        { 3.0f, 3.0f, -1.0f },
        { 3.0f, -1.0f, -1.0f },
        { -1.0f, -1.0f, -1.0f },
    };
    static const uint32_t full[4] = { 3u, 6u, 3u, 0u };
    ksma_strips_t s;
    unsigned c;
    uint32_t budget;
    uint32_t reserve;
    unsigned bad = 0u;

    for (c = 0u; c < 4u; c++) {
        nc_put(0, -1.0f, -1.0f, z_behind[c][0], 0.0f, 0.0f, 0xff000000u);
        nc_put(1, 1.0f, -1.0f, z_behind[c][1], 1.0f, 0.0f, 0xff0000ffu);
        nc_put(2, 0.0f, 1.0f, z_behind[c][2], 0.0f, 1.0f, 0xff00ff00u);
        nc_init(&s, 0, 1, 2);
        for (reserve = NC_RESERVE; reserve <= 5u; reserve++) {
            for (budget = 0u; budget <= 12u; budget++) {
                const uint32_t tris = full[c] / 3u;
                const int room = tris == 0u || budget >= reserve + 3u * tris - 2u;
                const uint32_t want = room ? full[c] : KSMA_STRIPS_NEAR_NO_ROOM;
                const uint32_t written = room ? full[c] : 0u;
                uint32_t got;

                s.budget = budget;
                s.reserve = reserve;
                got = nc_clip(&s);
                bad += got != want;
                bad += nc_written() != written;
                bad += nc_written() > budget;
            }
        }
    }
    NC_CHECK(bad == 0u, "budget sweep: count, writes and the budget");
}

/* The header's error bound on the cut point, against the exact point worked in double. */
static void nc_error_bound(void) {
    unsigned k;
    unsigned bad = 0u;

    for (k = 0u; k < NC_EDGES; k++) {
        float in[KSMA_STRIPS_NEAR_STRIDE];
        float out[KSMA_STRIPS_NEAR_STRIDE];
        float got[KSMA_STRIPS_NEAR_STRIDE];
        double t;
        unsigned i;

        for (i = 0u; i < KSMA_STRIPS_NEAR_STRIDE; i++) {
            in[i] = nc_rand(-50.0f, 50.0f);
            out[i] = nc_rand(-50.0f, 50.0f);
        }
        in[2] = nc_rand(NC_NEAR_Z, 400.0f);
        out[2] = nc_rand(-400.0f, NC_NEAR_Z);
        if (!(out[2] < NC_NEAR_Z))
            continue;
        (void)ksma_strips_near_cut_(got, in, 0xff000000u, out, 0xffffffffu, NC_NEAR_Z);
        t = ((double)NC_NEAR_Z - in[2]) / ((double)out[2] - in[2]);
        bad += got[2] != NC_NEAR_Z;
        for (i = 0u; i < KSMA_STRIPS_NEAR_STRIDE; i++) {
            const double edge = (double)out[i] - in[i];
            const double exact = in[i] + t * edge;
            const double bound = NC_BOUND_EDGE * nc_absd(edge) + NC_BOUND_VALUE * nc_absd(exact);

            if (i == 2u)
                continue;
            bad += nc_absd(got[i] - exact) > bound;
        }
    }
    NC_CHECK(bad == 0u, "error bound: x, y, u, v within the header's bound, z on the plane");
}

/* ---- drawing in batches without holes ---- */

#define NC_WALK_FAILED 0xffffffffu
#define NC_STEPS_MAX   100000u   /* walk and clip calls in one run, against a loop */

/* One walk of a whole index list with near clipping into RAM, in batches of `batch` vertices,
   as "Drawing without holes" in ksma_strips.h says: a walk that stops for room, or a clip with
   no room, starts a new batch. Never writes past cap vertices: a batch starts only while there
   is room for all of it. Returns the vertices written, or NC_WALK_FAILED. *batches and
   *clip_retries count the batches and the clips that had to wait for a new one. */
static uint32_t nc_walk_batches(const ksma_strips_t *tmpl, const uint16_t *idx, size_t words,
                                float near_z, uint32_t batch, ksma_strips_vtx_t *out,
                                uint32_t cap, uint32_t *batches, uint32_t *clip_retries) {
    ksma_strips_t s = *tmpl;
    void *dst = out;
    uint32_t steps;

    *batches = 1u;
    *clip_retries = 0u;
    if (batch > cap)
        return NC_WALK_FAILED;
    ksma_strips_begin(&s, idx, words, batch, NC_RESERVE);
    for (steps = 0u; steps < NC_STEPS_MAX; steps++) {
        const uint32_t used =
            (uint32_t)(((uintptr_t)dst - (uintptr_t)out) / sizeof(ksma_strips_vtx_t));
        uintptr_t a;
        uint32_t spent;

        if (!ksma_strips_capture(&s, &dst)) {
            if (s.budget > s.reserve)
                break;   /* the list is done */
            if (used + batch > cap)
                return NC_WALK_FAILED;
            s.budget = batch;
            (*batches)++;
            continue;
        }
        a = (uintptr_t)dst;
        spent = ksma_strips_near_clip(&s, &a, 0, near_z);
        if (spent == KSMA_STRIPS_NEAR_NO_ROOM) {
            if (used + batch > cap)
                return NC_WALK_FAILED;
            s.budget = batch;
            (*batches)++;
            (*clip_retries)++;
            spent = ksma_strips_near_clip(&s, &a, 0, near_z);
            if (spent == KSMA_STRIPS_NEAR_NO_ROOM)
                return NC_WALK_FAILED;
        }
        s.budget -= spent;
        dst = (void *)a;
    }
    if (steps == NC_STEPS_MAX)
        return NC_WALK_FAILED;
    return (uint32_t)(((uintptr_t)dst - (uintptr_t)out) / sizeof(ksma_strips_vtx_t));
}

/* Reads the triangles of a vertex stream in order: each vertex from the third of a run on ends
   one, and an end-of-strip vertex ends the run. */
typedef struct {
    const ksma_strips_vtx_t *v;
    uint32_t n;
    uint32_t i;
    uint32_t run;
} nc_tris_t;

/* The last vertex of the next triangle, or NULL at the stream's end. *odd: 1 when it is an odd
   triangle of its run, which the tile accelerator winds the other way. */
static const ksma_strips_vtx_t *nc_tri_next(nc_tris_t *t, int *odd) {
    while (t->i < t->n) {
        const ksma_strips_vtx_t *v = &t->v[t->i++];
        int ends_one;

        t->run++;
        ends_one = t->run >= 3u;
        *odd = (int)((t->run - 3u) & 1u);
        if (v->flags == KSMA_STRIPS_VERTEX_EOL)
            t->run = 0u;
        if (ends_one)
            return v;
    }
    return NULL;
}

/* Corner k (0 to 2) of the triangle ending at p, in the tile accelerator's winding. */
static const ksma_strips_vtx_t *nc_corner(const ksma_strips_vtx_t *p, int odd, int k) {
    static const int even_at[3] = { -2, -1, 0 };
    static const int odd_at[3] = { -1, -2, 0 };

    return p + (odd ? odd_at[k] : even_at[k]);
}

/* 1 when two streams send the same triangles in the same order and the same winding, each
   vertex's seven data words the same, however their runs are split, and both end with an
   end-of-strip vertex. */
static int nc_same_triangles(const ksma_strips_vtx_t *a, uint32_t na,
                             const ksma_strips_vtx_t *b, uint32_t nb) {
    nc_tris_t ta = { a, na, 0u, 0u };
    nc_tris_t tb = { b, nb, 0u, 0u };

    if (na == 0u || nb == 0u)
        return na == nb;
    if (a[na - 1u].flags != KSMA_STRIPS_VERTEX_EOL || b[nb - 1u].flags != KSMA_STRIPS_VERTEX_EOL)
        return 0;
    for (;;) {
        int p_odd = 0;
        int q_odd = 0;
        const ksma_strips_vtx_t *p = nc_tri_next(&ta, &p_odd);
        const ksma_strips_vtx_t *q = nc_tri_next(&tb, &q_odd);
        int k;

        if (p == NULL || q == NULL)
            return p == q;
        for (k = 0; k < 3; k++) {
            if (memcmp(&nc_corner(p, p_odd, k)->x, &nc_corner(q, q_odd, k)->x, 28) != 0)
                return 0;
        }
    }
}

#define NC_GRID_COLS  5u
#define NC_GRID_ROWS  6u
#define NC_GRID_VERTS (NC_GRID_COLS * NC_GRID_ROWS)
#define NC_GRID_WORDS ((NC_GRID_ROWS - 1u) * (1u + 2u * NC_GRID_COLS))
#define NC_GRID_CAP   384u       /* vertices: every triangle as its own run, with room over */
#define NC_NEAR_BIT   0x01u      /* the clip code bit for "behind the near plane" */

static float nc_gxf[NC_GRID_VERTS * 8] __attribute__((aligned(32)));
static uint8_t nc_gcodes[NC_GRID_VERTS];
static uint32_t nc_gargb[NC_GRID_VERTS];
static uint16_t nc_gidx[NC_GRID_WORDS];
static ksma_strips_vtx_t nc_gref[NC_GRID_CAP] __attribute__((aligned(32)));
static ksma_strips_vtx_t nc_gbat[NC_GRID_CAP] __attribute__((aligned(32)));

/* A ground grid 1 below the eye, slanted so the near plane z = 1 cuts across its triangles. */
static void nc_grid(ksma_strips_t *s) {
    unsigned r;
    unsigned c;
    unsigned k = 0u;

    for (r = 0u; r < NC_GRID_ROWS; r++) {
        for (c = 0u; c < NC_GRID_COLS; c++) {
            const unsigned i = r * NC_GRID_COLS + c;
            float *v = &nc_gxf[8u * i];

            v[0] = (float)c - 2.0f;
            v[1] = -1.0f;
            v[2] = (float)r - 1.5f + 0.3f * v[0];
            v[3] = (float)c;
            v[4] = (float)r;
            nc_gcodes[i] = v[2] < NC_NEAR_Z ? NC_NEAR_BIT : 0u;
            nc_gargb[i] = 0xff000000u | (r * 40u << 16) | (c * 50u << 8) | 0x80u;
        }
    }
    for (r = 0u; r + 1u < NC_GRID_ROWS; r++) {
        nc_gidx[k++] = (uint16_t)(2u * NC_GRID_COLS);
        for (c = 0u; c < NC_GRID_COLS; c++) {
            nc_gidx[k++] = (uint16_t)(r * NC_GRID_COLS + c);
            nc_gidx[k++] = (uint16_t)((r + 1u) * NC_GRID_COLS + c);
        }
    }
    nc_init(s, 0u, 0u, 0u);
    s->xf = nc_gxf;
    s->codes = nc_gcodes;
    s->argb = nc_gargb;
    s->reject_mask = NC_NEAR_BIT;
    s->clip_mask = NC_NEAR_BIT;
}

/* Every batch size from the smallest that holds a two-triangle piece up to one batch for the
   whole grid: the same triangles as one roomy batch, in the same order, none lost or doubled. */
static void nc_batches(void) {
    ksma_strips_t tmpl;
    uint32_t ref;
    uint32_t batch;
    uint32_t batches;
    uint32_t retries;
    uint32_t retries_seen = 0u;
    unsigned bad = 0u;

    nc_grid(&tmpl);
    ref = nc_walk_batches(&tmpl, nc_gidx, NC_GRID_WORDS, NC_NEAR_Z, NC_GRID_CAP, nc_gref,
                          NC_GRID_CAP, &batches, &retries);
    NC_CHECK(ref != NC_WALK_FAILED && ref > 0u && batches == 1u, "batches: the roomy walk");
    if (ref == NC_WALK_FAILED)
        return;
    for (batch = NC_RESERVE + 4u; batch <= ref + 2u; batch++) {
        const uint32_t got = nc_walk_batches(&tmpl, nc_gidx, NC_GRID_WORDS, NC_NEAR_Z, batch,
                                             nc_gbat, NC_GRID_CAP, &batches, &retries);

        bad += got == NC_WALK_FAILED;
        if (got != NC_WALK_FAILED)
            bad += !nc_same_triangles(nc_gref, ref, nc_gbat, got);
        retries_seen += retries;
    }
    NC_CHECK(bad == 0u, "batches: the same triangles as one roomy batch, at every batch size");
    NC_CHECK(retries_seen > 0u, "batches: some clip had to wait for a new batch");
}

static void nc_run_all(void) {
    nc_one_behind();
    nc_two_behind();
    nc_none_and_all();
    nc_shared_edge();
    nc_store_queue();
    nc_budget_worked();
    nc_budget_sweep();
    nc_error_bound();
    nc_batches();
}

#endif /* NEAR_CLIP_CASES_H */
