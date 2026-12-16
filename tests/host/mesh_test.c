/* KOSMOS Maths tests: ksma_mesh.h on the host (SH4ZAM's software back end)

   mesh_test.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   What is checked:
   - the record's layout: 32 bytes, aligned to 32, u at word 3, argb at word 5, the command at
     word 6; ksma_project_vertices reads the baked records at a stride of 32 and carries u and v
     into its words 3 and 4 and copies argb into its word array
   - the strip form: the records in send order, the end-of-strip command exactly on each strip's
     last record and the plain command on every other, the spare word 0, a strip list that
     counts the records in order, the send and strip counts
   - the indexed form: each vertex once in source order, the strip list as the source has it
   - the header copied word for word, the mesh pointing at the caller's arrays
   - every vertex inside the bounding sphere, measured in double; one vertex alone; a mesh far
     from the origin
   - refusals, with nothing written: a strip of 2, an index past the last vertex, a count past
     the list's end, an empty list, a capacity one short, an unknown form, a NULL pointer
   - no write past the sizes ksma_mesh_bake_size gives (guard records and entries)
   - the sphere test: the plane factors; spheres on, just inside and just outside the near,
     far, side and guard planes; a sphere touching the near plane or a guard plane is never
     FAST; a NaN centre is CLIPPED
   - a sweep of random turned, stretched (before or after the turn) and moved matrices,
     checked in double: FAST only when
     the sphere is wholly past the near plane and inside both guard pairs, CULLED only when it
     is wholly outside one plane; XMTRX bit for bit the same after every call
   - ksma_mesh_xmtrx_scale never below the true stretch and at most sqrt(3) above it, for a
     stretch before and after a turn, and for a stretch after a 45 degree turn whose columns
     are shorter than its stretch; scale 0 never culls or sends fast a sphere that the true
     stretch clips
   - the send loops, over 300 random meshes (up to 200 vertices, strips of 3 to 40) under
     random matrices: in the FSRRA build both forms give, word for word, what
     ksma_project_vertices_c and ksma_strips_capture send for the same mesh; ksma_mesh_send_c
     sends the FSRRA words by default; to the store queues, the address toggles by 32 and the
     last two vertices sit in the two halves
   - the FDIV build: each x, y and depth within the bound in ksma_mesh.h of the exact
     projection, the other words the same as FSRRA's, both forms the same; the reciprocal
     correctly rounded over 200000 positive floats. The largest difference from the FSRRA
     words is printed; the host's FSRRA is SH4ZAM's software model, so the console's number
     comes from the SH-4 steps
   - ksma_mesh_draw, over 300 random meshes of both forms, each placed well in front, across
     the near plane, across a guard plane (twice: some vertices past it, then whole triangles),
     behind the eye and past far:
     - CULLED sends nothing and keeps the budget
     - FAST sends the header, then the fast path's words, and takes send_count off the budget;
       forced down the clipping path (KSMA_MESH_DRAW_FALLBACK) the same mesh sends the same
       words
     - CLIPPED sends the header, then what the clipping path built from its parts sends
       (projection with the guard slopes, walk, near clip); every vertex in front of near; the
       budget drops by the vertices sent, never more than ksma_mesh_fallback_need
     - NO_ROOM one vertex short of each path's need writes nothing and keeps the budget and
       the address; exactly the need is enough
     - the fast path to the store queues: the address toggles once for the header and once
       per vertex
*/

#include <ksma_mesh.h>
#include <ksma_project.h>

#include "ksma_test.h"

#define SRC_N     12
#define LIST_N    23
#define CAP_V     40
#define CAP_S     32
#define GUARD     0xa5a5a5a5u
#define GUARD16   0xa5a5u

static ksma_mesh_vtx_t src_vtx[SRC_N];
static ksma_mesh_vtx_t out_vtx[CAP_V + 1];
static uint16_t out_strips[CAP_S + 1];
static uint32_t hdr[KSMA_MESH_HDR_WORDS];

/* A 4 x 3 grid of vertices: two row strips of 8 and one of 4 that shares vertices with them. */
static const uint16_t src_list[LIST_N] = {
    8, 0, 4, 1, 5, 2, 6, 3, 7,
    8, 4, 8, 5, 9, 6, 10, 7, 11,
    4, 0, 1, 4, 5,
};

static void make_source(float ox, float oy, float oz) {
    unsigned i;

    for (i = 0; i < SRC_N; i++) {
        src_vtx[i].x = ox + (float)(i % 4u) * 0.5f;
        src_vtx[i].y = oy + (float)(i / 4u) * 0.75f;
        src_vtx[i].z = oz + (float)i * 0.125f;
        src_vtx[i].u = (float)i * 0.25f;
        src_vtx[i].v = 1.0f - (float)i * 0.0625f;
        src_vtx[i].argb = 0xff000000u | (i * 0x010203u);
        src_vtx[i].cmd = 0x12345678u;     /* not read by the bake */
        src_vtx[i].spare = 0x9abcdef0u;
    }
    for (i = 0; i < KSMA_MESH_HDR_WORDS; i++) {
        hdr[i] = 0x80840000u + i;
    }
}

static ksma_mesh_src_t source(const uint16_t *list, uint32_t len) {
    ksma_mesh_src_t s;

    s.vtx = src_vtx;
    s.vtx_count = SRC_N;
    s.strips = list;
    s.strips_len = len;
    return s;
}

static void fill_guards(void) {
    unsigned i;
    uint32_t *w = (uint32_t *)out_vtx;

    for (i = 0; i < (CAP_V + 1u) * 8u; i++) {
        w[i] = GUARD;
    }
    for (i = 0; i < CAP_S + 1u; i++) {
        out_strips[i] = GUARD16;
    }
}

static int record_is_guard(unsigned i) {
    const uint32_t *w = (const uint32_t *)&out_vtx[i];
    unsigned k;

    for (k = 0; k < 8u; k++) {
        if (w[k] != GUARD) {
            return 0;
        }
    }
    return 1;
}

static int same_vertex(const ksma_mesh_vtx_t *a, const ksma_mesh_vtx_t *b) {
    return t_bits(a->x) == t_bits(b->x) && t_bits(a->y) == t_bits(b->y)
        && t_bits(a->z) == t_bits(b->z) && t_bits(a->u) == t_bits(b->u)
        && t_bits(a->v) == t_bits(b->v) && a->argb == b->argb;
}

static void check_sphere(const ksma_mesh_t *m) {
    uint32_t i;

    for (i = 0; i < m->vtx_count; i++) {
        const double dx = (double)m->vtx[i].x - (double)m->centre[0];
        const double dy = (double)m->vtx[i].y - (double)m->centre[1];
        const double dz = (double)m->vtx[i].z - (double)m->centre[2];

        T_CHECK(sqrt(dx * dx + dy * dy + dz * dz) <= (double)m->radius,
                "vertex %u outside the sphere", (unsigned)i);
    }
}

