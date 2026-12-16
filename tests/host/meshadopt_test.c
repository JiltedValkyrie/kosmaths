/* KOSMOS Maths tests: ksma_mesh_adopt, an indexed mesh over the caller's own arrays, on the host

   meshadopt_test.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   What is checked:
   - adopt fills the mesh as ksma_mesh_bake's indexed form does: the same counts, the same
     bounding sphere, and the same words sent, with no copy (the mesh points at the arrays)
   - words 6 and 7 of the records are the caller's: records with a pattern there and the same
     records with 0 there send the same words by the indexed C loop and by the clipping path
     (a mesh across the near plane, and a mesh in front forced down that path), and the pattern
     is unchanged afterwards
   - a sphere given by the caller is taken as given
   - ksma_mesh_set_clip: the clipped path sends the second header, and with the CPU cull no
     triangle that faces away is sent while every one that faces the eye still is
   - ksma_mesh_validate returns 0 for a good source and the code of the first fault otherwise
   - adopt refuses what bake refuses, and a misaligned array or a bad sphere, and then leaves
     the mesh as it was
*/

#include <ksma_mesh.h>
#include <ksma_project.h>

#include "ksma_test.h"

#define NEAR       1.0f
#define NV         60u
#define LIST_MAX   400u
#define OUT_WORDS  (8u * (KSMA_MESH_TRI_MOST * LIST_MAX + 8u))
#define BIG_BUDGET 0x7fffffu
#define WORD6      0xdeadbeefu
#define WORD7      0x0badf00du
#define ROUNDS     200u

static ksma_mesh_vtx_t mine[NV];            /* the caller's records, words 6 and 7 its own */
static ksma_mesh_vtx_t zeroed[NV];          /* the same records with 0 in words 6 and 7 */
static ksma_mesh_vtx_t baked_vtx[NV];
static uint16_t list[LIST_MAX] __attribute__((aligned(32)));
static uint16_t baked_list[LIST_MAX];
static uint32_t list_len;
static float xf[NV * 8u] __attribute__((aligned(32)));
static uint8_t codes[NV];
static uint32_t argb[NV];
static uint32_t out_a[OUT_WORDS] __attribute__((aligned(32)));
static uint32_t out_b[OUT_WORDS] __attribute__((aligned(32)));
static uint32_t hdr[KSMA_MESH_HDR_WORDS] __attribute__((aligned(32)));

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

/* Records spread over depths z_lo .. z_hi, and random strips over them. */
static void make_mesh(float z_lo, float z_hi) {
    uint32_t i;

    for (i = 0; i < NV; i++) {
        mine[i].x = t_frand(-2.0f, 2.0f);
        mine[i].y = t_frand(-1.5f, 1.5f);
        mine[i].z = t_frand(z_lo, z_hi);
        mine[i].u = t_frand(0.0f, 1.0f);
        mine[i].v = t_frand(0.0f, 1.0f);
        mine[i].argb = t_rand();
        mine[i].cmd = WORD6;
        mine[i].spare = WORD7;
        zeroed[i] = mine[i];
        zeroed[i].cmd = 0u;
        zeroed[i].spare = 0u;
    }
    list_len = 0;
    do {
        const uint32_t n = 3u + t_rand() % 12u;
        uint32_t k;

        list[list_len++] = (uint16_t)n;
        for (k = 0; k < n; k++) {
            list[list_len++] = (uint16_t)(t_rand() % NV);
        }
    } while (list_len + 16u < LIST_MAX && t_rand() % 5u != 0u);
}

