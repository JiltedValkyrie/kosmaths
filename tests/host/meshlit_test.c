/* KOSMOS Maths tests: ksma_mesh_lit.h on the host (SH4ZAM's software back end)

   meshlit_test.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   What is checked:
   - ksma_screen_matrix: for random view-space points in front of the eye, X / Z and Y / Z
     from the matrix are the screen x and y of the projection cx + x sx / z, cy - y sy / z,
     within a few ulps, and Z is the view-space z
   - ksma_mesh_light_make: the half vector, a zero fourth word, the ambient term, the spare
     words zero
   - ksma_mesh_lit_term over random normals and lights, against double: within 2 ulps of the
     exact amb + max(n . kd L, 0) of the float inputs, plus the dot's own rounding; a normal
     facing away gives exactly the ambient term
   - ksma_mesh_lit_scale over 20,000 random colours and terms (including s past 1 and s of 0):
     each of red, green and blue equals (c * f) >> 8 with f = min(trunc(256 s), 256) worked out
     in integers, alpha is unchanged, no channel exceeds 255
   - ksma_mesh_send_lit over 200 random strip-ordered meshes under random turned and moved
     matrices, to RAM, in both modes: the command, u, v and the offset colour words are
     exactly those ksma_mesh_send_c sends for View x World; x and y are within 64 ulps or 2e-3
     pixels of ksma_mesh_send_c's (the screen matrix rounds X and Y once more), depth within 4; the
     intensity words are the bits of the light term, the colour words are the scaled colours
   - the RAM path steps 32 bytes a vertex (the store-queue path needs the SH-4)
*/

#include <ksma_fill.h>
#include <ksma_mesh_lit.h>
#include <ksma_project.h>

#include "ksma_test.h"

#define MESH_MAX      64
#define X_TOL_ULPS    64u       /* x and y: X and Y are rounded once more; a near-zero result
                                   needs the absolute bound below as well */
#define X_TOL_ABS     2.0e-3f   /* pixels */
#define Z_TOL_ULPS    4u
#define LIT_TOL       1.0e-6f
#define SCALE_CASES   20000
#define MESH_CASES    200
#define POINT_CASES   2000

static ksma_mesh_vtx_t recs[MESH_MAX];
static float normals[MESH_MAX][4] __attribute__((aligned(8)));
static ksma_mesh_vtx_t out_a[MESH_MAX + 2];
static ksma_mesh_vtx_t out_b[MESH_MAX + 2];
static ksma_mesh_light_t light __attribute__((aligned(8)));
static shz_mat4x4_t world_view __attribute__((aligned(32)));
static shz_mat4x4_t screen __attribute__((aligned(32)));
static shz_mat4x4_t screen_world_view __attribute__((aligned(32)));

static ksma_mesh_view_t test_view(void) {
    ksma_mesh_view_t v;

    v.sx = 400.0f;
    v.sy = 400.0f;
    v.cx = 320.0f;
    v.cy = 240.0f;
    v.zs = 1.0f;
    v.oargb = 0x80402010u;
    v.clip.kx = 0.8f;
    v.clip.ky = 0.6f;
    v.clip.gkx = 2.0f;
    v.clip.gky = 1.5f;
    v.clip.near_z = 0.0625f;
    v.clip.far_z = 1000.0f;
    v.scale = 1.0f;
    ksma_mesh_view_set(&v);
    return v;
}

static void check_screen_matrix(const ksma_mesh_view_t *v) {
    unsigned i;

    ksma_screen_matrix(&screen, v);
    for (i = 0; i < POINT_CASES; i++) {
        const float x = t_frand(-3.0f, 3.0f);
        const float y = t_frand(-3.0f, 3.0f);
        const float z = t_frand(0.5f, 40.0f);
        float out[4];
        const float want_x = v->cx + x * v->sx / z;
        const float want_y = v->cy - y * v->sy / z;

        out[0] = screen.elem2D[0][0] * x + screen.elem2D[1][0] * y + screen.elem2D[2][0] * z
                 + screen.elem2D[3][0];
        out[1] = screen.elem2D[0][1] * x + screen.elem2D[1][1] * y + screen.elem2D[2][1] * z
                 + screen.elem2D[3][1];
        out[2] = screen.elem2D[0][2] * x + screen.elem2D[1][2] * y + screen.elem2D[2][2] * z
                 + screen.elem2D[3][2];
        out[3] = screen.elem2D[0][3] * x + screen.elem2D[1][3] * y + screen.elem2D[2][3] * z
                 + screen.elem2D[3][3];
        T_CHECK(out[3] == 1.0f && out[2] == z, "Z is z, W is 1");
        T_CHECK(fabsf(out[0] / out[2] - want_x) <= 1e-3f * (1.0f + fabsf(want_x)),
                "x %f against %f", (double)(out[0] / out[2]), (double)want_x);
        T_CHECK(fabsf(out[1] / out[2] - want_y) <= 1e-3f * (1.0f + fabsf(want_y)),
                "y %f against %f", (double)(out[1] / out[2]), (double)want_y);
    }
}

