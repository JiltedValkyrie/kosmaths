/* KOSMOS Maths tests: ksma_mesh_lit2.h on the host (SH4ZAM's software back end)

   meshlit2_test.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   What is checked:
   - ksma_mesh_light2_make: the scaled directions, the colours and alpha copied, spare zero
   - ksma_mesh_lit2_argb_c over 50,000 random byte normals (-127 .. 127), lights and colours,
     against the formula worked in double: each channel within one byte step, alpha exact,
     no channel above 255; a normal facing away from both lights gives the ambient bytes
     exactly; colours past 1 clamp to 255
   - ksma_mesh_send_lit2 over 200 random strip-ordered meshes under random turned and moved
     matrices, to RAM: the command, u, v and offset colour words are exactly
     ksma_mesh_send_c's for View x World; x, y and depth within a few ulps of it; the colour
     word is exactly ksma_mesh_lit2_argb_c's
   - the RAM path steps 32 bytes a vertex
*/

#include <ksma_fill.h>
#include <ksma_mesh_lit2.h>

#include "ksma_test.h"

#define MESH_MAX      64
#define X_TOL_ULPS    64u
#define X_TOL_ABS     2.0e-3f
#define Z_TOL_ULPS    4u
#define ARGB_CASES    50000
#define MESH_CASES    200
#define BYTE_NORMAL   127.0f

static ksma_mesh_vtx_t recs[MESH_MAX];
static float normals[MESH_MAX][4] __attribute__((aligned(8)));
static ksma_mesh_vtx_t out_a[MESH_MAX + 2];
static ksma_mesh_vtx_t out_b[MESH_MAX + 2];
static ksma_mesh_light2_t light;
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

static void byte_normal(float n[4]) {
    const shz_vec3_t d = random_dir();

    n[0] = (float)(int)(d.x * BYTE_NORMAL);
    n[1] = (float)(int)(d.y * BYTE_NORMAL);
    n[2] = (float)(int)(d.z * BYTE_NORMAL);
    n[3] = 0.0f;
}

static void random_light(ksma_mesh_light2_t *l, float most) {
    float amb[3];
    float c0[3];
    float c1[3];
    unsigned k;

    for (k = 0; k < 3u; k++) {
        amb[k] = t_frand(0.0f, most);
        c0[k] = t_frand(0.0f, most);
        c1[k] = t_frand(0.0f, most);
    }
    ksma_mesh_light2_make(l, random_dir(), random_dir(), 1.0f / BYTE_NORMAL, amb, c0, c1,
                          0xff000000u);
}

static void check_make(void) {
    const float amb[3] = { 0.1f, 0.2f, 0.3f };
    const float c0[3] = { 0.4f, 0.5f, 0.6f };
    const float c1[3] = { 0.7f, 0.8f, 0.9f };
    ksma_mesh_light2_t l;

    ksma_mesh_light2_make(&l, shz_vec3_init(1.0f, 0.0f, 0.0f), shz_vec3_init(0.0f, -2.0f, 0.0f),
                          0.5f, amb, c0, c1, 0x80000000u);
    T_CHECK(l.l0.x == 0.5f && l.l0.y == 0.0f && l.l1.y == -1.0f, "scaled directions");
    T_CHECK(l.amb[2] == 0.3f && l.c0[1] == 0.5f && l.c1[0] == 0.7f, "colours copied");
    T_CHECK(l.alpha == 0x80000000u && l.spare[0] == 0u && l.spare[1] == 0u, "alpha, spare");
    T_CHECK(__alignof__(l) >= 8u, "on 8 bytes");
}

static uint32_t byte_reference(double amb, double c0, double c1, double d0, double d1) {
    double c = amb + c0 * d0 + c1 * d1;

    c = c > 1.0 ? 1.0 : c;
    return (uint32_t)(c * 255.0);
}

