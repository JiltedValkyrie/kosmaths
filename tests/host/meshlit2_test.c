/* KOSMOS Maths tests: ksma_mesh_lit2.h on the host (SH4ZAM's software back end)

   meshlit2_test.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   What is checked:
   - ksma_mesh_light2_make: the scaled directions, the colours copied, negative colours clamped
     to 0, alpha masked to its top byte, spare zero
   - ksma_mesh_lit2_argb_c over 50,000 random byte normals (-127 .. 127) with a scale of 1 / 127,
     and 20,000 unit float normals with a scale of 1, against the formula worked in double: each
     channel within one byte step, alpha exact. A normal facing away from both lights gives the
     ambient bytes exactly (255 for an ambient channel above 1); colours past 1 clamp to 255.
     This is the proof of the maths: the send below calls the same function.
   - a zero normal and a zero-length light give the ambient bytes
   - ksma_mesh_send_lit2 to RAM over meshes of 3 .. 150 vertices under random turned and moved
     matrices: the command, u, v and offset colour words are exactly ksma_mesh_send_c's for
     View x World; x and y within 64 ulps or 2e-3 pixels of it, depth within 4 ulps; the colour
     word is ksma_mesh_lit2_argb_c's (the plumbing only: the send calls that function); the
     guard records past the last vertex are untouched
   - meshes of 0, 1 and 2 vertices, and an indexed mesh, send nothing and leave the address
   - the store-queue path (ring) into a 64-byte-aligned pair of halves: the address toggles by
     32 before each vertex, so the vertices alternate halves starting with the upper one, and
     an even count returns the start address
   The host test runs the C back end only; the SH-4 build of this send is compiled, not run.
*/

#include <ksma_fill.h>
#include <ksma_mesh_lit2.h>

#include "ksma_test.h"

#define MESH_MAX      150
#define GUARD_RECS    2u
#define GUARD_WORD    0xa5a5a5a5u
#define X_TOL_ULPS    64u          /* x and y: the screen matrix rounds X and Y once more */
#define X_TOL_ABS     2.0e-3f      /* pixels, for results near zero */
#define Z_TOL_ULPS    4u
#define ARGB_CASES    50000
#define UNIT_CASES    20000
#define MESH_CASES    200
#define RING_COUNT    6u
#define BYTE_NORMAL   127.0f
#define SQ_HALF       32u
#define SQ_PAIR       64

static ksma_mesh_vtx_t recs[MESH_MAX];
static float normals[MESH_MAX][4] __attribute__((aligned(8)));
static ksma_mesh_vtx_t out_a[MESH_MAX + GUARD_RECS];
static ksma_mesh_vtx_t out_b[MESH_MAX + GUARD_RECS];
static uint8_t ring_buf[SQ_PAIR] __attribute__((aligned(SQ_PAIR)));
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

static void unit_normal(float n[4]) {
    const shz_vec3_t d = random_dir();

    n[0] = d.x;
    n[1] = d.y;
    n[2] = d.z;
    n[3] = 0.0f;
}

static void random_light(ksma_mesh_light2_t *l, float most, float scale) {
    float amb[3];
    float c0[3];
    float c1[3];
    unsigned k;

    for (k = 0; k < 3u; k++) {
        amb[k] = t_frand(0.0f, most);
        c0[k] = t_frand(0.0f, most);
        c1[k] = t_frand(0.0f, most);
    }
    ksma_mesh_light2_make(l, random_dir(), random_dir(), scale, amb, c0, c1, 0xff000000u);
}

static void check_make(void) {
    const float amb[3] = { 0.1f, -0.2f, 0.3f };
    const float c0[3] = { 0.4f, 0.5f, -0.6f };
    const float c1[3] = { -0.7f, 0.8f, 0.9f };
    ksma_mesh_light2_t l;

    ksma_mesh_light2_make(&l, shz_vec3_init(1.0f, 0.0f, 0.0f), shz_vec3_init(0.0f, -2.0f, 0.0f),
                          0.5f, amb, c0, c1, 0x80123456u);
    T_CHECK(l.l0.x == 0.5f && l.l0.y == 0.0f && l.l1.y == -1.0f, "scaled directions");
    T_CHECK(l.amb[0] == 0.1f && l.c0[1] == 0.5f && l.c1[2] == 0.9f, "colours copied");
    T_CHECK(l.amb[1] == 0.0f && l.c0[2] == 0.0f && l.c1[0] == 0.0f, "negative colours clamped");
    T_CHECK(l.alpha == 0x80000000u, "alpha masked: %08x", (unsigned)l.alpha);
    T_CHECK(l.spare[0] == 0u && l.spare[1] == 0u, "spare");
}

