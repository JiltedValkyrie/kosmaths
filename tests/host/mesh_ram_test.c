/* KOSMOS Maths tests: ksma_mesh_ram.h on the host (SH4ZAM's software back end)

   mesh_ram_test.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   What is checked:
   - the block: 32 bytes, aligned to 32; the word index of each vertex's position and carried
     words; n + 1 blocks for n vertices
   - the bake, from a baked ksma_mesh_t of both forms: positions, u, v and argb as the mesh
     sends them, oargb as given, w = 1.0f except a strip's last vertex (1.0f with its lowest
     bit set), the two positions past the end copies of the last with w = 1.0f, nothing written
     past n + 1 blocks; a capacity one block short and a mesh with no strips write nothing
   - the projection matrix ksma_meshr_proj, element by element
   - the sends, over 300 random meshes (up to 200 vertices, strips of 3 to 40) under random
     turned, stretched and moved matrices, each sent by ksma_mesh_send_c (FSRRA) and by
     ksma_meshr_send_ram after ksma_meshr_xmtrx_apply:
     - the command word, u, v, argb and oargb the same, word for word
     - x and y within 2^-16 (|x| + |cx| + 1) and the depth within 2^-18 of itself; the
       largest differences are printed
     - nothing written before the first record or after the last
     - the address handed back is the last record's
   - ksma_meshr_send_ram2 writes the same words into both buffers; ksma_meshr_send_c to the
     store queues toggles the address by 32 for every vertex and hands back the last
*/

#include <ksma_mesh_ram.h>
#include <ksma_mesh_ram_lit.h>

#include "ksma_test.h"

#define SRC_MAX   200u
#define LIST_MAX  900u
#define SEND_MAX  1000u
#define RANDOM_N  300u
#define GUARD     0xa5a5a5a5u

static ksma_mesh_vtx_t src_vtx[SRC_MAX];
static uint16_t src_list[LIST_MAX];
static uint32_t list_len;
static uint32_t send_count;

static ksma_mesh_vtx_t mesh_vtx[SEND_MAX];
static uint16_t mesh_list[LIST_MAX];
static ksma_meshr_blk_t stream[SEND_MAX + 2u];
static uint32_t hdr[KSMA_MESH_HDR_WORDS] __attribute__((aligned(32)));

/* Output: one guard record before and after the records. */
static ksma_meshr_blk_t want_out[SEND_MAX + 2u];
static ksma_meshr_blk_t got_out[SEND_MAX + 2u];
static ksma_meshr_blk_t got_b[SEND_MAX + 2u];

static double worst_xy;
static double worst_depth;

static void random_source(uint32_t nv) {
    uint32_t i;

    for (i = 0; i < nv; i++) {
        src_vtx[i].x = t_frand(-3.0f, 3.0f);
        src_vtx[i].y = t_frand(-3.0f, 3.0f);
        src_vtx[i].z = t_frand(-3.0f, 3.0f);
        src_vtx[i].u = t_frand(0.0f, 1.0f);
        src_vtx[i].v = t_frand(0.0f, 1.0f);
        src_vtx[i].argb = t_rand();
        src_vtx[i].cmd = 0u;
        src_vtx[i].spare = 0u;
    }
}

static void add_strip(uint32_t n, uint32_t nv) {
    uint32_t i;

    src_list[list_len++] = (uint16_t)n;
    for (i = 0; i < n; i++) {
        src_list[list_len++] = (uint16_t)(t_rand() % nv);
    }
    send_count += n;
}

static int bake_mesh(ksma_mesh_t *m, uint32_t nv, uint32_t form) {
    ksma_mesh_src_t s;

    s.vtx = src_vtx;
    s.vtx_count = nv;
    s.strips = src_list;
    s.strips_len = list_len;
    return ksma_mesh_bake(m, mesh_vtx, SEND_MAX, mesh_list, LIST_MAX, &s, form, hdr);
}

/* A turn by a and b, a stretch of 0.5 to 2 per axis and a move to depth 20 to 60. */
static void random_matrix(shz_mat4x4_t *m) {
    const double a = t_frand(-3.1f, 3.1f);
    const double b = t_frand(-3.1f, 3.1f);
    const double r[3][3] = {
        { cos(a), -sin(a) * cos(b), sin(a) * sin(b) },
        { sin(a), cos(a) * cos(b), -cos(a) * sin(b) },
        { 0.0, sin(b), cos(b) },
    };
    unsigned i;
    unsigned j;

    for (j = 0; j < 3u; j++) {
        const double s = t_frand(0.5f, 2.0f);

        for (i = 0; i < 3u; i++) {
            m->elem[j * 4u + i] = (float)(r[i][j] * s);
        }
        m->elem[j * 4u + 3u] = 0.0f;
    }
    m->elem[12] = t_frand(-20.0f, 20.0f);
    m->elem[13] = t_frand(-20.0f, 20.0f);
    m->elem[14] = t_frand(20.0f, 60.0f);
    m->elem[15] = 1.0f;
}