static void check_layout(void) {
    T_CHECK(sizeof(ksma_mesh_vtx_t) == 32u, "record size");
    T_CHECK(__alignof__(ksma_mesh_vtx_t) == 32u, "record alignment");
    T_CHECK(offsetof(ksma_mesh_vtx_t, x) == 0u && offsetof(ksma_mesh_vtx_t, u) == 12u
            && offsetof(ksma_mesh_vtx_t, v) == 16u && offsetof(ksma_mesh_vtx_t, argb) == 20u
            && offsetof(ksma_mesh_vtx_t, cmd) == 24u, "record field offsets");
    T_CHECK(KSMA_IS_ALIGNED(out_vtx, 32), "a record array lands on 32");
    T_CHECK(sizeof(ksma_mesh_hdr_t) == 32u && __alignof__(ksma_mesh_hdr_t) == 32u, "header");
}

static void check_strips_form(void) {
    const ksma_mesh_src_t s = source(src_list, LIST_N);
    ksma_mesh_t m;
    uint32_t nv = 0;
    uint32_t ns = 0;
    uint32_t at = 0;
    uint32_t rec = 0;
    unsigned i;

    T_CHECK(ksma_mesh_bake_size(&s, KSMA_MESH_STRIPS, &nv, &ns) && nv == 20u && ns == LIST_N,
            "strip form sizes: %u records, %u entries", (unsigned)nv, (unsigned)ns);
    fill_guards();
    T_CHECK(ksma_mesh_bake(&m, out_vtx, nv, out_strips, ns, &s, KSMA_MESH_STRIPS, hdr),
            "strip form bakes");
    T_CHECK(m.vtx == out_vtx && m.strips == out_strips && m.vtx_count == 20u
            && m.strips_len == LIST_N && m.send_count == 20u && m.strip_count == 3u
            && m.form == KSMA_MESH_STRIPS, "strip form mesh fields");
    while (at < LIST_N) {
        const uint32_t n = src_list[at];
        uint32_t k;

        T_CHECK(out_strips[at] == n, "strip count at %u", (unsigned)at);
        for (k = 1; k <= n; k++) {
            const ksma_mesh_vtx_t *r = &out_vtx[rec];
            const uint32_t want = k == n ? KSMA_MESH_VERTEX_EOL : KSMA_MESH_VERTEX;

            T_CHECK(out_strips[at + k] == rec, "strip list counts records in order");
            T_CHECK(same_vertex(r, &src_vtx[src_list[at + k]]), "record %u", (unsigned)rec);
            T_CHECK(r->cmd == want, "record %u command %08x", (unsigned)rec, (unsigned)r->cmd);
            T_CHECK(r->spare == 0u, "record %u spare", (unsigned)rec);
            rec++;
        }
        at += n + 1u;
    }
    T_CHECK(record_is_guard(nv) && out_strips[ns] == GUARD16, "nothing past the sizes");
    for (i = 0; i < KSMA_MESH_HDR_WORDS; i++) {
        T_CHECK(m.hdr[i] == hdr[i], "header word %u", i);
    }
    check_sphere(&m);
}

static void check_indexed_form(void) {
    const ksma_mesh_src_t s = source(src_list, LIST_N);
    ksma_mesh_t m;
    uint32_t nv = 0;
    uint32_t ns = 0;
    unsigned i;

    T_CHECK(ksma_mesh_bake_size(&s, KSMA_MESH_INDEXED, &nv, &ns) && nv == SRC_N
            && ns == LIST_N, "indexed sizes");
    fill_guards();
    T_CHECK(ksma_mesh_bake(&m, out_vtx, nv, out_strips, ns, &s, KSMA_MESH_INDEXED, hdr),
            "indexed form bakes");
    T_CHECK(m.vtx_count == SRC_N && m.send_count == 20u && m.strip_count == 3u
            && m.form == KSMA_MESH_INDEXED, "indexed mesh fields");
    for (i = 0; i < SRC_N; i++) {
        T_CHECK(same_vertex(&out_vtx[i], &src_vtx[i]) && out_vtx[i].spare == 0u,
                "indexed record %u", i);
    }
    for (i = 0; i < LIST_N; i++) {
        T_CHECK(out_strips[i] == src_list[i], "indexed list entry %u", i);
    }
    T_CHECK(record_is_guard(nv) && out_strips[ns] == GUARD16, "nothing past the sizes");
    check_sphere(&m);
}

/* The baked records read by ksma_project_vertices at a stride of 32: u and v carried into its
   words 3 and 4, argb copied into its word array. */
static void check_project_reads_records(void) {
    static float proj[20 * 8] __attribute__((aligned(32)));
    static uint8_t codes[20];
    static uint32_t words[20];
    const ksma_mesh_src_t s = source(src_list, LIST_N);
    ksma_view4_t view;
    ksma_mesh_t m = { 0 };
    unsigned i;

    view.y_hi = 1.0f;
    view.y_lo = -1.0f;
    view.x_hi = 1.0f;
    view.x_lo = -1.0f;
    view.depth_base = 0.0f;
    view.centre_y = 240.0f;
    view.centre_x = 320.0f;
    view.near_z = 0.1f;
    view.focal = 400.0f;
    view.depth_scale = 1.0f;
    make_source(-1.0f, -1.0f, 5.0f);
    T_CHECK(ksma_mesh_bake(&m, out_vtx, CAP_V, out_strips, CAP_S, &s, KSMA_MESH_STRIPS, hdr),
            "bake for the projection");
    shz_xmtrx_init_identity();
    T_CHECK(ksma_project_vertices_c(proj, codes, words, m.vtx, sizeof(ksma_mesh_vtx_t),
                                    m.vtx_count, &view, 1, 0) == m.vtx_count,
            "every record projected");
    for (i = 0; i < m.vtx_count; i++) {
        T_CHECK(t_bits(proj[8 * i + 3]) == t_bits(m.vtx[i].u)
                && t_bits(proj[8 * i + 4]) == t_bits(m.vtx[i].v), "u, v carried, record %u", i);
        T_CHECK(words[i] == m.vtx[i].argb, "argb copied out, record %u", i);
    }
}