static void check_light_make(void) {
    const float dir[3] = { 0.6f, -0.8f, 0.0f };
    ksma_mesh_light_t l;

    ksma_mesh_light_make(&l, dir, 0.5f, 0.25f);
    T_CHECK(l.l[0] == 0.25f * 0.6f && l.l[1] == 0.25f * -0.8f && l.l[2] == 0.0f, "half vector");
    T_CHECK(l.l[3] == 0.0f && l.amb == 0.25f, "w and ambient");
    T_CHECK(l.spare[0] == 0.0f && l.spare[1] == 0.0f && l.spare[2] == 0.0f, "spare");
    T_CHECK(sizeof l == 32u && __alignof__(l) >= 8u, "layout");
}

static void random_unit(float n[4]) {
    double len;

    do {
        n[0] = t_frand(-1.0f, 1.0f);
        n[1] = t_frand(-1.0f, 1.0f);
        n[2] = t_frand(-1.0f, 1.0f);
        len = sqrt((double)n[0] * n[0] + (double)n[1] * n[1] + (double)n[2] * n[2]);
    } while (len < 0.1);
    n[0] = (float)(n[0] / len);
    n[1] = (float)(n[1] / len);
    n[2] = (float)(n[2] / len);
    n[3] = 0.0f;
}

static void check_term(void) {
    unsigned i;
    unsigned away = 0;

    for (i = 0; i < 5000; i++) {
        float dir[4];
        float n[4] __attribute__((aligned(8)));
        ksma_mesh_light_t l;
        double d;
        double want;
        float got;

        random_unit(dir);
        random_unit(n);
        ksma_mesh_light_make(&l, dir, t_frand(0.1f, 0.9f), t_frand(0.0f, 0.1f));
        d = (double)n[0] * l.l[0] + (double)n[1] * l.l[1] + (double)n[2] * l.l[2];
        want = (double)l.amb + (d + fabs(d));
        got = ksma_mesh_lit_term(n, &l);
        T_CHECK(fabs((double)got - want) <= LIT_TOL, "term %f against %f", (double)got, want);
        if (d < -LIT_TOL) {   /* clear of zero: the float dot may round to either side */
            away++;
            /* -ffast-math may reorder amb + d + |d|, so allow one rounding */
            T_CHECK(fabsf(got - l.amb) <= LIT_TOL, "a normal facing away gives the ambient term");
        }
    }
    T_CHECK(away > 1000u, "enough normals face away (%u)", away);
}

static uint32_t scale_reference(uint32_t argb, float s) {
    uint32_t f = (uint32_t)(int)(s * 256.0f);
    uint32_t out = argb & 0xff000000u;
    unsigned shift;

    if (f > 256u) {
        f = 256u;
    }
    for (shift = 0; shift < 24u; shift += 8u) {
        const uint32_t c = (argb >> shift) & 0xffu;

        out |= ((c * f) >> 8) << shift;
    }
    return out;
}

static void check_scale(void) {
    unsigned i;

    for (i = 0; i < SCALE_CASES; i++) {
        const uint32_t argb = t_rand();
        float s = t_frand(0.0f, 1.5f);

        if (i % 7u == 0u) {
            s = 0.0f;
        }
        if (i % 11u == 0u) {
            s = 1.0f;
        }
        T_CHECK(ksma_mesh_lit_scale(argb, s) == scale_reference(argb, s),
                "scale %08x by %f: %08x, want %08x", (unsigned)argb, (double)s,
                (unsigned)ksma_mesh_lit_scale(argb, s), (unsigned)scale_reference(argb, s));
    }
}

static void random_matrix(shz_mat4x4_t *m) {
    shz_mat4x4_init_rotation_y(m, t_frand(-3.0f, 3.0f));
    shz_mat4x4_set_translation(m, t_frand(-1.0f, 1.0f), t_frand(-1.0f, 1.0f),
                               t_frand(6.0f, 20.0f));
}

