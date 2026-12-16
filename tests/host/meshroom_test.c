/* KOSMOS Maths tests: ksma_mesh_draw when the clipping path runs out of room part way, on the
   host

   meshroom_test.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   The bound in ksma_mesh_fallback_need means a real build never runs out of room part way
   through a mesh. This test breaks the bound on purpose: it is built with KSMA_MESH_TRI_MOST 1
   and NDEBUG, so the need is one vertex a triangle and the walk's assert is gone. Each
   triangle of the mesh has a corner behind the near plane and is cut into 2 pieces, 6
   vertices, so the walk runs out after a few. What is checked:
   - the draw returns KSMA_MESH_REFUSED, not CLIPPED and not NO_ROOM
   - the header and some vertices were sent, and no word past the need
   - the budget drops by exactly the vertices sent
*/

#define NDEBUG
#define KSMA_MESH_TRI_MOST 1u

#include <ksma_mesh.h>

#include "ksma_test.h"

#define NEAR       1.0f
#define TRIS       40u
#define VTX        (3u * TRIS)
#define LIST       (4u * TRIS)
#define OUT_WORDS  (8u * (6u * TRIS + 8u))
#define GUARD      0xa5a5a5a5u
#define HDR_WORDS  8u
#define VTX_WORDS  8u

static ksma_mesh_vtx_t src_vtx[VTX];
static uint16_t src_list[LIST];
static ksma_mesh_vtx_t mesh_vtx[LIST];
static uint16_t mesh_list[LIST];
static float xf[LIST * 8u] __attribute__((aligned(32)));
static uint8_t codes[LIST];
static uint32_t argb[LIST];
static uint32_t out[OUT_WORDS] __attribute__((aligned(32)));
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

static void set_vertex(uint32_t i, float x, float y, float z) {
    src_vtx[i].x = x;
    src_vtx[i].y = y;
    src_vtx[i].z = z;
    src_vtx[i].u = t_frand(0.0f, 1.0f);
    src_vtx[i].v = t_frand(0.0f, 1.0f);
    src_vtx[i].argb = t_rand();
}

/* Strips of 3 whose third corner is behind the near plane. */
static void build(ksma_mesh_t *m) {
    ksma_mesh_src_t s;
    uint32_t len = 0;
    uint32_t i;

    for (i = 0; i < TRIS; i++) {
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
    s.vtx = src_vtx;
    s.vtx_count = VTX;
    s.strips = src_list;
    s.strips_len = len;
    T_CHECK(ksma_mesh_bake(m, mesh_vtx, LIST, mesh_list, LIST, &s, KSMA_MESH_STRIPS, hdr),
            "bake");
}

/* The words written before the first guard word left in `out`. */
static uint32_t words_written(void) {
    uint32_t n = OUT_WORDS;

    while (n > 0u && out[n - 1u] == GUARD) {
        n--;
    }
    return n;
}

static void check_part_sent(const ksma_mesh_view_t *v) {
    const ksma_mesh_scratch_t s = { xf, codes, argb, LIST };
    ksma_mesh_t m;
    uintptr_t a = (uintptr_t)out;
    uint32_t need;
    uint32_t budget;
    uint32_t sent;
    uint32_t i;
    int path;

    build(&m);
    for (i = 0; i < OUT_WORDS; i++) {
        out[i] = GUARD;
    }
    need = ksma_mesh_fallback_need(&m);
    T_CHECK(need == TRIS + KSMA_MESH_WALK_RESERVE, "need %u", need);
    budget = need;
    path = ksma_mesh_draw_to_(&m, v, &s, &a, 0, &budget, KSMA_MESH_DRAW_AUTO);
    sent = (uint32_t)((a - (uintptr_t)out) / 4u);
    T_CHECK(path == KSMA_MESH_REFUSED, "ran out part way: REFUSED (got %d)", path);
    T_CHECK(sent > HDR_WORDS && (sent - HDR_WORDS) % VTX_WORDS == 0u,
            "the header and some whole vertices were sent (%u words)", sent);
    T_CHECK(words_written() == sent, "nothing written past the returned address");
    T_CHECK((sent - HDR_WORDS) / VTX_WORDS <= need, "no more vertices than the need");
    T_CHECK(need - budget == (sent - HDR_WORDS) / VTX_WORDS,
            "the budget dropped by the vertices sent (%u of %u)", need - budget, need);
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
    check_part_sent(&view);
    return t_done("meshroom_test");
}