static void check_argb(void) {
    unsigned i;
    unsigned worst = 0u;
    unsigned away = 0u;
    unsigned clamped = 0u;

    for (i = 0; i < ARGB_CASES; i++) {
        float n[4];
        double d0;
        double d1;
        uint32_t got;
        unsigned k;

        byte_normal(n);
        random_light(&light, i % 4u == 0u ? 1.5f : 0.5f);
        d0 = (double)n[0] * light.l0.x + (double)n[1] * light.l0.y + (double)n[2] * light.l0.z;
        d1 = (double)n[0] * light.l1.x + (double)n[1] * light.l1.y + (double)n[2] * light.l1.z;
        d0 = d0 > 0.0 ? d0 : 0.0;
        d1 = d1 > 0.0 ? d1 : 0.0;
        got = ksma_mesh_lit2_argb_c(n, &light);
        T_CHECK((got & 0xff000000u) == 0xff000000u, "alpha");
        for (k = 0; k < 3u; k++) {
            const unsigned shift = 16u - 8u * k;
            const uint32_t g = (got >> shift) & 0xffu;
            const uint32_t w = byte_reference(light.amb[k], light.c0[k], light.c1[k], d0, d1);
            const unsigned diff = g > w ? g - w : w - g;

            worst = diff > worst ? diff : worst;
            T_CHECK(diff <= 1u, "channel %u: %u against %u", k, (unsigned)g, (unsigned)w);
            clamped += w == 255u;
        }
        if (d0 == 0.0 && d1 == 0.0) {
            const uint32_t want = 0xff000000u
                | (uint32_t)(light.amb[0] * 255.0f) << 16
                | (uint32_t)(light.amb[1] * 255.0f) << 8 | (uint32_t)(light.amb[2] * 255.0f);

            away++;
            T_CHECK(got == want || (light.amb[0] > 1.0f || light.amb[1] > 1.0f
                                    || light.amb[2] > 1.0f),
                    "facing away: %08x want %08x", (unsigned)got, (unsigned)want);
        }
    }
    printf("argb: %d cases, worst channel difference %u, %u facing away from both, %u channels "
           "clamped\n", ARGB_CASES, worst, away, clamped);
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
        byte_normal(normals[i]);
    }
    ksma_zero_bytes(mesh, sizeof *mesh);
    mesh->vtx = recs;
    mesh->vtx_count = n;
    mesh->send_count = n;
    mesh->form = KSMA_MESH_STRIPS;
}

static void check_send(const ksma_mesh_view_t *v) {
    unsigned c;
    unsigned sent = 0u;

    for (c = 0; c < MESH_CASES; c++) {
        ksma_mesh_t mesh;
        const uint32_t n = 3u + t_rand() % (MESH_MAX - 3u);
        uintptr_t a = (uintptr_t)out_a;
        uintptr_t b = (uintptr_t)out_b;
        uint32_t i;

        random_mesh(&mesh, n);
        random_light(&light, 0.6f);
        random_matrix(&world_view);
        ksma_screen_matrix(&screen, v);
        shz_mat4x4_mult(&screen_world_view, &screen, &world_view);
        shz_xmtrx_load_4x4(&world_view);
        ksma_mesh_send_c(&mesh, v, &a, 0);
        shz_xmtrx_load_4x4(&screen_world_view);
        ksma_mesh_send_lit2(&mesh, v, (const float (*)[4])normals, &light, &b, 0);
        T_CHECK(a == (uintptr_t)out_a + 32u * n && b == (uintptr_t)out_b + 32u * n,
                "both sends step 32 bytes a vertex");
        for (i = 0; i < n; i++) {
            /* the words as sent: command, x, y, depth, u, v, colour, offset colour */
            const ksma_strips_vtx_t *r = (const ksma_strips_vtx_t *)(const void *)&out_a[i];
            const ksma_strips_vtx_t *o = (const ksma_strips_vtx_t *)(const void *)&out_b[i];
            const uint32_t want = ksma_mesh_lit2_argb_c(normals[i], &light);

            T_CHECK(o->flags == r->flags && o->u == r->u && o->v == r->v,
                    "command, u, v of vertex %u", i);
            T_CHECK(o->oargb == v->oargb, "offset colour of vertex %u", i);
            T_CHECK(o->argb == want, "colour of vertex %u: %08x want %08x", i,
                    (unsigned)o->argb, (unsigned)want);
            T_CHECK(t_ulps(o->x, r->x) <= X_TOL_ULPS || fabsf(o->x - r->x) <= X_TOL_ABS,
                    "x of vertex %u: %f against %f", i, (double)o->x, (double)r->x);
            T_CHECK(t_ulps(o->y, r->y) <= X_TOL_ULPS || fabsf(o->y - r->y) <= X_TOL_ABS,
                    "y of vertex %u: %f against %f", i, (double)o->y, (double)r->y);
            T_CHECK(t_ulps(o->z, r->z) <= Z_TOL_ULPS, "depth of vertex %u", i);
        }
        sent += n;
    }
    printf("send: %d meshes, %u vertices against ksma_mesh_send_c\n", MESH_CASES, sent);
}

int main(void) {
    const ksma_mesh_view_t view = test_view();

    check_make();
    check_argb();
    check_send(&view);
    return t_done("meshlit2_test");
}