static ksma_mesh_view_t random_view(void) {
    static const ksma_mesh_view_t zero;
    ksma_mesh_view_t v = zero;

    v.sx = t_frand(200.0f, 600.0f);
    v.sy = v.sx;
    v.cx = 320.0f;
    v.cy = 240.0f;
    v.zs = t_frand(0.5f, 2.0f);
    v.oargb = t_rand();
    return v;
}

static void fill(ksma_meshr_blk_t *b, uint32_t blocks) {
    uint32_t i;
    uint32_t k;

    for (i = 0; i < blocks; i++) {
        for (k = 0; k < 8u; k++) {
            b[i].w[k] = GUARD;
        }
    }
}

static int is_guard(const ksma_meshr_blk_t *b) {
    uint32_t k;

    for (k = 0; k < 8u; k++) {
        if (b->w[k] != GUARD) {
            return 0;
        }
    }
    return 1;
}

static void test_layout(void) {
    T_CHECK(sizeof(ksma_meshr_blk_t) == 32u, "block size %u", (unsigned)sizeof(ksma_meshr_blk_t));
    T_CHECK(__alignof__(ksma_meshr_blk_t) == 32u, "block alignment");
    T_CHECK(ksma_meshr_blocks(0) == 0u && ksma_meshr_blocks(1) == 2u
            && ksma_meshr_blocks(100) == 101u, "block counts");
    T_CHECK(ksma_meshr_pos_at(0) == 0u && ksma_meshr_pos_at(1) == 4u
            && ksma_meshr_pos_at(2) == 12u && ksma_meshr_pos_at(5) == 36u, "position words");
    T_CHECK(ksma_meshr_attr_at(0) == 8u && ksma_meshr_attr_at(3) == 32u, "carried words");
}

/* The non-zero elements of ksma_meshr_proj's matrix, as indices into elem. */
#define PROJ_X_SCALE  1u
#define PROJ_Y_SCALE  6u
#define PROJ_X_CENTRE 9u
#define PROJ_Y_CENTRE 10u
#define PROJ_W_FROM_Z 11u

static void test_proj(void) {
    const ksma_mesh_view_t v = random_view();
    shz_mat4x4_t p;
    const float k = 1.0f / v.zs;
    unsigned i;
    int bad = 0;

    ksma_meshr_proj(&p, &v);
    for (i = 0; i < 16u; i++) {
        float want = 0.0f;

        switch (i) {
        case PROJ_X_SCALE:
            want = v.sx * shz_invf(v.zs);
            break;
        case PROJ_X_CENTRE:
            want = v.cx * shz_invf(v.zs);
            break;
        case PROJ_Y_SCALE:
            want = -v.sy * shz_invf(v.zs);
            break;
        case PROJ_Y_CENTRE:
            want = v.cy * shz_invf(v.zs);
            break;
        case PROJ_W_FROM_Z:
            want = shz_invf(v.zs);
            break;
        default:
            break;
        }
        bad |= t_bits(p.elem[i]) != t_bits(want);
    }
    T_CHECK(!bad, "projection matrix");
    T_CHECK(fabsf(p.elem[11] - k) <= k * 1e-6f, "projection depth row");
}