static void check_spheres(void) {
    static const uint16_t one[4] = { 3, 0, 0, 0 };
    ksma_mesh_src_t s;
    ksma_mesh_t m;

    make_source(1000.0f, -2000.0f, 3000.0f);
    s = source(src_list, LIST_N);
    T_CHECK(ksma_mesh_bake(&m, out_vtx, CAP_V, out_strips, CAP_S, &s, KSMA_MESH_STRIPS, hdr),
            "far mesh bakes");
    check_sphere(&m);
    s = source(one, 4);
    T_CHECK(ksma_mesh_bake(&m, out_vtx, CAP_V, out_strips, CAP_S, &s, KSMA_MESH_INDEXED, hdr),
            "one-point strip bakes");
    check_sphere(&m);
    T_CHECK(m.radius > 0.0f, "one-point sphere has a radius");
    make_source(0.0f, 0.0f, 0.0f);
}

/* A bake that must be refused leaves the mesh and the arrays as they were. */
static void refused(const ksma_mesh_src_t *s, uint32_t cap_v, uint32_t cap_s, uint32_t form,
                    const void *h, const char *what) {
    ksma_mesh_t m;
    uint32_t *mw = (uint32_t *)&m;
    unsigned i;
    int same = 1;

    for (i = 0; i < sizeof m / 4u; i++) {
        mw[i] = GUARD;
    }
    fill_guards();
    T_CHECK(!ksma_mesh_bake(&m, out_vtx, cap_v, out_strips, cap_s, s, form, h), "%s", what);
    for (i = 0; i < sizeof m / 4u; i++) {
        same = same && mw[i] == GUARD;
    }
    T_CHECK(same && record_is_guard(0) && out_strips[0] == GUARD16, "%s: nothing written",
            what);
}

static void check_refusals(void) {
    static const uint16_t short_strip[6] = { 3, 0, 1, 2, 2, 3 };
    static const uint16_t bad_index[4] = { 3, 0, 1, SRC_N };
    static const uint16_t past_end[4] = { 5, 0, 1, 2 };
    const ksma_mesh_src_t good = source(src_list, LIST_N);
    ksma_mesh_src_t s;
    uint32_t nv = 0;
    uint32_t ns = 0;

    s = source(short_strip, 6);
    refused(&s, CAP_V, CAP_S, KSMA_MESH_STRIPS, hdr, "a strip of 2");
    s = source(bad_index, 4);
    refused(&s, CAP_V, CAP_S, KSMA_MESH_STRIPS, hdr, "an index past the last vertex");
    s = source(past_end, 4);
    refused(&s, CAP_V, CAP_S, KSMA_MESH_STRIPS, hdr, "a count past the list's end");
    s = source(src_list, 0);
    refused(&s, CAP_V, CAP_S, KSMA_MESH_STRIPS, hdr, "an empty list");
    T_CHECK(ksma_mesh_bake_size(&good, KSMA_MESH_STRIPS, &nv, &ns), "sizes");
    refused(&good, nv - 1u, ns, KSMA_MESH_STRIPS, hdr, "records one short");
    refused(&good, nv, ns - 1u, KSMA_MESH_STRIPS, hdr, "strip entries one short");
    refused(&good, CAP_V, CAP_S, 7u, hdr, "an unknown form");
    refused(&good, CAP_V, CAP_S, KSMA_MESH_STRIPS, NULL, "no header");
    refused(&good, CAP_V, CAP_S, KSMA_MESH_STRIPS, (const uint8_t *)hdr + 2, "header off 4");
}

/* ---- the sphere test ---- */

#define NEAR      1.0f
#define FAR       100.0f
#define SWEEP     20000

static ksma_mesh_view_t test_view(void) {
    ksma_mesh_view_t v;

    v.sx = 400.0f;
    v.sy = 400.0f;
    v.cx = 320.0f;
    v.cy = 240.0f;
    v.zs = 1.0f;
    v.oargb = 0u;
    v.clip.kx = 0.8f;
    v.clip.ky = 0.6f;
    v.clip.gkx = 2.0f;
    v.clip.gky = 1.5f;
    v.clip.near_z = NEAR;
    v.clip.far_z = FAR;
    v.scale = 0.0f;   /* the test matrices stretch */
    ksma_mesh_view_set(&v);
    return v;
}

static ksma_mesh_t sphere_mesh(float x, float y, float z, float r) {
    ksma_mesh_t m;

    m.centre[0] = x;
    m.centre[1] = y;
    m.centre[2] = z;
    m.radius = r;
    return m;
}

static int classify_at(const ksma_mesh_view_t *v, float x, float y, float z, float r) {
    const ksma_mesh_t m = sphere_mesh(x, y, z, r);

    return ksma_mesh_classify(&m, v, 1.0f);
}

static double plane_norm(double k) {
    return 1.0 / sqrt(1.0 + k * k);
}

static void check_view_set(const ksma_mesh_view_t *v) {
    T_CHECK(fabs(v->side_nx - plane_norm(0.8)) < 1e-6 && fabs(v->side_ny - plane_norm(0.6)) < 1e-6
            && fabs(v->guard_nx - plane_norm(2.0)) < 1e-6
            && fabs(v->guard_ny - plane_norm(1.5)) < 1e-6, "plane factors");
}

/* Spheres placed on each plane, and just to either side of it, with the identity matrix. The
   guard spheres are large, so they touch a guard plane while still reaching inside the view. */
#define GUARD_R 5.0f

static void check_planes(const ksma_mesh_view_t *v) {
    const float gx = 2.0f * 10.0f - GUARD_R / (float)plane_norm(2.0);
    const float gy = 1.5f * 10.0f - GUARD_R / (float)plane_norm(1.5);

    shz_xmtrx_init_identity();
    T_CHECK(classify_at(v, 0.0f, 0.0f, 10.0f, 1.0f) == KSMA_MESH_FAST, "well inside: fast");
    T_CHECK(classify_at(v, 0.0f, 0.0f, NEAR + 1.0f, 1.0f) == KSMA_MESH_CLIPPED,
            "touching the near plane: not fast");
    T_CHECK(classify_at(v, 0.0f, 0.0f, NEAR + 1.0005f, 1.0f) == KSMA_MESH_CLIPPED,
            "within the margin of the near plane: not fast");
    T_CHECK(classify_at(v, 0.0f, 0.0f, NEAR + 1.5f, 1.0f) == KSMA_MESH_FAST,
            "clear of the near plane: fast");
    T_CHECK(classify_at(v, 0.0f, 0.0f, NEAR, 1.0f) == KSMA_MESH_CLIPPED, "across near: clipped");
    T_CHECK(classify_at(v, 0.0f, 0.0f, -5.0f, 1.0f) == KSMA_MESH_CULLED, "behind near: culled");
    T_CHECK(classify_at(v, 0.0f, 0.0f, NEAR - 1.0f, 1.0f) == KSMA_MESH_CLIPPED,
            "touching near from behind: not culled");
    T_CHECK(classify_at(v, 0.0f, 0.0f, FAR + 5.0f, 1.0f) == KSMA_MESH_CULLED, "past far: culled");
    T_CHECK(classify_at(v, 30.0f, 0.0f, 10.0f, 1.0f) == KSMA_MESH_CULLED, "right of the view");
    T_CHECK(classify_at(v, 0.0f, -30.0f, 10.0f, 1.0f) == KSMA_MESH_CULLED, "below the view");
    T_CHECK(classify_at(v, 8.0f, 0.0f, 10.0f, 1.0f) == KSMA_MESH_FAST,
            "across a side plane, inside the guard band: fast");
    T_CHECK(classify_at(v, gx, 0.0f, 10.0f, GUARD_R) == KSMA_MESH_CLIPPED,
            "touching the right guard plane: not fast");
    T_CHECK(classify_at(v, -gx, 0.0f, 10.0f, GUARD_R) == KSMA_MESH_CLIPPED,
            "touching the left guard plane: not fast");
    T_CHECK(classify_at(v, 0.0f, gy, 10.0f, GUARD_R) == KSMA_MESH_CLIPPED,
            "touching the top guard plane: not fast");
    T_CHECK(classify_at(v, 0.0f, -gy, 10.0f, GUARD_R) == KSMA_MESH_CLIPPED,
            "touching the bottom guard plane: not fast");
    T_CHECK(classify_at(v, gx - 0.05f, 0.0f, 10.0f, GUARD_R) == KSMA_MESH_FAST,
            "clear of the guard plane: fast");
    T_CHECK(classify_at(v, 0.0f, 0.0f, NAN, 1.0f) == KSMA_MESH_CLIPPED, "NaN centre: clipped");
}

