/* KOSMOS Maths tests: ksma_mesh_draw's clipping path at the edges of its budget, on the host

   meshdraw_test.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Built with KSMA_MESH_WALK_MOST made small (15), so the clipping path tops the walk up many
   times in one draw, both when the walk stops for room and when a clipped triangle's pieces
   do not fit. What is checked:
   - the worst case of the bound in ksma_mesh_fallback_need: strips of 3 whose third corner is
     behind the near plane, so every triangle is cut into 2 pieces and costs exactly 6
     vertices. The draw sends 6 per triangle, the same words as one walk with all the room it
     wants, and the budget drops by exactly that; one vertex short of the need is NO_ROOM
     with nothing written, and exactly the need is enough
   - a long strip in front, forced down the clipping path: the top-ups end runs early, so the
     words differ from the fast path's, but each vertex sent is one of the mesh's, each run is
     a stretch of the strip, every triangle is drawn exactly once, the budget drops by the
     vertices sent and never by more than the need
   - the refusals: bad counts, a scratch too small, no scratch; each sends nothing
*/

#define KSMA_MESH_WALK_MOST 15u

#include <ksma_mesh.h>
#include <ksma_project.h>

#include "ksma_test.h"

#define NEAR       1.0f
#define SIX_TRIS   40u
#define LONG_N     200u
#define MAX_VTX    (SIX_TRIS * 3u > LONG_N ? SIX_TRIS * 3u : LONG_N)
#define MAX_LIST   (SIX_TRIS * 4u > LONG_N + 1u ? SIX_TRIS * 4u : LONG_N + 1u)
#define OUT_WORDS  (8u * (KSMA_MESH_TRI_MOST * LONG_N + 8u))
#define BIG_BUDGET 0x7fffffu
#define GUARD      0xa5a5a5a5u

static ksma_mesh_vtx_t src_vtx[MAX_VTX];
static uint16_t src_list[MAX_LIST];
static ksma_mesh_vtx_t mesh_vtx[MAX_LIST];
static uint16_t mesh_list[MAX_LIST];
static float xf[MAX_LIST * 8u] __attribute__((aligned(32)));
static uint8_t codes[MAX_LIST];
static uint32_t argb[MAX_LIST];
static uint32_t out[OUT_WORDS] __attribute__((aligned(32)));
static uint32_t ref[OUT_WORDS] __attribute__((aligned(32)));
static uint32_t hdr[KSMA_MESH_HDR_WORDS];

static ksma_mesh_view_t test_view(void) {
    ksma_mesh_view_t v;

    v.sx = 400.0f;
    v.sy = 400.0f;
    v.cx = 320.0f;
    v.cy = 240.0f;
    v.zs = 1.0f;
    v.oargb = 0x11223344u;
    v.clip.kx = 0.8f;
    v.clip.ky = 0.6f;
    v.clip.gkx = 2.0f;
    v.clip.gky = 1.5f;
    v.clip.near_z = NEAR;
    v.clip.far_z = 100.0f;
    v.scale = 1.0f;   /* the identity matrix */
    ksma_mesh_view_set(&v);
    return v;
}

static ksma_mesh_scratch_t scratch(void) {
    ksma_mesh_scratch_t s;

    s.xf = xf;
    s.codes = codes;
    s.argb = argb;
    s.cap = MAX_LIST;
    return s;
}

static void set_vertex(uint32_t i, float x, float y, float z) {
    src_vtx[i].x = x;
    src_vtx[i].y = y;
    src_vtx[i].z = z;
    src_vtx[i].u = t_frand(0.0f, 1.0f);
    src_vtx[i].v = t_frand(0.0f, 1.0f);
    src_vtx[i].argb = t_rand();
}

static void bake(ksma_mesh_t *m, uint32_t nv, uint32_t len) {
    ksma_mesh_src_t s;

    s.vtx = src_vtx;
    s.vtx_count = nv;
    s.strips = src_list;
    s.strips_len = len;
    T_CHECK(ksma_mesh_bake(m, mesh_vtx, MAX_LIST, mesh_list, MAX_LIST, &s, KSMA_MESH_STRIPS,
                           hdr), "bake");
}

/* Draw to `out` in RAM; returns the path and the words written in *n_words. */
static int draw(const ksma_mesh_t *m, const ksma_mesh_view_t *v, uint32_t *budget, int how,
                uint32_t *n_words) {
    const ksma_mesh_scratch_t s = scratch();
    uintptr_t a = (uintptr_t)out;
    uint32_t i;
    int path;

    for (i = 0; i < OUT_WORDS; i++) {
        out[i] = GUARD;
    }
    path = ksma_mesh_draw_to_(m, v, &s, &a, 0, budget, how);
    *n_words = (uint32_t)((a - (uintptr_t)out) / 4u);
    return path;
}

/* One walk with all the room it wants, each handed-back triangle clipped: the words the
   draw must send when no top-up ends a run. Returns the vertex words written to `ref`. */