/* The bake's words against the mesh's records, vertex by vertex in send order. */
static void check_bake(const ksma_mesh_t *m, uint32_t oargb, const char *what) {
    const uint32_t n = m->send_count;
    const uint32_t *w = &stream[0].w[0];
    const uint16_t *list = m->strips;
    const uint16_t *end = list + m->strips_len;
    uint32_t i = 0u;
    int bad = 0;

    while (list < end && !bad) {
        const uint32_t c = *list++;
        uint32_t k;

        for (k = 0; k < c && !bad; k++) {
            const ksma_mesh_vtx_t *r = &m->vtx[list[k]];
            const uint32_t *p = &w[ksma_meshr_pos_at(i)];
            const uint32_t *a = &w[ksma_meshr_attr_at(i)];
            const uint32_t wv = k + 1u == c ? KSMA_MESHR_W_EOL : KSMA_MESHR_W;

            bad = p[0] != t_bits(r->x) || p[1] != t_bits(r->y) || p[2] != t_bits(r->z)
                  || p[3] != wv || a[0] != t_bits(r->u) || a[1] != t_bits(r->v)
                  || a[2] != r->argb || a[3] != oargb;
            T_CHECK(!bad, "%s: bake, vertex %u", what, (unsigned)i);
            i++;
        }
        list += c;
    }
    for (i = n; i < n + 2u && !bad; i++) {
        const uint32_t *p = &w[ksma_meshr_pos_at(i)];
        const uint32_t *l = &w[ksma_meshr_pos_at(n - 1u)];

        bad = p[0] != l[0] || p[1] != l[1] || p[2] != l[2] || p[3] != KSMA_MESHR_W;
        T_CHECK(!bad, "%s: bake, pad position %u", what, (unsigned)i);
    }
    T_CHECK(is_guard(&stream[n + 1u]), "%s: bake writes past n + 1 blocks", what);
}

static void compare(uint32_t n, const ksma_mesh_view_t *v, const char *what) {
    uint32_t i;
    int bad = 0;

    T_CHECK(is_guard(&got_out[0]) && is_guard(&got_out[n + 1u]), "%s: guard records", what);
    for (i = 1; i <= n && !bad; i++) {
        const uint32_t *g = got_out[i].w;
        const uint32_t *r = want_out[i].w;
        const double gx = t_float(g[1]);
        const double rx = t_float(r[1]);
        const double gy = t_float(g[2]);
        const double ry = t_float(r[2]);
        const double gd = t_float(g[3]);
        const double rd = t_float(r[3]);
        const double ex = fabs(gx - rx);
        const double ey = fabs(gy - ry);
        const double ed = fabs(gd - rd) / rd;
        const double bx = ldexp(fabs(rx) + fabs(v->cx) + 1.0, -16);
        const double by = ldexp(fabs(ry) + fabs(v->cy) + 1.0, -16);

        worst_xy = fmax(worst_xy, fmax(ex, ey));
        worst_depth = fmax(worst_depth, ed);
        bad = g[0] != r[0] || g[4] != r[4] || g[5] != r[5] || g[6] != r[6] || g[7] != r[7];
        T_CHECK(!bad, "%s: vertex %u carried words %08x %08x %08x %08x %08x, want %08x %08x "
                "%08x %08x %08x", what, (unsigned)(i - 1u), (unsigned)g[0], (unsigned)g[4],
                (unsigned)g[5], (unsigned)g[6], (unsigned)g[7], (unsigned)r[0], (unsigned)r[4],
                (unsigned)r[5], (unsigned)r[6], (unsigned)r[7]);
        if (!bad) {
            bad = !(ex <= bx) || !(ey <= by) || !(ed <= ldexp(1.0, -18));
            T_CHECK(!bad, "%s: vertex %u x %.6f y %.6f d %.9g, want %.6f %.6f %.9g", what,
                    (unsigned)(i - 1u), gx, gy, gd, rx, ry, rd);
        }
    }
}

static void check_send(uint32_t nv, uint32_t form, const char *what) {
    ksma_mesh_t m;
    shz_mat4x4_t mv;
    const ksma_mesh_view_t v = random_view();
    uintptr_t a;
    uintptr_t b;
    uint32_t n;
    uint32_t i;
    char label[96];

    snprintf(label, sizeof label, "%s, %s", what, form == KSMA_MESH_INDEXED ? "indexed" : "strips");
    T_CHECK(bake_mesh(&m, nv, form), "%s: ksma_mesh_bake", label);
    fill(stream, SEND_MAX + 2u);
    n = ksma_meshr_bake(stream, SEND_MAX + 1u, &m, v.oargb);
    T_CHECK(n == send_count, "%s: bake gave %u of %u", label, (unsigned)n, (unsigned)send_count);
    if (n != send_count) {
        return;
    }
    check_bake(&m, v.oargb, label);

    random_matrix(&mv);
    fill(want_out, n + 2u);
    shz_xmtrx_load_4x4(&mv);
    a = (uintptr_t)&want_out[1];
    ksma_mesh_send_c(&m, &v, &a, 0);

    fill(got_out, n + 2u);
    shz_xmtrx_load_4x4(&mv);
    ksma_meshr_xmtrx_apply(&v);
    a = (uintptr_t)&got_out[0];
    ksma_meshr_send_ram(stream, n, &a);
    T_CHECK(a == (uintptr_t)&got_out[n], "%s: handed back the last record", label);
    compare(n, &v, label);

    fill(got_out, n + 2u);
    fill(got_b, n + 2u);
    a = (uintptr_t)&got_out[0];
    b = (uintptr_t)&got_b[0];
    ksma_meshr_send_ram2(stream, n, &a, &b);
    T_CHECK(a == (uintptr_t)&got_out[n] && b == (uintptr_t)&got_b[n], "%s: two buffers, "
            "handed back the last records", label);
    for (i = 0; i < (n + 2u) * 8u; i++) {
        if (got_out[i / 8u].w[i % 8u] != got_b[i / 8u].w[i % 8u]) {
            break;
        }
    }
    T_CHECK(i == (n + 2u) * 8u, "%s: two buffers differ at word %u", label, (unsigned)i);
    compare(n, &v, label);
}