/* A random matrix: a turn R by a and b and a stretch S by sx, sy, sz, as R S (stretch first)
   or, when stretch_last is set, as S R; then a move. Its true stretch is the largest of sx,
   sy, sz either way, since R keeps lengths. */
static void random_matrix(shz_mat4x4_t *m, float *stretch, int stretch_last) {
    const double a = t_frand(-3.1f, 3.1f);
    const double b = t_frand(-3.1f, 3.1f);
    const double s[3] = { t_frand(0.5f, 2.0f), t_frand(0.5f, 2.0f), t_frand(0.5f, 2.0f) };
    const double r[3][3] = {
        { cos(a), -sin(a) * cos(b), sin(a) * sin(b) },
        { sin(a), cos(a) * cos(b), -cos(a) * sin(b) },
        { 0.0, sin(b), cos(b) },
    };
    unsigned i;
    unsigned j;

    for (j = 0; j < 3u; j++) {
        for (i = 0; i < 3u; i++) {
            m->elem[j * 4u + i] = (float)(r[i][j] * (stretch_last ? s[i] : s[j]));
        }
        m->elem[j * 4u + 3u] = 0.0f;
    }
    m->elem[12] = t_frand(-20.0f, 20.0f);
    m->elem[13] = t_frand(-20.0f, 20.0f);
    m->elem[14] = t_frand(-10.0f, 60.0f);
    m->elem[15] = 1.0f;
    *stretch = (float)fmax(s[0], fmax(s[1], s[2]));
}

/* The sphere in view space, in double, from the float matrix and centre and the matrix's true
   stretch. */
static void view_sphere(const shz_mat4x4_t *m, const ksma_mesh_t *mesh, float stretch,
                        double out[4]) {
    unsigned i;
    unsigned j;

    for (i = 0; i < 3u; i++) {
        out[i] = (double)m->elem[12u + i];
        for (j = 0; j < 3u; j++) {
            out[i] += (double)m->elem[j * 4u + i] * (double)mesh->centre[j];
        }
    }
    out[3] = (double)mesh->radius * (double)stretch;
}

static double outside(double x, double z, double k) {
    return (fabs(x) - k * z) * plane_norm(k);
}

/* Random matrices, stretch first and stretch last, and spheres: FAST is never given to a
   sphere that reaches the near plane or a guard plane, CULLED never to one that reaches inside
   the view, measured in double with the true stretch. XMTRX is the same after every call. */
static void check_sweep(const ksma_mesh_view_t *v) {
    unsigned counts[3] = { 0u, 0u, 0u };
    unsigned i;

    for (i = 0; i < SWEEP; i++) {
        shz_mat4x4_t m;
        shz_mat4x4_t after;
        ksma_mesh_t mesh = sphere_mesh(t_frand(-5.0f, 5.0f), t_frand(-5.0f, 5.0f),
                                       t_frand(-5.0f, 5.0f), t_frand(0.01f, 6.0f));
        double s[4];
        float stretch;
        int got;
        int same = 1;
        unsigned k;

        random_matrix(&m, &stretch, (int)(i >> 1) & 1);
        shz_xmtrx_load_4x4(&m);
        got = ksma_mesh_classify(&mesh, v, i & 1u ? 0.0f : stretch);
        shz_xmtrx_store_4x4(&after);
        for (k = 0; k < 16u; k++) {
            same = same && t_bits(after.elem[k]) == t_bits(m.elem[k]);
        }
        T_CHECK(same, "XMTRX changed by the sphere test");
        view_sphere(&m, &mesh, stretch, s);
        counts[got]++;
        if (got == KSMA_MESH_FAST) {
            T_CHECK(s[2] - s[3] > NEAR && outside(s[0], s[2], 2.0) < -s[3]
                    && outside(s[1], s[2], 1.5) < -s[3], "fast sphere %u reaches a plane", i);
        }
        if (got == KSMA_MESH_CULLED) {
            T_CHECK(s[2] + s[3] < NEAR || s[2] - s[3] > FAR || outside(s[0], s[2], 0.8) > s[3]
                    || outside(s[1], s[2], 0.6) > s[3], "culled sphere %u reaches inside", i);
        }
    }
    printf("sphere sweep: %u culled, %u fast, %u clipped\n", counts[0], counts[1], counts[2]);
    T_CHECK(counts[0] > 100u && counts[1] > 100u && counts[2] > 100u, "every result seen");
}

/* A stretch of (2, 0.5, 1) after a 45 degree turn about z: its columns are only 1.46 long,
   but it stretches some distances by 2. */
static void check_scale_after_turn(void) {
    const float h = 0.70710678f;
    shz_mat4x4_t m;
    unsigned i;

    for (i = 0; i < 16u; i++) {
        m.elem[i] = 0.0f;
    }
    m.elem[0] = 2.0f * h;
    m.elem[1] = 0.5f * h;
    m.elem[4] = -2.0f * h;
    m.elem[5] = 0.5f * h;
    m.elem[10] = 1.0f;
    m.elem[15] = 1.0f;
    shz_xmtrx_load_4x4(&m);
    T_CHECK(ksma_mesh_xmtrx_scale() >= 2.0f, "stretch after a turn: %g",
            (double)ksma_mesh_xmtrx_scale());
}