static int pattern_kept(void) {
    uint32_t i;

    for (i = 0; i < NV; i++) {
        if (mine[i].cmd != WORD6 || mine[i].spare != WORD7) {
            return 0;
        }
    }
    return 1;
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

/* Draw by ksma_mesh_draw_to_ in RAM with `how`; returns the path, the words in *n. */
static int draw(const ksma_mesh_t *m, const ksma_mesh_view_t *v, int how, uint32_t *out,
                uint32_t *n) {
    const ksma_mesh_scratch_t s = { xf, codes, argb, NV };
    uintptr_t a = (uintptr_t)out;
    uint32_t budget = BIG_BUDGET;
    int path;

    path = ksma_mesh_draw_to_(m, v, &s, &a, 0, &budget, how);
    *n = (uint32_t)((a - (uintptr_t)out) / 4u);
    return path;
}

/* adopt against bake's indexed form, and the patterned records against the zeroed ones. */
static void check_round(const ksma_mesh_view_t *v, float z_lo, float z_hi, int how) {
    ksma_mesh_src_t s;
    static ksma_mesh_t a;   /* static: never read unset, even after a failed adopt */
    static ksma_mesh_t z;
    static ksma_mesh_t b;
    uintptr_t pa;
    uintptr_t pb;
    uint32_t na;
    uint32_t nb;
    int path_a;
    int path_b;

    make_mesh(z_lo, z_hi);
    s.vtx = zeroed;
    s.vtx_count = NV;
    s.strips = list;
    s.strips_len = list_len;
    T_CHECK(ksma_mesh_adopt(&a, mine, NV, list, list_len, hdr, NULL), "adopt");
    T_CHECK(ksma_mesh_adopt(&z, zeroed, NV, list, list_len, hdr, NULL), "adopt, zeroed");
    T_CHECK(ksma_mesh_bake(&b, baked_vtx, NV, baked_list, LIST_MAX, &s, KSMA_MESH_INDEXED, hdr),
            "bake");
    T_CHECK(a.vtx == mine && a.strips == list && a.form == KSMA_MESH_INDEXED, "no copy");
    T_CHECK(a.send_count == b.send_count && a.strip_count == b.strip_count
            && a.vtx_count == b.vtx_count && a.strips_len == b.strips_len, "counts as bake");
    T_CHECK(a.centre[0] == b.centre[0] && a.centre[1] == b.centre[1]
            && a.centre[2] == b.centre[2] && a.radius == b.radius, "sphere as bake");
    T_CHECK(a.hdr == (const uint32_t *)hdr && b.hdr == a.hdr && a.hdr_clip == NULL
            && a.flags == 0u, "the header is shared, not copied");

    pa = (uintptr_t)out_a;
    pb = (uintptr_t)out_b;
    ksma_mesh_send_c(&a, v, &pa, 0);
    ksma_mesh_send_c(&b, v, &pb, 0);
    T_CHECK(pa - (uintptr_t)out_a == pb - (uintptr_t)out_b
            && same(out_a, out_b, (uint32_t)((pa - (uintptr_t)out_a) / 4u)),
            "indexed send: the same words as bake's mesh");

    path_a = draw(&a, v, how, out_a, &na);
    path_b = draw(&z, v, how, out_b, &nb);
    T_CHECK(path_a == path_b && na == nb && same(out_a, out_b, na),
            "draw (path %d): words 6 and 7 change nothing", path_a);
    T_CHECK(pattern_kept(), "words 6 and 7 unchanged");
}

/* A sphere the caller gives is the mesh's sphere. */
static void check_given_sphere(void) {
    const float sphere[4] = { 1.0f, 2.0f, 30.0f, 50.0f };
    static ksma_mesh_t m;

    make_mesh(5.0f, 10.0f);
    T_CHECK(ksma_mesh_adopt(&m, mine, NV, list, list_len, hdr, sphere), "adopt with a sphere");
    T_CHECK(m.centre[0] == 1.0f && m.centre[1] == 2.0f && m.centre[2] == 30.0f
            && m.radius == 50.0f, "the sphere as given");
}

/* Each bad call returns 0 and leaves the mesh's bytes as they were. */
static void refused(const char *what, const ksma_mesh_vtx_t *vtx, uint32_t vtx_count,
                    const uint16_t *strips, uint32_t strips_len, const void *h,
                    const float *sphere) {
    ksma_mesh_t m;
    uint8_t *bytes = (uint8_t *)&m;
    uint32_t i;
    int kept = 1;

    for (i = 0; i < sizeof m; i++) {
        bytes[i] = 0x5au;
    }
    T_CHECK(!ksma_mesh_adopt(&m, vtx, vtx_count, strips, strips_len, h, sphere), "%s: refused",
            what);
    for (i = 0; i < sizeof m; i++) {
        kept &= bytes[i] == 0x5au;
    }
    T_CHECK(kept, "%s: the mesh is untouched", what);
}

static void check_refusals(void) {
    static uint16_t bad[8] __attribute__((aligned(32)));
    const float nan_bits = __builtin_nanf("");
    const float inf_bits = __builtin_inff();
    const float sphere_nan[4] = { 0.0f, nan_bits, 0.0f, 1.0f };
    const float sphere_inf[4] = { 0.0f, 0.0f, 0.0f, inf_bits };
    const float sphere_neg[4] = { 0.0f, 0.0f, 0.0f, -1.0f };
    const ksma_mesh_vtx_t *off_vtx = (const ksma_mesh_vtx_t *)(const void *)((uintptr_t)mine + 4u);
    const uint16_t *off_list = (const uint16_t *)(const void *)((uintptr_t)list + 1u);

    make_mesh(5.0f, 10.0f);
    refused("NULL mesh records", NULL, NV, list, list_len, hdr, NULL);
    refused("NULL strip list", mine, NV, NULL, list_len, hdr, NULL);
    refused("NULL header", mine, NV, list, list_len, NULL, NULL);
    refused("records off 32", off_vtx, NV - 1u, list, list_len, hdr, NULL);
    refused("strip list off 2", mine, NV, off_list, list_len - 1u, hdr, NULL);
    refused("header off 4", mine, NV, list, list_len, (const uint8_t *)hdr + 2, NULL);
    refused("no records", mine, 0u, list, list_len, hdr, NULL);
    refused("too many records", mine, KSMA_MESH_INDEX_MAX + 2u, list, list_len, hdr, NULL);
    refused("empty strip list", mine, NV, list, 0u, hdr, NULL);
    bad[0] = 2u;
    bad[1] = 0u;
    bad[2] = 1u;
    refused("a strip of two", mine, NV, bad, 3u, hdr, NULL);
    bad[0] = 3u;
    bad[1] = 0u;
    bad[2] = 1u;
    bad[3] = (uint16_t)NV;
    refused("an index past the records", mine, NV, bad, 4u, hdr, NULL);
    bad[3] = 2u;
    refused("a strip past the list's end", mine, NV, bad, 3u, hdr, NULL);
    refused("a sphere with a NaN", mine, NV, list, list_len, hdr, sphere_nan);
    refused("a sphere with an infinity", mine, NV, list, list_len, hdr, sphere_inf);
    refused("a sphere with a negative radius", mine, NV, list, list_len, hdr, sphere_neg);
    T_CHECK(pattern_kept(), "refusals: words 6 and 7 unchanged");
}

/* ksma_mesh_validate names the first fault, and a source it passes is one adopt and bake take. */
static void check_validate(void) {
    static uint16_t bad[8] __attribute__((aligned(32)));
    const ksma_mesh_vtx_t *off_vtx = (const ksma_mesh_vtx_t *)(const void *)((uintptr_t)mine + 4u);
    const uint16_t *off_list = (const uint16_t *)(const void *)((uintptr_t)list + 1u);

    make_mesh(5.0f, 10.0f);
    T_CHECK(ksma_mesh_validate(mine, NV, list, list_len) == KSMA_MESH_VALID, "validate: good");
    T_CHECK(ksma_mesh_validate(NULL, NV, list, list_len) == KSMA_MESH_ERR_NULL,
            "validate: NULL records");
    T_CHECK(ksma_mesh_validate(mine, NV, NULL, list_len) == KSMA_MESH_ERR_NULL,
            "validate: NULL list");
    T_CHECK(ksma_mesh_validate(off_vtx, NV - 1u, list, list_len) == KSMA_MESH_ERR_ALIGN,
            "validate: records off 32");
    T_CHECK(ksma_mesh_validate(mine, NV, off_list, list_len - 1u) == KSMA_MESH_ERR_ALIGN,
            "validate: list off 2");
    T_CHECK(ksma_mesh_validate(mine, 0u, list, list_len) == KSMA_MESH_ERR_VTX_COUNT,
            "validate: no records");
    T_CHECK(ksma_mesh_validate(mine, KSMA_MESH_INDEX_MAX + 2u, list, list_len)
            == KSMA_MESH_ERR_VTX_COUNT, "validate: too many records");
    T_CHECK(ksma_mesh_validate(mine, NV, list, 0u) == KSMA_MESH_ERR_LIST_EMPTY,
            "validate: empty list");
    bad[0] = 2u;
    bad[1] = 0u;
    bad[2] = 1u;
    T_CHECK(ksma_mesh_validate(mine, NV, bad, 3u) == KSMA_MESH_ERR_STRIP_SHORT,
            "validate: a strip of two");
    bad[0] = 3u;
    bad[3] = (uint16_t)NV;
    T_CHECK(ksma_mesh_validate(mine, NV, bad, 4u) == KSMA_MESH_ERR_INDEX,
            "validate: an index past the records");
    bad[3] = 2u;
    T_CHECK(ksma_mesh_validate(mine, NV, bad, 3u) == KSMA_MESH_ERR_STRIP_END,
            "validate: a strip past the list's end");
}

static int facing_of(const float *a, const float *b, const float *c, int *flat);

/* Counts the triangles of a drawn stream (a header, then vertices) that face the eye and that
   face away, each read as the tile accelerator reads it and turned back to view space; the
   triangles too flat to judge are not counted. */
static void count_facing(const ksma_mesh_view_t *v, const uint32_t *w, uint32_t words,
                         uint32_t *front, uint32_t *back) {
    const ksma_strips_vtx_t *o =
        (const ksma_strips_vtx_t *)(const void *)(w + KSMA_MESH_HDR_WORDS);
    const uint32_t n = (words - KSMA_MESH_HDR_WORDS) / 8u;
    uint32_t start = 0u;
    uint32_t i;

    for (i = 0u; i < n; i++) {
        if (i >= start + 2u) {
            const uint32_t j = i - start - 2u;
            const ksma_strips_vtx_t *p[3];
            float c[3][3];
            int flat;
            uint32_t k;

            p[0] = (j & 1u) ? &o[i - 1u] : &o[i - 2u];
            p[1] = (j & 1u) ? &o[i - 2u] : &o[i - 1u];
            p[2] = &o[i];
            for (k = 0u; k < 3u; k++) {
                c[k][2] = v->zs / p[k]->z;
                c[k][0] = (p[k]->x - v->cx) * c[k][2] / v->sx;
                c[k][1] = (v->cy - p[k]->y) * c[k][2] / v->sy;
            }
            if (facing_of(c[0], c[1], c[2], &flat) && !flat) {
                (*front)++;
            } else if (!flat) {
                (*back)++;
            }
        }
        if (o[i].flags == KSMA_MESH_VERTEX_EOL) {
            start = i + 1u;
        }
    }
}

/* The facing of (a, b, c) as the walk tests it; *flat set when it is too small to judge.
   An independent reference: the triple product written out by hand, not through
   ksma_strips_front_c or the library's own tests. */
static int facing_of(const float *a, const float *b, const float *c, int *flat) {
    const float nx = b[1] * c[2] - b[2] * c[1];
    const float ny = b[2] * c[0] - b[0] * c[2];
    const float nz = b[0] * c[1] - b[1] * c[0];
    const float d = nx * a[0] + ny * a[1] + nz * a[2];
    const float scale = (shz_fabsf(nx) + shz_fabsf(ny) + shz_fabsf(nz))
                        * (shz_fabsf(a[0]) + shz_fabsf(a[1]) + shz_fabsf(a[2]));

    *flat = shz_fabsf(d) <= 1.0e-3f * scale;
    return d > 0.0f;
}

/* ksma_mesh_set_clip: the clipping path sends hdr_clip (hdr when NULL), the fast path always
   hdr; with cpu_cull the clipping path sends no triangle that faces away, and every one that
   faces the eye still is. The fast path ignores the flag. */
static void check_set_clip(const ksma_mesh_view_t *v) {
    static uint32_t hdr_clip[KSMA_MESH_HDR_WORDS] __attribute__((aligned(32)));
    static ksma_mesh_t plain;
    static ksma_mesh_t culled;
    uint32_t back_off_total = 0u;
    uint32_t round;
    uint32_t i;

    for (i = 0u; i < KSMA_MESH_HDR_WORDS; i++) {
        hdr_clip[i] = 0x90000000u + i;
    }
    for (round = 0u; round < ROUNDS; round++) {
        uint32_t n_off;
        uint32_t n_on;
        uint32_t front_off = 0u;
        uint32_t back_off = 0u;
        uint32_t front_on = 0u;
        uint32_t back_on = 0u;

        make_mesh(5.0f, 10.0f);
        T_CHECK(ksma_mesh_adopt(&plain, mine, NV, list, list_len, hdr, NULL), "adopt plain");
        T_CHECK(ksma_mesh_adopt(&culled, mine, NV, list, list_len, hdr, NULL), "adopt culled");
        T_CHECK(ksma_mesh_set_clip(&culled, hdr_clip, 1), "set_clip");
        T_CHECK(culled.hdr_clip == hdr_clip
                && (culled.flags & KSMA_MESH_FLAG_CPU_CULL) && plain.flags == 0u,
                "set_clip sets the header and the flag");
        T_CHECK(draw(&plain, v, KSMA_MESH_DRAW_AUTO, out_a, &n_off) == KSMA_MESH_FAST
                && same(out_a, hdr, KSMA_MESH_HDR_WORDS), "fast path sends hdr");
        T_CHECK(draw(&culled, v, KSMA_MESH_DRAW_AUTO, out_b, &n_on) == KSMA_MESH_FAST
                && n_on == n_off && same(out_b, out_a, n_off),
                "fast path: the same words with hdr_clip and the cull set as without");
        T_CHECK(draw(&plain, v, KSMA_MESH_DRAW_FALLBACK, out_a, &n_off) == KSMA_MESH_CLIPPED
                && same(out_a, hdr, KSMA_MESH_HDR_WORDS), "clipped path sends hdr by default");
        T_CHECK(draw(&culled, v, KSMA_MESH_DRAW_FALLBACK, out_b, &n_on) == KSMA_MESH_CLIPPED
                && same(out_b, hdr_clip, KSMA_MESH_HDR_WORDS), "clipped path sends hdr_clip");
        count_facing(v, out_a, n_off, &front_off, &back_off);
        count_facing(v, out_b, n_on, &front_on, &back_on);
        T_CHECK(back_on == 0u, "cpu cull: no back face sent (%u)", (unsigned)back_on);
        T_CHECK(front_on == front_off, "cpu cull: every front face still sent (%u of %u)",
                (unsigned)front_on, (unsigned)front_off);
        back_off_total += back_off;
        T_CHECK(ksma_mesh_set_clip(&culled, NULL, 0), "set_clip back to none");
        T_CHECK(culled.hdr_clip == NULL && culled.flags == 0u, "set_clip back to none");
        /* a misaligned header is refused, in every build, and nothing changes */
        T_CHECK(!ksma_mesh_set_clip(&culled, (const uint8_t *)hdr_clip + 2, 1)
                && culled.hdr_clip == NULL && culled.flags == 0u,
                "set_clip refuses a misaligned header");
    }
    T_CHECK(back_off_total > 100u, "the meshes had back faces to cull (%u)",
            (unsigned)back_off_total);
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
    for (i = 0; i < ROUNDS; i++) {
        check_round(&view, 5.0f, 10.0f, KSMA_MESH_DRAW_AUTO);       /* the fast path */
        check_round(&view, 5.0f, 10.0f, KSMA_MESH_DRAW_FALLBACK);   /* in front, clipping path */
        check_round(&view, 0.25f, 6.0f, KSMA_MESH_DRAW_AUTO);       /* across the near plane */
    }
    check_given_sphere();
    check_refusals();
    check_validate();
    check_set_clip(&view);
    return t_done("meshadopt_test");
}