static uint32_t one_walk(const ksma_mesh_t *m, const ksma_mesh_view_t *v) {
    ksma_view4_t v4;
    ksma_strips_t s;
    uintptr_t a = (uintptr_t)ref;

    ksma_mesh_view4_(&v4, v);
    ksma_project_vertices_c(xf, codes, argb, m->vtx, 32u, m->vtx_count, &v4, 1, 0);
    ksma_mesh_walk_set_(&s, v, &(ksma_mesh_scratch_t){ xf, codes, argb, MAX_LIST });
    ksma_strips_begin(&s, m->strips, m->strips_len, 30000u, 2u);
    while (ksma_strips_walk_c(&s, &a, 0)) {
        s.budget -= ksma_strips_near_clip(&s, &a, 0, v->clip.near_z);
    }
    return (uint32_t)((a - (uintptr_t)ref) / 4u);
}

static int same(const uint32_t *a, const uint32_t *b, uint32_t n) {
    uint32_t i;

    for (i = 0; i < n; i++) {
        if (a[i] != b[i]) {
            return 0;
        }
    }
    return 1;
}

static int untouched(void) {
    uint32_t i;

    for (i = 0; i < OUT_WORDS; i++) {
        if (out[i] != GUARD) {
            return 0;
        }
    }
    return 1;
}

/* Every triangle loses its third corner behind the near plane: 2 pieces, 6 vertices each. */
static void check_six_each(const ksma_mesh_view_t *v) {
    ksma_mesh_t m;
    uint32_t len = 0;
    uint32_t i;
    uint32_t n;
    uint32_t nr;
    uint32_t budget;
    uint32_t need;

    for (i = 0; i < SIX_TRIS; i++) {
        const float x = t_frand(-2.0f, 2.0f);
        const float y = t_frand(-1.5f, 1.5f);

        set_vertex(3u * i, x, y, 5.0f);
        set_vertex(3u * i + 1u, x + 0.5f, y, 5.0f);
        set_vertex(3u * i + 2u, x, y + 0.5f, 0.5f);
        src_list[len++] = 3u;
        src_list[len++] = (uint16_t)(3u * i);
        src_list[len++] = (uint16_t)(3u * i + 1u);
        src_list[len++] = (uint16_t)(3u * i + 2u);
    }
    bake(&m, 3u * SIX_TRIS, len);
    need = ksma_mesh_fallback_need(&m);
    T_CHECK(need == KSMA_MESH_TRI_MOST * SIX_TRIS + KSMA_MESH_WALK_RESERVE, "need %u", need);
    nr = one_walk(&m, v);
    T_CHECK(nr == 8u * KSMA_MESH_TRI_MOST * SIX_TRIS, "every triangle costs 6 (%u words)", nr);

    budget = need - 1u;
    T_CHECK(draw(&m, v, &budget, KSMA_MESH_DRAW_AUTO, &n) == KSMA_MESH_NO_ROOM && n == 0u
            && budget == need - 1u && untouched(), "one short of the worst case: NO_ROOM");
    budget = need;
    T_CHECK(draw(&m, v, &budget, KSMA_MESH_DRAW_AUTO, &n) == KSMA_MESH_CLIPPED,
            "exactly the worst case's need");
    T_CHECK(n == 8u + nr && same(out, m.hdr.w, 8u) && same(out + 8u, ref, nr),
            "worst case: the words of one walk");
    T_CHECK(budget == KSMA_MESH_WALK_RESERVE, "worst case: budget left %u", budget);
}

/* Sent vertex k's index in the long strip, found by its x word; LONG_N when none matches. */
static uint32_t long_index(const uint32_t *w, const uint32_t *fast) {
    uint32_t i;

    for (i = 0; i < LONG_N; i++) {
        if (same(w + 1, fast + 8u * i + 1u, 7u)) {
            return i;
        }
    }
    return LONG_N;
}

/* One run of the long strip, its `len` source indices: either a stretch of the strip that
   starts on an even triangle (the tile accelerator reads a run's first triangle as even), or
   an odd triangle x sent alone turned round, as x+1 x x+2. Counts each triangle in drawn;
   0 for any other run. */
static int long_run(const uint32_t *idx, uint32_t len, uint8_t *drawn, uint32_t *alone) {
    uint32_t j;

    if (len < 3u)
        return 0;
    if (len == 3u && (idx[1] & 1u) && idx[0] == idx[1] + 1u && idx[2] == idx[1] + 2u) {
        drawn[idx[1]]++;
        (*alone)++;
        return 1;
    }
    if (idx[0] & 1u)
        return 0;
    for (j = 1u; j < len; j++) {
        if (idx[j] != idx[0] + j)
            return 0;
    }
    for (j = 0u; j + 2u < len; j++) {
        drawn[idx[j]]++;
    }
    return 1;
}

/* A long strip wholly in front, forced down the clipping path with the walk topped up every
   few triangles. */
