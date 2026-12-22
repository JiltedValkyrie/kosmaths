/* KOSMOS Maths tests: ksma_ta_bytes.h on the host

   ta_bytes_test.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM

   What is checked, with worked answers:
   - one strip: 12 header bytes a piece, the piece's triangles plus two vertices
   - long strips: 34, 28.7 and 23.3 bytes a triangle in the three vertex sizes
   - a strip list summed; lists with a short strip or a strip past the end refused
   - a mesh's fast-path and clipping-path counts
   - the budget's take and refusal
*/

#include <ksma_ta_bytes.h>

#include "ksma_test.h"

#define TEX   KSMA_TA_VTX_TEXTURED
#define UV16  KSMA_TA_VTX_UV16
#define PLAIN KSMA_TA_VTX_PLAIN
#define COUNT_OF(a) ((uint32_t)(sizeof(a) / sizeof((a)[0])))

/* Triangles in a long strip: 100 full pieces of six. */
#define LONG_TRIS 600u

static void test_single_strips(void) {
    T_CHECK(ksma_ta_strip_bytes(0u, TEX) == 0u, "no vertices");
    T_CHECK(ksma_ta_strip_bytes(2u, TEX) == 0u, "two vertices");
    /* One triangle: one piece of 3 vertices, 12 + 3 x 24. */
    T_CHECK(ksma_ta_strip_bytes(3u, TEX) == 84u, "one triangle");
    /* Six triangles: still one piece, 12 + 8 x 24. */
    T_CHECK(ksma_ta_strip_bytes(8u, TEX) == 204u, "six triangles");
    /* Seven triangles: pieces of 6 and 1, 2 x 12 + (7 + 4) x 24. */
    T_CHECK(ksma_ta_strip_bytes(9u, TEX) == 288u, "seven triangles");
    /* Twelve triangles: two full pieces, 2 x 204. */
    T_CHECK(ksma_ta_strip_bytes(14u, TEX) == 408u, "twelve triangles");
}

static void test_long_strip_rates(void) {
    const uint32_t n = LONG_TRIS + 2u;

    T_CHECK(ksma_ta_strip_bytes(n, TEX) == 34u * LONG_TRIS, "textured, 34 a triangle");
    /* 16-bit UV: 12 + 8 x 20 = 172 a piece; untextured: 12 + 8 x 16 = 140. */
    T_CHECK(ksma_ta_strip_bytes(n, UV16) == 172u * (LONG_TRIS / 6u), "16-bit UV");
    T_CHECK(ksma_ta_strip_bytes(n, PLAIN) == 140u * (LONG_TRIS / 6u), "untextured");
}

/* Strips of 3, 8 and 9 vertices: 84 + 204 + 288 bytes textured. */
static const uint16_t three_strips[] = {
    3u, 0u, 1u, 2u,
    8u, 0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u,
    9u, 0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u
};
#define THREE_STRIPS_BYTES (84u + 204u + 288u)
#define THREE_STRIPS_SENT  (3u + 8u + 9u)

static void test_lists(void) {
    static const uint16_t too_short[] = { 2u, 0u, 1u };
    static const uint16_t runs_past[] = { 3u, 0u, 1u, 2u, 5u, 0u, 1u };
    /* The first strip's count and two of its three indices. */
    const uint32_t cut_len = 3u;
    const uint32_t len = COUNT_OF(three_strips);

    T_CHECK(ksma_ta_strips_bytes(three_strips, len, TEX) == THREE_STRIPS_BYTES, "three strips");
    T_CHECK(ksma_ta_strips_bytes(three_strips, 0u, TEX) == 0u, "empty list");
    T_CHECK(ksma_ta_strips_bytes(too_short, COUNT_OF(too_short), TEX) == KSMA_TA_BAD,
            "short strip");
    T_CHECK(ksma_ta_strips_bytes(runs_past, COUNT_OF(runs_past), TEX) == KSMA_TA_BAD,
            "strip past the end");
    T_CHECK(ksma_ta_strips_bytes(three_strips, cut_len, TEX) == KSMA_TA_BAD, "cut list");
}