static uint32_t byte_reference(double amb, double c0, double c1, double d0, double d1) {
    double c = amb + c0 * d0 + c1 * d1;

    c = c > 1.0 ? 1.0 : c;
    return (uint32_t)(c * 255.0);
}

/* One normal against the double reference; returns the worst channel difference. */
static unsigned check_one(const float n[4], unsigned *away, unsigned *clamped) {
    double d0 = (double)n[0] * light.l0.x + (double)n[1] * light.l0.y + (double)n[2] * light.l0.z;
    double d1 = (double)n[0] * light.l1.x + (double)n[1] * light.l1.y + (double)n[2] * light.l1.z;
    const uint32_t got = ksma_mesh_lit2_argb_c(n, &light);
    unsigned worst = 0u;
    unsigned k;

    d0 = d0 > 0.0 ? d0 : 0.0;
    d1 = d1 > 0.0 ? d1 : 0.0;
    T_CHECK((got & KSMA_MESH_LIT2_ALPHA_MASK) == light.alpha, "alpha");
    for (k = 0; k < 3u; k++) {
        const unsigned shift = KSMA_MESH_LIT2_RED - KSMA_MESH_LIT2_GREEN * k;
        const uint32_t g = (got >> shift) & 0xffu;
        const uint32_t w = byte_reference(light.amb[k], light.c0[k], light.c1[k], d0, d1);
        const unsigned diff = g > w ? g - w : w - g;

        worst = diff > worst ? diff : worst;
        T_CHECK(diff <= 1u, "channel %u: %u against %u", k, (unsigned)g, (unsigned)w);
        *clamped += w == 255u;
        if (d0 == 0.0 && d1 == 0.0) {
            const uint32_t want = byte_reference(light.amb[k], 0.0, 0.0, 0.0, 0.0);

            T_CHECK(g == want, "facing away, channel %u: %u want %u", k, (unsigned)g,
                    (unsigned)want);
        }
    }
    *away += d0 == 0.0 && d1 == 0.0;
    return worst;
}

static void check_argb(void) {
    unsigned i;
    unsigned worst = 0u;
    unsigned away = 0u;
    unsigned clamped = 0u;
    float n[4];

    for (i = 0; i < ARGB_CASES; i++) {
        unsigned w;

        byte_normal(n);
        random_light(&light, i % 4u == 0u ? 1.5f : 0.5f, 1.0f / BYTE_NORMAL);
        w = check_one(n, &away, &clamped);
        worst = w > worst ? w : worst;
    }
    for (i = 0; i < UNIT_CASES; i++) {
        unsigned w;

        unit_normal(n);
        random_light(&light, i % 4u == 0u ? 1.5f : 0.5f, 1.0f);
        w = check_one(n, &away, &clamped);
        worst = w > worst ? w : worst;
    }
    printf("argb: %d byte and %d unit normals, worst channel difference %u, %u facing away "
           "from both, %u channels clamped\n", ARGB_CASES, UNIT_CASES, worst, away, clamped);
    T_CHECK(worst == 0u, "worst colour byte difference against double: %u", worst);
}