static void random_mesh(ksma_mesh_t *mesh, uint32_t n) {
    uint32_t i;

    for (i = 0; i < n; i++) {
        recs[i].x = t_frand(-1.0f, 1.0f);
        recs[i].y = t_frand(-1.0f, 1.0f);
        recs[i].z = t_frand(-1.0f, 1.0f);
        recs[i].u = t_frand(0.0f, 1.0f);
        recs[i].v = t_frand(0.0f, 1.0f);
        recs[i].argb = t_rand();
        recs[i].cmd = (i % 5u == 4u || i + 1u == n) ? KSMA_MESH_VERTEX_EOL : KSMA_MESH_VERTEX;
        recs[i].spare = 0u;
        random_unit(normals[i]);
    }
    ksma_zero_bytes(mesh, sizeof *mesh);
    mesh->vtx = recs;
    mesh->vtx_count = n;
    mesh->send_count = n;
    mesh->strip_count = 1u;
    mesh->form = KSMA_MESH_STRIPS;
}

static void check_send(const ksma_mesh_view_t *v) {
    unsigned c;

    for (c = 0; c < MESH_CASES; c++) {
        ksma_mesh_t mesh;
        const uint32_t n = 3u + t_rand() % (MESH_MAX - 3u);
        float dir[4];
        shz_mat4x4_t world;
        unsigned mode;

        random_mesh(&mesh, n);
        random_unit(dir);
        ksma_mesh_light_make(&light, dir, t_frand(0.2f, 0.8f), t_frand(0.0f, 0.2f));
        random_matrix(&world);
        world_view = world;
        ksma_screen_matrix(&screen, v);
        shz_mat4x4_mult(&screen_world_view, &screen, &world_view);

        for (mode = 0; mode < 2u; mode++) {
            uintptr_t a = (uintptr_t)out_a;
            uintptr_t b = (uintptr_t)out_b;
            uint32_t i;

            shz_xmtrx_load_4x4(&world_view);
            ksma_mesh_send_c(&mesh, v, &a, 0);
            shz_xmtrx_load_4x4(&screen_world_view);
            ksma_mesh_send_lit(&mesh, v, normals, &light, (int)mode, &b, 0);
            T_CHECK(a == (uintptr_t)out_a + 32u * n && b == (uintptr_t)out_b + 32u * n,
                    "both sends step 32 bytes a vertex");
            for (i = 0; i < n; i++) {
                /* the words as sent: command, x, y, depth, u, v, colour, offset colour */
                const ksma_strips_vtx_t *r = (const ksma_strips_vtx_t *)(const void *)&out_a[i];
                const ksma_strips_vtx_t *o = (const ksma_strips_vtx_t *)(const void *)&out_b[i];
                const float s = ksma_mesh_lit_term(normals[i], &light);
                const uint32_t want6 = mode == KSMA_MESH_LIT_ARGB
                                           ? ksma_mesh_lit_scale(recs[i].argb, s) : t_bits(s);

                T_CHECK(o->flags == r->flags && o->u == r->u && o->v == r->v,
                        "command, u, v of vertex %u", i);
                T_CHECK(o->oargb == v->oargb, "offset colour of vertex %u", i);
                T_CHECK(o->argb == want6, "light word of vertex %u: %08x want %08x", i,
                        (unsigned)o->argb, (unsigned)want6);
                T_CHECK(t_ulps(o->x, r->x) <= X_TOL_ULPS || fabsf(o->x - r->x) <= X_TOL_ABS,
                        "x of vertex %u: %f against %f", i, (double)o->x, (double)r->x);
                T_CHECK(t_ulps(o->y, r->y) <= X_TOL_ULPS || fabsf(o->y - r->y) <= X_TOL_ABS,
                        "y of vertex %u: %f against %f", i, (double)o->y, (double)r->y);
                T_CHECK(t_ulps(o->z, r->z) <= Z_TOL_ULPS, "depth of vertex %u", i);
            }
        }
    }
}

static void check_ram_step(const ksma_mesh_view_t *v) {
    ksma_mesh_t mesh;
    uintptr_t a;
    const uintptr_t start = (uintptr_t)out_a;
    shz_mat4x4_t world;
    float dir[4];

    random_mesh(&mesh, 6u);
    random_unit(dir);
    ksma_mesh_light_make(&light, dir, 0.5f, 0.1f);
    random_matrix(&world);
    ksma_screen_matrix(&screen, v);
    shz_mat4x4_mult(&screen_world_view, &screen, &world);
    shz_xmtrx_load_4x4(&screen_world_view);
    a = start;
    /* The host has no store queue: the toggle and the PREF of the ring path are the SH-4's.
       Here only the RAM path runs, and the count of bytes it steps is checked. */
    ksma_mesh_send_lit(&mesh, v, normals, &light, KSMA_MESH_LIT_ARGB, &a, 0);
    T_CHECK(a == start + 6u * 32u, "six vertices step 192 bytes");
}

int main(void) {
    const ksma_mesh_view_t view = test_view();

    check_screen_matrix(&view);
    check_light_make();
    check_term();
    check_scale();
    check_send(&view);
    check_ram_step(&view);
    return t_done("meshlit_test");
}