/* To the store queues the C form toggles the address and hands back the last; here the two
   queues are two records of a host buffer. */
static void test_ring(void) {
    static ksma_meshr_blk_t q[2] __attribute__((aligned(64)));
    ksma_mesh_t m;
    const ksma_mesh_view_t v = random_view();
    shz_mat4x4_t mv;
    uintptr_t a = (uintptr_t)&q[0];
    uint32_t n;

    random_source(10u);
    list_len = 0u;
    send_count = 0u;
    add_strip(5u, 10u);
    T_CHECK(bake_mesh(&m, 10u, KSMA_MESH_STRIPS), "ring: ksma_mesh_bake");
    n = ksma_meshr_bake(stream, SEND_MAX + 1u, &m, v.oargb);
    random_matrix(&mv);
    shz_xmtrx_load_4x4(&mv);
    ksma_meshr_xmtrx_apply(&v);
    ksma_meshr_send_c(stream, n, &a, KSMA_MESHR_RING);
    T_CHECK(a == (uintptr_t)&q[1], "ring: five vertices end in the other queue");
    T_CHECK(q[1].w[0] == KSMA_MESH_VERTEX_EOL && q[0].w[0] == KSMA_MESH_VERTEX,
            "ring: the strip's last vertex ends it");
}

static void test_refusals(void) {
    ksma_mesh_t m;
    ksma_mesh_t empty;
    uint32_t n;

    random_source(20u);
    list_len = 0u;
    send_count = 0u;
    add_strip(7u, 20u);
    add_strip(4u, 20u);
    T_CHECK(bake_mesh(&m, 20u, KSMA_MESH_INDEXED), "refusals: ksma_mesh_bake");
    fill(stream, SEND_MAX + 2u);
    n = ksma_meshr_bake(stream, ksma_meshr_blocks(send_count) - 1u, &m, 0u);
    T_CHECK(n == 0u && is_guard(&stream[0]), "a capacity one block short writes nothing");
    empty = m;
    empty.strip_count = 0u;
    n = ksma_meshr_bake(stream, SEND_MAX + 1u, &empty, 0u);
    T_CHECK(n == 0u && is_guard(&stream[0]), "a mesh with no strips writes nothing");
    n = ksma_meshr_bake(stream, ksma_meshr_blocks(send_count), &m, 0u);
    T_CHECK(n == send_count && is_guard(&stream[n + 1u]), "exactly n + 1 blocks is enough");
}

/* ---- ksma_mesh_ram_lit.h ---- */

static float normals[SEND_MAX][4] __attribute__((aligned(8)));
static uint32_t lit_stream[10u * (SEND_MAX + 1u)] __attribute__((aligned(32)));
static double worst_light;

static void random_normals(uint32_t nv) {
    uint32_t i;

    for (i = 0; i < nv; i++) {
        double x = t_frand(-1.0f, 1.0f);
        double y = t_frand(-1.0f, 1.0f);
        double z = t_frand(-1.0f, 1.0f);
        const double len = sqrt(x * x + y * y + z * z) + 1e-9;

        normals[i][0] = (float)(x / len);
        normals[i][1] = (float)(y / len);
        normals[i][2] = (float)(z / len);
        normals[i][3] = 0.0f;
    }
}