static void check_zero(void) {
    const float zero_n[4] __attribute__((aligned(8))) = { 0.0f, 0.0f, 0.0f, 0.0f };
    const float amb[3] = { 0.25f, 0.5f, 1.5f };
    const float c[3] = { 0.5f, 0.5f, 0.5f };
    const shz_vec3_t none = shz_vec3_init(0.0f, 0.0f, 0.0f);
    const uint32_t want = 0xff000000u | 63u << KSMA_MESH_LIT2_RED | 127u << KSMA_MESH_LIT2_GREEN
                          | 255u;
    float n[4] __attribute__((aligned(8)));

    ksma_mesh_light2_make(&light, random_dir(), random_dir(), 1.0f, amb, c, c, 0xff000000u);
    T_CHECK(ksma_mesh_lit2_argb_c(zero_n, &light) == want, "zero normal: %08x",
            (unsigned)ksma_mesh_lit2_argb_c(zero_n, &light));
    ksma_mesh_light2_make(&light, none, none, 1.0f, amb, c, c, 0xff000000u);
    unit_normal(n);
    T_CHECK(ksma_mesh_lit2_argb_c(n, &light) == want, "zero-length lights: %08x",
            (unsigned)ksma_mesh_lit2_argb_c(n, &light));
}

static void random_matrix(shz_mat4x4_t *m) {
    shz_mat4x4_init_rotation_y(m, t_frand(-3.0f, 3.0f));
    shz_mat4x4_set_translation(m, t_frand(-1.0f, 1.0f), t_frand(-1.0f, 1.0f),
                               t_frand(6.0f, 20.0f));
}

/* n records in strips of up to 5; the last strip takes what is left. */
static void random_mesh(ksma_mesh_t *mesh, uint32_t n) {
    uint32_t strips = 0u;
    uint32_t i;

    for (i = 0; i < n; i++) {
        const int last = i + 1u == n || (i % 5u == 4u && n - i - 1u >= KSMA_MESH_STRIP_MIN);

        recs[i].x = t_frand(-1.0f, 1.0f);
        recs[i].y = t_frand(-1.0f, 1.0f);
        recs[i].z = t_frand(-1.0f, 1.0f);
        recs[i].u = t_frand(0.0f, 1.0f);
        recs[i].v = t_frand(0.0f, 1.0f);
        recs[i].argb = t_rand();
        recs[i].cmd = last ? KSMA_MESH_VERTEX_EOL : KSMA_MESH_VERTEX;
        recs[i].spare = 0u;
        strips += (uint32_t)last;
        byte_normal(normals[i]);
    }
    ksma_zero_bytes(mesh, sizeof *mesh);
    mesh->vtx = recs;
    mesh->vtx_count = n;
    mesh->send_count = n;
    mesh->strip_count = strips;
    mesh->form = KSMA_MESH_STRIPS;
}

static void fill_guard(ksma_mesh_vtx_t *out, uint32_t n) {
    uint32_t *w = (uint32_t *)(void *)&out[n];
    unsigned k;

    for (k = 0; k < GUARD_RECS * sizeof(ksma_mesh_vtx_t) / sizeof(uint32_t); k++) {
        w[k] = GUARD_WORD;
    }
}

static int guard_intact(const ksma_mesh_vtx_t *out, uint32_t n) {
    const uint32_t *w = (const uint32_t *)(const void *)&out[n];
    unsigned k;

    for (k = 0; k < GUARD_RECS * sizeof(ksma_mesh_vtx_t) / sizeof(uint32_t); k++) {
        if (w[k] != GUARD_WORD) {
            return 0;
        }
    }
    return 1;
}

static void load_random_pose(const ksma_mesh_view_t *v) {
    random_matrix(&world_view);
    ksma_screen_matrix(&screen, v);
    shz_mat4x4_mult(&screen_world_view, &screen, &world_view);
}