/* The bound from XMTRX against the true stretch, both orders: never below it, at most sqrt(3)
   above it. The larger radius is only ever more careful: where the bound gives CULLED, the
   true stretch gives CULLED; where the bound gives FAST, the true stretch gives FAST, or
   CULLED for a sphere wholly past far or outside a side plane inside the guard band. */
static void check_scale(const ksma_mesh_view_t *v) {
    shz_mat4x4_t m;
    unsigned i;
    int agree = 1;

    check_scale_after_turn();
    for (i = 0; i < 2000u; i++) {
        ksma_mesh_t mesh = sphere_mesh(t_frand(-5.0f, 5.0f), t_frand(-5.0f, 5.0f),
                                       t_frand(-5.0f, 5.0f), t_frand(0.1f, 4.0f));
        float stretch;
        float bound;
        int by_bound;
        int by_true;

        random_matrix(&m, &stretch, (int)(i & 1u));
        shz_xmtrx_load_4x4(&m);
        bound = ksma_mesh_xmtrx_scale();
        T_CHECK(bound >= stretch * (1.0f - 1e-6f) && bound <= stretch * 1.7320518f,
                "bound %g for stretch %g, matrix %u", (double)bound, (double)stretch, i);
        by_bound = ksma_mesh_classify(&mesh, v, 0.0f);
        by_true = ksma_mesh_classify(&mesh, v, stretch);
        if (by_bound == KSMA_MESH_CULLED) {
            agree = agree && by_true == KSMA_MESH_CULLED;
        }
        if (by_bound == KSMA_MESH_FAST) {
            agree = agree && by_true != KSMA_MESH_CLIPPED;
        }
    }
    T_CHECK(agree, "scale 0 never culls or sends fast what the true stretch clips");
}

/* ---- the send loops ---- */

#define K_VTX     200u     /* source vertices of a random mesh, at most */
#define K_LIST    800u     /* strip list entries, at most */
#define K_MESHES  300u
#define K_OARGB   0x11223344u
#define ULP_HALF  0x1p-24
#define ULP_TWO   (0x1p-23 * (1.0 + 0x1p-22))

static ksma_mesh_vtx_t k_src[K_VTX];
static uint16_t k_list[K_LIST];
static ksma_mesh_vtx_t k_strip_vtx[K_LIST];
static uint16_t k_strip_list[K_LIST];
static ksma_mesh_vtx_t k_index_vtx[K_VTX];
static uint16_t k_index_list[K_LIST];
static float k_xf[K_LIST * 8u] __attribute__((aligned(32)));
static uint8_t k_codes[K_LIST];
static uint32_t k_words[K_LIST];
static uint32_t k_fallback[K_LIST * 8u] __attribute__((aligned(32)));
static uint32_t k_sent[K_LIST * 8u] __attribute__((aligned(32)));
static uint32_t k_other[K_LIST * 8u] __attribute__((aligned(32)));
static uint32_t k_ring[16] __attribute__((aligned(64)));

/* A random mesh: up to K_VTX vertices in a box of +-3, strips of 3 to 40 random indices. */
static ksma_mesh_src_t random_source(void) {
    const uint32_t nv = 1u + t_rand() % K_VTX;
    ksma_mesh_src_t s;
    uint32_t len = 0;
    uint32_t i;

    for (i = 0; i < nv; i++) {
        k_src[i].x = t_frand(-3.0f, 3.0f);
        k_src[i].y = t_frand(-3.0f, 3.0f);
        k_src[i].z = t_frand(-3.0f, 3.0f);
        k_src[i].u = t_frand(0.0f, 1.0f);
        k_src[i].v = t_frand(0.0f, 1.0f);
        k_src[i].argb = t_rand();
    }
    for (;;) {
        const uint32_t n = 3u + t_rand() % 38u;

        if (len + 1u + n > K_LIST || (len > 0u && t_rand() % 8u == 0u)) {
            break;
        }
        k_list[len++] = (uint16_t)n;
        for (i = 0; i < n; i++) {
            k_list[len++] = (uint16_t)(t_rand() % nv);
        }
    }
    s.vtx = k_src;
    s.vtx_count = nv;
    s.strips = k_list;
    s.strips_len = len;
    return s;
}

/* The clipping path's words for a baked mesh, no culling and no clip codes: the vertices
   projected by ksma_project_vertices_c, then walked by ksma_strips_capture. Returns the words
   written. */
static uint32_t fallback_words(const ksma_mesh_t *m, const ksma_mesh_view_t *v) {
    ksma_view4_t v4;
    ksma_strips_t s;
    void *dst = k_fallback;

    v4.y_hi = 1.0f;
    v4.y_lo = -1.0f;
    v4.x_hi = 1.0f;
    v4.x_lo = -1.0f;
    v4.depth_base = 0.0f;
    v4.centre_y = v->cy;
    v4.centre_x = v->cx;
    v4.near_z = v->clip.near_z;
    v4.focal = v->sx;
    v4.depth_scale = v->zs;
    ksma_project_vertices_c(k_xf, k_codes, k_words, m->vtx, 32u, m->vtx_count, &v4, 0, 0);
    s.xf = k_xf;
    s.codes = k_codes;
    s.argb = k_words;
    s.oargb = v->oargb;
    s.sx = v->sx;
    s.sy = v->sy;
    s.cx = v->cx;
    s.cy = v->cy;
    s.zs = v->zs;
    s.reject_mask = 0u;
    s.clip_mask = 0u;
    s.cull = 0u;
    ksma_strips_begin(&s, m->strips, m->strips_len, 0x7fffu, 2u);
    T_CHECK(ksma_strips_capture(&s, &dst) == 0, "fallback walk handed back a triangle");
    return (uint32_t)(((uintptr_t)dst - (uintptr_t)k_fallback) / 4u);
}

static uint32_t send_words(const ksma_mesh_t *m, const ksma_mesh_view_t *v, uint32_t *out,
                           int fdiv) {
    uintptr_t a = (uintptr_t)out;

    if (m->form == KSMA_MESH_INDEXED) {
        ksma_mesh_send_indexed_with_(m, v, &a, 0, fdiv);
    } else {
        ksma_mesh_send_strips_with_(m, v, &a, 0, fdiv);
    }
    return (uint32_t)((a - (uintptr_t)out) / 4u);
}

static int same_words(const uint32_t *a, const uint32_t *b, uint32_t n) {
    uint32_t i;

    for (i = 0; i < n; i++) {
        if (a[i] != b[i]) {
            return 0;
        }
    }
    return 1;
}