static void test_mesh(void) {
    ksma_mesh_t mesh = { 0 };
    /* 20 vertices sent in 3 strips: 14 triangles. Each as two pieces of one triangle:
       2 x (12 + 3 x 24) = 168 bytes. */
    const uint32_t tris = THREE_STRIPS_SENT - 2u * 3u;

    mesh.strips = three_strips;
    mesh.strips_len = COUNT_OF(three_strips);
    mesh.send_count = THREE_STRIPS_SENT;
    mesh.strip_count = 3u;
    T_CHECK(ksma_mesh_ta_bytes(&mesh, TEX) == THREE_STRIPS_BYTES, "mesh, fast path");
    T_CHECK(ksma_mesh_ta_clip_bytes(&mesh, TEX) == 168u * tris, "mesh, clipping path");
    mesh.strip_count = THREE_STRIPS_SENT;
    T_CHECK(ksma_mesh_ta_clip_bytes(&mesh, TEX) == KSMA_TA_BAD, "more strips than vertices");
}

static void test_budget(void) {
    ksma_ta_budget_t b;

    ksma_ta_budget_start(&b, 1000u, 200u);
    T_CHECK(b.left == 800u, "start");
    T_CHECK(ksma_ta_budget_take(&b, 500u) == 1 && b.left == 300u, "take");
    T_CHECK(ksma_ta_budget_take(&b, 301u) == 0 && b.left == 300u, "refuse");
    T_CHECK(ksma_ta_budget_take(&b, 300u) == 1 && b.left == 0u, "take the rest");
    T_CHECK(ksma_ta_budget_take(&b, KSMA_TA_BAD) == 0, "a bad count never fits");
    /* A reserve larger than the buffer leaves nothing. */
    ksma_ta_budget_start(&b, 100u, 200u);
    T_CHECK(b.left == 0u, "reserve over the buffer");
    T_CHECK(ksma_ta_budget_take(&b, 0u) == 1, "nothing fits nothing");
    T_CHECK(ksma_ta_budget_take(&b, 1u) == 0, "one byte refused");
}

static void test_budget_clip(void) {
    ksma_ta_budget_t b;

    T_CHECK(ksma_ta_emitted_bytes(0u, TEX) == 0u, "emitted zero");
    T_CHECK(ksma_ta_emitted_bytes(3u, TEX) == 84u, "emitted 3 textured");
    T_CHECK(ksma_ta_emitted_bytes(6u, TEX) == 168u, "emitted 6 textured");
    T_CHECK(ksma_ta_emitted_bytes(3u, UV16) == 72u, "emitted 3 UV16");
    T_CHECK(ksma_ta_emitted_bytes(3u, PLAIN) == 60u, "emitted 3 plain");
    T_CHECK(ksma_ta_emitted_bytes(0xffffffffu, TEX) == KSMA_TA_BAD, "emitted overflow");

    ksma_ta_budget_start(&b, 1000u, 0u);
    T_CHECK(ksma_ta_budget_fits(&b, 1000u) == 1, "fits exact");
    T_CHECK(ksma_ta_budget_fits(&b, 1001u) == 0, "does not fit");
    T_CHECK(ksma_ta_budget_fits(&b, KSMA_TA_BAD) == 0, "bad never fits");
    T_CHECK(b.left == 1000u, "fits leaves budget unchanged");

    /* Refund unused clip bytes when fewer vertices are emitted than worst case. */
    T_CHECK(ksma_ta_budget_charge_clip(&b, 500u, 3u, TEX) == 84u, "charge emitted bound");
    T_CHECK(b.left == 916u, "unused clip bytes kept");
    /* Clamp to clip_bytes when emitted bound exceeds clip_bytes. */
    T_CHECK(ksma_ta_budget_charge_clip(&b, 50u, 3u, TEX) == 50u, "clamp to clip_bytes");
    T_CHECK(b.left == 866u, "clamped charge subtracted");
    /* Zero emitted vertices charges nothing. */
    T_CHECK(ksma_ta_budget_charge_clip(&b, 300u, 0u, TEX) == 0u, "zero emitted charges zero");
    T_CHECK(b.left == 866u, "budget unchanged on zero emitted");
}

int main(void) {
    test_single_strips();
    test_long_strip_rates();
    test_lists();
    test_mesh();
    test_budget();
    test_budget_clip();
    return t_done("ta_bytes_test");
}