static void check_send(const ksma_mesh_view_t *v) {
    unsigned c;
    unsigned sent = 0u;

    for (c = 0; c < MESH_CASES; c++) {
        ksma_mesh_t mesh;
        const uint32_t n = KSMA_MESH_STRIP_MIN + t_rand() % (MESH_MAX - KSMA_MESH_STRIP_MIN + 1u);
        uintptr_t a = (uintptr_t)out_a;
        uintptr_t b = (uintptr_t)out_b;
        uint32_t i;

        random_mesh(&mesh, n);
        random_light(&light, 0.6f, 1.0f / BYTE_NORMAL);
        load_random_pose(v);
        fill_guard(out_b, n);
        shz_xmtrx_load_4x4(&world_view);
        ksma_mesh_send_c(&mesh, v, &a, 0);
        shz_xmtrx_load_4x4(&screen_world_view);
        ksma_mesh_send_lit2(&mesh, v, (const float (*)[4])normals, &light, &b, 0);
        T_CHECK(a == (uintptr_t)out_a + KSMA_MESH_LIT_SQ_STEP * n
                    && b == (uintptr_t)out_b + KSMA_MESH_LIT_SQ_STEP * n,
                "both sends step 32 bytes a vertex");
        T_CHECK(guard_intact(out_b, n), "nothing written past vertex %u", (unsigned)n);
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
    printf("send: %d meshes of %u .. %d vertices, %u vertices against ksma_mesh_send_c\n",
           MESH_CASES, KSMA_MESH_STRIP_MIN, MESH_MAX, sent);
}

static void check_refused(const ksma_mesh_view_t *v) {
    uint32_t n;
    ksma_mesh_t mesh;
    uintptr_t b;

    load_random_pose(v);
    shz_xmtrx_load_4x4(&screen_world_view);
    for (n = 0; n < KSMA_MESH_STRIP_MIN; n++) {
        random_mesh(&mesh, KSMA_MESH_STRIP_MIN);
        mesh.send_count = n;
        mesh.strip_count = n ? 1u : 0u;
        fill_guard(out_b, 0u);
        b = (uintptr_t)out_b;
        ksma_mesh_send_lit2(&mesh, v, (const float (*)[4])normals, &light, &b, 0);
        T_CHECK(b == (uintptr_t)out_b && guard_intact(out_b, 0u), "%u vertices send nothing",
                (unsigned)n);
    }
    random_mesh(&mesh, KSMA_MESH_STRIP_MIN);
    mesh.form = KSMA_MESH_INDEXED;
    fill_guard(out_b, 0u);
    b = (uintptr_t)out_b;
    ksma_mesh_send_lit2(&mesh, v, (const float (*)[4])normals, &light, &b, 0);
    T_CHECK(b == (uintptr_t)out_b && guard_intact(out_b, 0u), "an indexed mesh sends nothing");
}

/* On the host the PREF of the ring path is a prefetch hint, so the halves stay readable. */
static void check_ring(const ksma_mesh_view_t *v) {
    ksma_mesh_t mesh;
    const uintptr_t start = (uintptr_t)ring_buf;
    uintptr_t a = start;
    uintptr_t b;
    uint32_t i;

    random_mesh(&mesh, RING_COUNT);
    random_light(&light, 0.6f, 1.0f / BYTE_NORMAL);
    load_random_pose(v);
    shz_xmtrx_load_4x4(&screen_world_view);
    for (i = 0; i < RING_COUNT; i++) {
        const ksma_strips_vtx_t *o;

        /* one vertex at a time: each must land in the other half */
        b = a;
        a = ksma_mesh_put_lit2_(&recs[i], normals[i], v, &light, a, 1);
        T_CHECK(a == (b ^ SQ_HALF), "vertex %u toggles the half", (unsigned)i);
        o = (const ksma_strips_vtx_t *)a;
        T_CHECK(o->argb == ksma_mesh_lit2_argb_c(normals[i], &light) && o->flags == recs[i].cmd,
                "vertex %u is in the half it toggled to", (unsigned)i);
    }
    T_CHECK(a == start, "an even count comes back to the start");
    a = start;
    ksma_mesh_send_lit2(&mesh, v, (const float (*)[4])normals, &light, &a, 1);
    T_CHECK(a == start, "the whole send of %u comes back to the start", RING_COUNT);
    T_CHECK(((const ksma_strips_vtx_t *)(start + SQ_HALF))->argb
                    == ksma_mesh_lit2_argb_c(normals[RING_COUNT - 2u], &light)
                && ((const ksma_strips_vtx_t *)start)->argb
                       == ksma_mesh_lit2_argb_c(normals[RING_COUNT - 1u], &light),
            "the last two vertices sit in the upper and lower halves");
}

int main(void) {
    const ksma_mesh_view_t view = test_view();

    check_make();
    check_argb();
    check_zero();
    check_send(&view);
    check_refused(&view);
    check_ring(&view);
    return t_done("meshlit2_test");
}