/* The store-queue form: the address toggles by 32 before each vertex, so the last vertex ends
   at the final address and the one before it in the other half. */
static void check_ring(const ksma_mesh_t *m, const ksma_mesh_view_t *v, uint32_t n_words) {
    const uintptr_t base = (uintptr_t)k_ring;
    const uint32_t count = n_words / 8u;
    uintptr_t a = base;

    ksma_mesh_send_strips_with_(m, v, &a, 1, 0);
    T_CHECK(a == (count % 2u ? base ^ 32u : base), "store-queue address after the send");
    T_CHECK(same_words((const uint32_t *)a, k_sent + n_words - 8u, 8u),
            "last vertex in the store queue");
    if (count > 1u) {
        T_CHECK(same_words((const uint32_t *)(a ^ 32u), k_sent + n_words - 16u, 8u),
                "second last vertex in the store queue");
    }
}

/* FDIV words against the exact projection of the same transformed point. Returns the largest
   distance from the FSRRA words, in pixels. */
static double check_fdiv_words(const ksma_mesh_vtx_t *rec, const ksma_mesh_view_t *v,
                               const uint32_t *fd, const uint32_t *fs) {
    const shz_vec3_t p = shz_xmtrx_transform_point3(shz_vec3_init(rec->x, rec->y, rec->z));
    const ksma_strips_vtx_t *o = (const ksma_strips_vtx_t *)fd;
    const ksma_strips_vtx_t *q = (const ksma_strips_vtx_t *)fs;
    const double inv = (double)ksma_mesh_fdiv_recipf(p.z);
    const double tx = (double)(p.x * v->sx) * inv;
    const double ty = (double)(p.y * v->sy) * inv;
    const double ex = (double)v->cx + (double)p.x * (double)v->sx / (double)p.z;
    const double ey = (double)v->cy - (double)p.y * (double)v->sy / (double)p.z;
    const double ez = (double)v->zs / (double)p.z;
    const double slack = 0x1p-50 * (fabs(ex) + fabs(ey) + fabs(ez));

    const double bx = ULP_TWO * fabs(tx) + ULP_HALF * fabs((double)o->x) + slack;
    const double by = ULP_TWO * fabs(ty) + ULP_HALF * fabs((double)o->y) + slack;
    const double bz = ULP_TWO * fabs((double)v->zs * inv) + slack;

    T_CHECK(fabs((double)o->x - ex) <= bx && fabs((double)o->y - ey) <= by
            && fabs((double)o->z - ez) <= bz, "FDIV vertex outside its bound");
    T_CHECK(fd[0] == fs[0] && same_words(fd + 4, fs + 4, 4u), "FDIV words other than x y z");
    return fmax(fabs((double)o->x - (double)q->x), fabs((double)o->y - (double)q->y));
}

/* One random mesh under one random matrix, both forms, both reciprocals. */
static double check_kernel_mesh(const ksma_mesh_view_t *v, unsigned trial) {
    const ksma_mesh_src_t src = random_source();
    ksma_mesh_t ms;
    ksma_mesh_t mi;
    shz_mat4x4_t mat;
    float stretch;
    uint32_t nf;
    uint32_t ns;
    uint32_t i;
    double jump = 0.0;

    T_CHECK(ksma_mesh_bake(&ms, k_strip_vtx, K_LIST, k_strip_list, K_LIST, &src,
                           KSMA_MESH_STRIPS, hdr)
            && ksma_mesh_bake(&mi, k_index_vtx, K_VTX, k_index_list, K_LIST, &src,
                              KSMA_MESH_INDEXED, hdr), "bake %u", trial);
    random_matrix(&mat, &stretch, (int)(trial & 1u));
    mat.elem[14] = t_frand(20.0f, 60.0f);   /* every vertex well past the near plane */
    shz_xmtrx_load_4x4(&mat);

    nf = fallback_words(&mi, v);
    T_CHECK(nf == ms.send_count * 8u, "fallback sent %u words, mesh %u", nf, trial);
    ns = send_words(&ms, v, k_sent, 0);
    T_CHECK(ns == nf && same_words(k_sent, k_fallback, nf), "strip form against fallback %u",
            trial);
    nf = fallback_words(&ms, v);
    T_CHECK(ns == nf && same_words(k_sent, k_fallback, nf),
            "strip form against its own fallback %u", trial);
    T_CHECK(send_words(&mi, v, k_other, 0) == ns && same_words(k_other, k_sent, ns),
            "indexed form against strip form %u", trial);
    {
        uintptr_t a = (uintptr_t)k_other;

        ksma_mesh_send_c(&ms, v, &a, 0);
        T_CHECK(a - (uintptr_t)k_other == ns * 4u && same_words(k_other, k_sent, ns),
                "the default build sends FSRRA words %u", trial);
    }
    check_ring(&ms, v, ns);

    T_CHECK(send_words(&ms, v, k_other, 1) == ns, "FDIV strip count %u", trial);
    for (i = 0; i < ms.send_count; i++) {
        jump = fmax(jump, check_fdiv_words(&ms.vtx[i], v, k_other + 8u * i, k_sent + 8u * i));
    }
    send_words(&ms, v, k_sent, 1);
    T_CHECK(send_words(&mi, v, k_other, 1) == ns && same_words(k_other, k_sent, ns),
            "FDIV indexed form against FDIV strip form %u", trial);
    return jump;
}

/* FDIV's reciprocal is correctly rounded: the same bits as 1 / z in double, rounded once to
   float (double has room for the rounding to be exact). */
static void check_fdiv_recip(void) {
    int ok = 1;
    unsigned i;

    for (i = 0; i < 200000u; i++) {
        union {
            uint32_t u;
            float f;
        } z;

        z.u = 0x00800000u + t_rand() % (0x7f000000u - 0x00800000u);
        ok = ok && t_bits(ksma_mesh_fdiv_recipf(z.f)) == t_bits((float)(1.0 / (double)z.f));
    }
    T_CHECK(ok, "FDIV reciprocal correctly rounded");
}

static void check_kernels(const ksma_mesh_view_t *view) {
    ksma_mesh_view_t v = *view;
    double jump = 0.0;
    unsigned i;

    v.oargb = K_OARGB;
    check_fdiv_recip();
    for (i = 0; i < K_MESHES; i++) {
        jump = fmax(jump, check_kernel_mesh(&v, i));
    }
    printf("FDIV against the host's FSRRA: largest screen difference %.6f pixels\n", jump);
}

/* ---- ksma_mesh_draw ------------------------------------------------------------------------ */

#define D_WORDS   (K_LIST * 8u * KSMA_MESH_TRI_MOST + 64u)   /* the most a draw can write */
#define D_BUDGET  0x7fffffu
#define D_PLACES  6u