/* The lit stream's words against ksma_mesh_send_lit in its intensity form, same matrix. */
static void check_lit(uint32_t nv, const char *what) {
    ksma_mesh_t m;
    shz_mat4x4_t mv;
    shz_mat4x4_t screen;
    ksma_mesh_view_t v = random_view();
    ksma_mesh_light_t light;
    const float dir_raw[3] = { t_frand(-1.0f, 1.0f), t_frand(-1.0f, 1.0f), 0.5f };
    const double len = sqrt((double)dir_raw[0] * dir_raw[0] + (double)dir_raw[1] * dir_raw[1]
                            + 0.25);
    const float dir[3] = { (float)(dir_raw[0] / len), (float)(dir_raw[1] / len),
                           (float)(0.5 / len) };
    uintptr_t a;
    uint32_t n;
    uint32_t i;
    int bad = 0;

    v.oargb = 0u;   /* the lit loop sends 0 as the offset intensity */
    ksma_mesh_light_make(&light, dir, t_frand(0.2f, 0.8f), t_frand(0.0f, 0.2f));
    T_CHECK(bake_mesh(&m, nv, KSMA_MESH_STRIPS), "%s: ksma_mesh_bake", what);
    random_normals(m.vtx_count);   /* one for each record of the strip-ordered mesh */
    n = ksma_meshr_lit_bake(lit_stream, (uint32_t)(sizeof lit_stream / 4u), &m,
                            (const float (*)[4])normals);
    T_CHECK(n == send_count, "%s: lit bake gave %u", what, (unsigned)n);
    if (n != send_count) {
        return;
    }
    /* the lit stream bakes each record's own normal; ksma_mesh_send_lit takes one per record
       of the strip-ordered mesh, which is in send order: gather them */
    {
        static float rec_n[SEND_MAX][4] __attribute__((aligned(8)));
        const uint16_t *list = m.strips;
        uint32_t at = 0u;
        uint32_t s;

        for (s = 0; s < m.strip_count; s++) {
            const uint32_t c = *list++;
            uint32_t k;

            for (k = 0; k < c; k++) {
                const uint32_t *q = &lit_stream[ksma_meshr_lit_nrm_at(at)];

                rec_n[at][0] = t_float(q[2]);   /* the stream holds 0 nz nx ny */
                rec_n[at][1] = t_float(q[3]);
                rec_n[at][2] = t_float(q[1]);
                rec_n[at][3] = 0.0f;
                at++;
            }
            list += c;
        }
        random_matrix(&mv);
        ksma_screen_matrix(&screen, &v);
        fill(want_out, n + 2u);
        shz_xmtrx_load_apply_4x4(&screen, &mv);
        a = (uintptr_t)&want_out[1];
        ksma_mesh_send_lit(&m, &v, (const float (*)[4])rec_n, &light, KSMA_MESH_LIT_INTENSITY,
                           &a, 0);
    }
    fill(got_out, n + 2u);
    shz_xmtrx_load_4x4(&mv);
    ksma_meshr_xmtrx_apply(&v);
    a = (uintptr_t)&got_out[0];
    ksma_meshr_lit_send_ram(lit_stream, n, &light, &a);
    T_CHECK(a == (uintptr_t)&got_out[n], "%s: lit, handed back the last record", what);
    for (i = 1; i <= n && !bad; i++) {
        const uint32_t *g = got_out[i].w;
        const uint32_t *r = want_out[i].w;
        const double gs = t_float(g[6]);
        const double rs = t_float(r[6]);

        worst_light = fmax(worst_light, fabs(gs - rs));
        bad = !(fabs(gs - rs) <= ldexp(1.0, -20));
        T_CHECK(!bad, "%s: lit vertex %u intensity %.9g, want %.9g", what, (unsigned)(i - 1u),
                gs, rs);
    }
    /* the intensity checked, the rest as the unlit words */
    for (i = 1; i <= n; i++) {
        got_out[i].w[6] = want_out[i].w[6];
    }
    compare(n, &v, what);
}

int main(void) {
    uint32_t i;
    char what[64];

    test_layout();
    test_proj();
    test_ring();
    test_refusals();
    for (i = 0; i < RANDOM_N; i++) {
        const uint32_t nv = 1u + t_rand() % SRC_MAX;

        random_source(nv);
        list_len = 0u;
        send_count = 0u;
        do {
            add_strip(3u + t_rand() % 38u, nv);
        } while (list_len + 41u < LIST_MAX && send_count + 40u < SEND_MAX
                 && t_rand() % 6u != 0u);
        snprintf(what, sizeof what, "mesh %u (%u sent)", (unsigned)i, (unsigned)send_count);
        check_send(nv, KSMA_MESH_STRIPS, what);
        check_send(nv, KSMA_MESH_INDEXED, what);
        check_lit(nv, what);
    }
    printf("largest difference from ksma_mesh_send_c: x or y %.3g pixels, depth %.3g of itself\n",
           worst_xy, worst_depth);
    printf("largest intensity difference from ksma_mesh_send_lit: %.3g\n", worst_light);
    return t_done("mesh_ram_test");
}