static void check_long_strip(const ksma_mesh_view_t *v) {
    static uint32_t fast[8u * LONG_N] __attribute__((aligned(32)));
    static uint8_t drawn[LONG_N];
    ksma_mesh_t m;
    uintptr_t a = (uintptr_t)fast;
    uint32_t budget = BIG_BUDGET;
    uint32_t n;
    uint32_t k;
    static uint32_t seen[3u * LONG_N];
    uint32_t run_first = 0u;
    uint32_t runs = 0u;
    uint32_t alone = 0u;
    int ok = 1;

    src_list[0] = LONG_N;
    for (k = 0; k < LONG_N; k++) {
        set_vertex(k, -5.0f + 0.05f * (float)k, (k & 1u) ? 0.5f : 0.0f, 8.0f);
        src_list[k + 1u] = (uint16_t)k;
        drawn[k] = 0u;
    }
    bake(&m, LONG_N, LONG_N + 1u);
    ksma_mesh_send_c(&m, v, &a, 0);
    T_CHECK(draw(&m, v, &budget, KSMA_MESH_DRAW_FALLBACK, &n) == KSMA_MESH_CLIPPED,
            "long strip forced down the clipping path");
    T_CHECK(same(out, m.hdr.w, 8u), "long strip header");
    T_CHECK(BIG_BUDGET - budget == (n - 8u) / 8u, "long strip budget drop");
    T_CHECK(BIG_BUDGET - budget <= ksma_mesh_fallback_need(&m), "long strip within need");
    for (k = 0; k < (n - 8u) / 8u && ok; k++) {
        const uint32_t *w = out + 8u + 8u * k;

        seen[k] = long_index(w, fast);
        ok = seen[k] != LONG_N;
        if (ok && w[0] == KSMA_MESH_VERTEX_EOL) {
            ok = long_run(seen + run_first, k + 1u - run_first, drawn, &alone);
            run_first = k + 1u;
            runs++;
        }
    }
    for (k = 0; k + 2u < LONG_N; k++) {
        ok &= drawn[k] == 1u;
    }
    T_CHECK(ok && run_first == (n - 8u) / 8u,
            "long strip: runs of the strip opened on even triangles, each triangle once");
    T_CHECK(runs > 1u, "long strip: the top-ups ended runs (%u runs)", runs);
    T_CHECK(alone > 0u, "long strip: a run stopped before an odd triangle (%u sent alone)",
            alone);
}

/* The refusals: a mesh whose counts the bake cannot give, and a clipped mesh larger than the
   scratch. Each sends nothing and leaves the budget as it was. */
static void check_refused(const ksma_mesh_view_t *v) {
    const ksma_mesh_scratch_t small = { xf, codes, argb, 2u };
    ksma_mesh_t m;
    ksma_mesh_t bad;
    uintptr_t a = (uintptr_t)out;
    uint32_t budget = BIG_BUDGET;
    uint32_t n;
    uint32_t i;

    src_list[0] = 3u;
    for (i = 0; i < 3u; i++) {
        set_vertex(i, 0.5f * (float)i, 0.5f * (float)(i & 1u), i == 2u ? 0.5f : 5.0f);
        src_list[i + 1u] = (uint16_t)i;
    }
    bake(&m, 3u, 4u);
    bad = m;
    bad.strip_count = 0u;
    T_CHECK(draw(&bad, v, &budget, KSMA_MESH_DRAW_AUTO, &n) == KSMA_MESH_REFUSED && n == 0u
            && budget == BIG_BUDGET && untouched(), "no strips: REFUSED, nothing sent");
    bad = m;
    bad.send_count = 2u;
    T_CHECK(draw(&bad, v, &budget, KSMA_MESH_DRAW_AUTO, &n) == KSMA_MESH_REFUSED && n == 0u
            && budget == BIG_BUDGET && untouched(), "a strip of two: REFUSED, nothing sent");
    ksma_mesh_send(&bad, v, &a);
    T_CHECK(a == (uintptr_t)out && untouched(), "ksma_mesh_send: bad counts send nothing");
    T_CHECK(ksma_mesh_draw_to_(&m, v, &small, &a, 0, &budget, KSMA_MESH_DRAW_FALLBACK)
                == KSMA_MESH_REFUSED
            && a == (uintptr_t)out && budget == BIG_BUDGET && untouched(),
            "scratch smaller than the mesh: REFUSED, nothing sent");
    T_CHECK(ksma_mesh_draw_to_(&m, v, NULL, &a, 0, &budget, KSMA_MESH_DRAW_FALLBACK)
                == KSMA_MESH_REFUSED
            && a == (uintptr_t)out && budget == BIG_BUDGET && untouched(),
            "no scratch: REFUSED, nothing sent");
    T_CHECK(ksma_mesh_fallback_need(&bad) == UINT32_MAX, "bad counts: need is UINT32_MAX");
}

int main(void) {
    const ksma_mesh_view_t view = test_view();
    shz_mat4x4_t id;
    unsigned i;

    for (i = 0; i < 16u; i++) {
        id.elem[i] = (i % 5u == 0u) ? 1.0f : 0.0f;
    }
    for (i = 0; i < KSMA_MESH_HDR_WORDS; i++) {
        hdr[i] = 0x80000000u + i;
    }
    shz_xmtrx_load_4x4(&id);
    check_six_each(&view);
    check_long_strip(&view);
    check_refused(&view);
    return t_done("meshdraw_test");
}