static float d_xf[K_LIST * 8u] __attribute__((aligned(32)));
static uint8_t d_codes[K_LIST];
static uint32_t d_argb[K_LIST];
static uint32_t d_out[D_WORDS] __attribute__((aligned(32)));
static uint32_t d_ref[D_WORDS] __attribute__((aligned(32)));
static uint32_t d_ring[32] __attribute__((aligned(64)));
static unsigned d_near_meshes;    /* CLIPPED meshes with a vertex behind the near plane */
static unsigned d_guard_meshes;   /* CLIPPED meshes with a vertex past a guard plane */

static ksma_mesh_scratch_t draw_scratch(void) {
    ksma_mesh_scratch_t s;

    s.xf = d_xf;
    s.codes = d_codes;
    s.argb = d_argb;
    s.cap = K_LIST;
    return s;
}

static void fill_words(uint32_t *w, uint32_t n) {
    uint32_t i;

    for (i = 0; i < n; i++) {
        w[i] = GUARD;
    }
}

static int words_are_guard(const uint32_t *w, uint32_t n) {
    uint32_t i;

    for (i = 0; i < n; i++) {
        if (w[i] != GUARD) {
            return 0;
        }
    }
    return 1;
}

/* Draw to d_out (RAM) with `budget`; returns the path, the words written in *n_words. */
static int draw_ram(const ksma_mesh_t *m, const ksma_mesh_view_t *v, uint32_t *budget, int how,
                    uint32_t *n_words) {
    const ksma_mesh_scratch_t s = draw_scratch();
    uintptr_t a = (uintptr_t)d_out;
    int path;

    fill_words(d_out, D_WORDS);
    path = ksma_mesh_draw_to_(m, v, &s, &a, 0, budget, how);
    *n_words = (uint32_t)((a - (uintptr_t)d_out) / 4u);
    return path;
}

/* The clipping path built here from its parts, as the plan gives it: project with the guard
   band's slopes and the clip tests, walk with near and guard sides rejected and near clipped,
   no facing test. Writes the header and the vertices to d_ref; returns the words. */
static uint32_t clipped_ref(const ksma_mesh_t *m, const ksma_mesh_view_t *v) {
    ksma_view4_t v4;
    ksma_strips_t s;
    uintptr_t a = (uintptr_t)d_ref;
    uint32_t i;

    for (i = 0; i < KSMA_MESH_HDR_WORDS; i++) {
        d_ref[i] = m->hdr[i];
    }
    a += 32u;
    v4.y_hi = v->clip.gky;
    v4.y_lo = -v->clip.gky;
    v4.x_hi = v->clip.gkx;
    v4.x_lo = -v->clip.gkx;
    v4.depth_base = 0.0f;
    v4.centre_y = v->cy;
    v4.centre_x = v->cx;
    v4.near_z = v->clip.near_z;
    v4.focal = v->sx;
    v4.depth_scale = v->zs;
    ksma_project_vertices_c(k_xf, k_codes, k_words, m->vtx, 32u, m->vtx_count, &v4, 1, 0);
    s.xf = k_xf;
    s.codes = k_codes;
    s.argb = k_words;
    s.oargb = v->oargb;
    s.sx = v->sx;
    s.sy = v->sy;
    s.cx = v->cx;
    s.cy = v->cy;
    s.zs = v->zs;
    s.reject_mask = 0x1fu;
    s.clip_mask = KSMA_PROJECT_NEAR;
    s.cull = 0u;
    ksma_strips_begin(&s, m->strips, m->strips_len, D_BUDGET, 2u);
    while (ksma_strips_walk_c(&s, &a, 0)) {
        s.budget -= ksma_strips_near_clip(&s, &a, 0, v->clip.near_z);
    }
    return (uint32_t)((a - (uintptr_t)d_ref) / 4u);
}

/* Every vertex sent lies in front of the near plane: its depth word zs / z is at most
   zs / near, with FSRRA's rounding. */
static int all_in_front(const uint32_t *w, uint32_t n_vtx, const ksma_mesh_view_t *v) {
    const float most = v->zs / v->clip.near_z * (1.0f + 0x1p-19f);
    uint32_t i;

    for (i = 0; i < n_vtx; i++) {
        const ksma_strips_vtx_t *o = (const ksma_strips_vtx_t *)(w + 8u * i);

        if (!(o->z > 0.0f && o->z <= most)) {
            return 0;
        }
    }
    return 1;
}

/* NO_ROOM one vertex short of what the path needs: nothing written, budget and address kept.
   Then exactly what it needs is enough. */
static void check_no_room(const ksma_mesh_t *m, const ksma_mesh_view_t *v, int path, int how,
                          uint32_t need, unsigned trial) {
    uint32_t budget = need - 1u;
    uint32_t n;

    T_CHECK(draw_ram(m, v, &budget, how, &n) == KSMA_MESH_NO_ROOM && n == 0u
            && budget == need - 1u && words_are_guard(d_out, D_WORDS),
            "NO_ROOM one short sends nothing %u", trial);
    budget = need;
    T_CHECK(draw_ram(m, v, &budget, how, &n) == path, "exact budget is enough %u", trial);
}

/* The FAST mesh: the header, then the fast path's words; forced down the clipping path, the
   same words. */
static void check_draw_fast(const ksma_mesh_t *m, const ksma_mesh_view_t *v, unsigned trial) {
    const uint32_t ns = send_words(m, v, k_sent, 0);
    uint32_t budget = D_BUDGET;
    uint32_t n;

    T_CHECK(draw_ram(m, v, &budget, KSMA_MESH_DRAW_AUTO, &n) == KSMA_MESH_FAST,
            "fast draw %u", trial);
    T_CHECK(n == ns + 8u && same_words(d_out, m->hdr, 8u)
            && same_words(d_out + 8u, k_sent, ns), "fast draw words %u", trial);
    T_CHECK(budget == D_BUDGET - m->send_count, "fast draw budget %u", trial);
    budget = D_BUDGET;
    T_CHECK(draw_ram(m, v, &budget, KSMA_MESH_DRAW_FALLBACK, &n) == KSMA_MESH_CLIPPED,
            "forced fallback %u", trial);
    T_CHECK(n == ns + 8u && same_words(d_out, m->hdr, 8u)
            && same_words(d_out + 8u, k_sent, ns), "forced fallback words %u", trial);
    T_CHECK(budget == D_BUDGET - m->send_count, "forced fallback budget %u", trial);
    check_no_room(m, v, KSMA_MESH_FAST, KSMA_MESH_DRAW_AUTO, m->send_count, trial);
    check_no_room(m, v, KSMA_MESH_CLIPPED, KSMA_MESH_DRAW_FALLBACK,
                  ksma_mesh_fallback_need(m), trial);
}

/* The CLIPPED mesh: the header, then the clipping path's words, all in front of near. */
static void check_draw_clipped(const ksma_mesh_t *m, const ksma_mesh_view_t *v,
                               unsigned trial) {
    const uint32_t nr = clipped_ref(m, v);
    uint32_t budget = D_BUDGET;
    uint32_t n;
    uint32_t codes = 0u;
    uint32_t i;

    for (i = 0; i < m->vtx_count; i++) {
        codes |= k_codes[i];
    }
    d_near_meshes += (codes & KSMA_PROJECT_NEAR) != 0u;
    d_guard_meshes += (codes & ~KSMA_PROJECT_NEAR) != 0u;

    T_CHECK(draw_ram(m, v, &budget, KSMA_MESH_DRAW_AUTO, &n) == KSMA_MESH_CLIPPED,
            "clipped draw %u", trial);
    T_CHECK(n == nr && same_words(d_out, d_ref, n), "clipped draw words %u", trial);
    T_CHECK(D_BUDGET - budget == (n - 8u) / 8u, "clipped draw budget %u", trial);
    T_CHECK(D_BUDGET - budget <= ksma_mesh_fallback_need(m), "clipped draw within need %u",
            trial);
    T_CHECK(all_in_front(d_out + 8u, (n - 8u) / 8u, v), "clipped draw in front %u", trial);
    check_no_room(m, v, KSMA_MESH_CLIPPED, KSMA_MESH_DRAW_AUTO, ksma_mesh_fallback_need(m),
                  trial);
}

/* The fast path to the store queues: the address toggles once for the header and once per
   vertex, and the last vertex is in the half it ends on. (The public call takes a 32-bit
   address, which a 64-bit host's buffers do not fit, so the host calls the form below it.) */
static void check_draw_ring(const ksma_mesh_t *m, const ksma_mesh_view_t *v) {
    const ksma_mesh_scratch_t s = draw_scratch();
    const uintptr_t base = (uintptr_t)d_ring;
    const uint32_t ns = send_words(m, v, k_sent, 0);
    uintptr_t a = base;
    uint32_t budget = D_BUDGET;

    T_CHECK(ksma_mesh_draw_to_(m, v, &s, &a, 1, &budget, KSMA_MESH_DRAW_AUTO)
            == KSMA_MESH_FAST, "ring draw path");
    T_CHECK(a == ((m->send_count + 1u) % 2u ? base ^ 32u : base), "ring draw address");
    T_CHECK(same_words((const uint32_t *)a, k_sent + ns - 8u, 8u), "ring draw last vertex");
}

/* Where the mesh goes: well in front (FAST); across the near plane, across a side plane
   close to the eye so some vertices lie past a guard plane, and closer still and further to
   the side so whole triangles lie past it (CLIPPED); behind the eye and past far (CULLED). */
static void place(shz_mat4x4_t *mat, unsigned where) {
    mat->elem[12] = 0.0f;
    mat->elem[13] = 0.0f;
    if (where == 0u) {
        mat->elem[14] = t_frand(20.0f, 60.0f);
    } else if (where == 1u) {
        mat->elem[14] = t_frand(-2.0f, 4.0f);
    } else if (where == 2u) {
        mat->elem[14] = t_frand(3.0f, 8.0f);
        mat->elem[12] = mat->elem[14] * t_frand(1.0f, 1.6f);
    } else if (where == 3u) {
        mat->elem[14] = t_frand(2.0f, 4.0f);
        mat->elem[12] = mat->elem[14] * t_frand(1.6f, 2.2f);
    } else if (where == 4u) {
        mat->elem[14] = t_frand(-60.0f, -20.0f);
    } else {
        mat->elem[14] = t_frand(130.0f, 200.0f);
    }
}

static void check_draw_mesh(const ksma_mesh_view_t *v, unsigned trial, unsigned *paths) {
    const ksma_mesh_src_t src = random_source();
    const uint32_t form = (trial & 1u) ? KSMA_MESH_INDEXED : KSMA_MESH_STRIPS;
    ksma_mesh_t m;
    shz_mat4x4_t mat;
    float stretch;
    unsigned where;

    T_CHECK(ksma_mesh_bake(&m, k_strip_vtx, K_LIST, k_strip_list, K_LIST, &src, form, hdr),
            "draw bake %u", trial);
    random_matrix(&mat, &stretch, (int)(trial & 2u));
    for (where = 0u; where < D_PLACES; where++) {
        uint32_t budget = D_BUDGET;
        uint32_t n;
        int path;

        place(&mat, where);
        shz_xmtrx_load_4x4(&mat);
        path = ksma_mesh_classify(&m, v, v->scale);
        paths[path]++;
        if (path == KSMA_MESH_FAST) {
            check_draw_fast(&m, v, trial);
            if (trial < 8u) {
                check_draw_ring(&m, v);
            }
        } else if (path == KSMA_MESH_CLIPPED) {
            check_draw_clipped(&m, v, trial);
        } else {
            T_CHECK(draw_ram(&m, v, &budget, KSMA_MESH_DRAW_AUTO, &n) == KSMA_MESH_CULLED
                    && n == 0u && budget == D_BUDGET && words_are_guard(d_out, D_WORDS),
                    "culled draw sends nothing %u", trial);
        }
    }
}

static void check_draw(const ksma_mesh_view_t *view) {
    ksma_mesh_view_t v = *view;
    unsigned paths[3] = { 0u, 0u, 0u };
    unsigned i;

    v.oargb = K_OARGB;
    for (i = 0; i < KSMA_MESH_HDR_WORDS; i++) {
        hdr[i] = 0x80000000u + i;
    }
    for (i = 0; i < K_MESHES; i++) {
        check_draw_mesh(&v, i, paths);
    }
    printf("draw: %u culled, %u fast, %u clipped (%u across near, %u past a guard plane)\n",
           paths[KSMA_MESH_CULLED], paths[KSMA_MESH_FAST], paths[KSMA_MESH_CLIPPED],
           d_near_meshes, d_guard_meshes);
    T_CHECK(paths[KSMA_MESH_CULLED] > 0u && paths[KSMA_MESH_FAST] > 0u
            && d_near_meshes > 0u && d_guard_meshes > 0u, "draw test reached every path");
}

int main(void) {
    const ksma_mesh_view_t view = test_view();

    make_source(0.0f, 0.0f, 0.0f);
    check_layout();
    check_strips_form();
    check_indexed_form();
    check_project_reads_records();
    check_spheres();
    check_refusals();
    check_view_set(&view);
    check_planes(&view);
    check_sweep(&view);
    check_scale(&view);
    check_kernels(&view);
    check_draw(&view);
    return t_done("mesh_test");
}
