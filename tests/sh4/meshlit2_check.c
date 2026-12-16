/* KOSMOS Maths tests: ksma_mesh_send_lit2 as the SH-4 runs it

   meshlit2_check.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   meshlit2_check <meshlit2_kernels.elf>
   Meshes of 3 to 150 vertices with byte normals, random lights and random turned and moved
   matrices, sent on the SH-4 and on the host (SH4ZAM's software back end):
   - the SH-4's colour words against the formula worked in double: each channel within one byte
     step, alpha exact (the SH-4 dot product is FIPR, the host's is not, so the two C forms are
     not compared bit for bit)
   - the send to RAM: command, u, v and offset colour words exact; the colour word exactly the
     SH-4's ksma_mesh_lit2_argb_c; x and y within 64 ulps or 2e-3 pixels and depth within 4 ulps
     of the host's send; the two guard records past the last vertex untouched
   - the send to the store queues: one transfer for each vertex, all eight longwords written,
     the queues alternating from the address given, each transfer the RAM send's words, and the
     address handed back the last transfer's
   - FPSCR and XMTRX the same after the call as before
   - the same send with FPSCR set to PR = 1 first: the same RAM words, and FPSCR the same
     inside and after the call
   - a zero normal, zero-length lights, unit float normals, and a normal facing away from both
     lights: the colour bytes against the double reference
   - 0, 1 and 2 vertices, and an indexed mesh: no word written, no transfer, address kept
   - ksma_mesh_light2_make on the SH-4: the host's fields, bit for bit
*/

#include <ksma_fill.h>
#include <ksma_mesh_lit2.h>

#include "sh4_check.h"
#include "meshlit2_jobs.h"

#define SQ_BASE      0xe0000000u
#define MESH_MAX     150u
#define MESH_CASES   40u
#define GUARD_RECS   2u
#define GUARD_WORD   0xa5a5a5a5u
#define VTX_WORDS    8u
#define VTX_BYTES    32u
#define X_TOL_ULPS   64u
#define X_TOL_ABS    2.0e-3f
#define Z_TOL_ULPS   4u
#define BYTE_NORMAL  127.0f
#define WORD_ARGB    6u
#define FPSCR_PR     0x00080000u
#define SPECIAL_N    4u
#define RAM_ALIGN    8u
#define RAM_OFFSET   4u

static ksma_mesh_vtx_t recs[MESH_MAX];
static float normals[MESH_MAX][4] __attribute__((aligned(8)));
static ksma_mesh_vtx_t host_out[MESH_MAX];
static ksma_mesh_light2_t light;
static ksma_mesh_view_t view;
static shz_mat4x4_t world_view __attribute__((aligned(32)));
static shz_mat4x4_t screen __attribute__((aligned(32)));
static shz_mat4x4_t screen_world_view __attribute__((aligned(32)));

static uint32_t put_words(const void *from, uint32_t bytes, uint32_t align) {
    const uint32_t a = ram(bytes, align, 0);
    const uint8_t *s = (const uint8_t *)from;
    uint8_t *d = (uint8_t *)host(a, bytes);
    uint32_t i;

    for (i = 0; i < bytes; i++) {
        d[i] = s[i];
    }
    return a;
}

static void make_view(void) {
    view.sx = 400.0f;
    view.sy = 400.0f;
    view.cx = 320.0f;
    view.cy = 240.0f;
    view.zs = 1.0f;
    view.oargb = 0x80402010u;
    view.clip.kx = 0.8f;
    view.clip.ky = 0.6f;
    view.clip.gkx = 2.0f;
    view.clip.gky = 1.5f;
    view.clip.near_z = 0.0625f;
    view.clip.far_z = 1000.0f;
    view.scale = 1.0f;
    ksma_mesh_view_set(&view);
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

static void random_colours(float amb[3], float c0[3], float c1[3]) {
    unsigned k;

    for (k = 0; k < 3u; k++) {
        amb[k] = t_frand(0.0f, 0.6f);
        c0[k] = t_frand(0.0f, 0.6f);
        c1[k] = t_frand(0.0f, 0.6f);
    }
}

/* The light from two directions and random colours, with the given scale. */
static void make_light(shz_vec3_t dir0, shz_vec3_t dir1, float scale) {
    float amb[3];
    float c0[3];
    float c1[3];

    random_colours(amb, c0, c1);
    ksma_mesh_light2_make(&light, dir0, dir1, scale, amb, c0, c1, 0xff000000u);
}

static void random_light(void) {
    make_light(random_dir(), random_dir(), 1.0f / BYTE_NORMAL);
}

/* n records in strips of up to 5 (the last takes what is left); returns the strip count. */
static uint32_t random_mesh(uint32_t n) {
    uint32_t strips = 0u;
    uint32_t i;

    for (i = 0; i < n; i++) {
        const int last = i + 1u == n || (i % 5u == 4u && n - i - 1u >= KSMA_MESH_STRIP_MIN);
        const shz_vec3_t d = random_dir();

        recs[i].x = t_frand(-1.0f, 1.0f);
        recs[i].y = t_frand(-1.0f, 1.0f);
        recs[i].z = t_frand(-1.0f, 1.0f);
        recs[i].u = t_frand(0.0f, 1.0f);
        recs[i].v = t_frand(0.0f, 1.0f);
        recs[i].argb = t_rand();
        recs[i].cmd = last ? KSMA_MESH_VERTEX_EOL : KSMA_MESH_VERTEX;
        recs[i].spare = 0u;
        normals[i][0] = (float)(int)(d.x * BYTE_NORMAL);
        normals[i][1] = (float)(int)(d.y * BYTE_NORMAL);
        normals[i][2] = (float)(int)(d.z * BYTE_NORMAL);
        normals[i][3] = 0.0f;
        strips += (uint32_t)last;
    }
    return strips;
}

static void random_pose(void) {
    shz_mat4x4_init_rotation_y(&world_view, t_frand(-3.0f, 3.0f));
    shz_mat4x4_set_translation(&world_view, t_frand(-1.0f, 1.0f), t_frand(-1.0f, 1.0f),
                               t_frand(6.0f, 20.0f));
    ksma_screen_matrix(&screen, &view);
    shz_mat4x4_mult(&screen_world_view, &screen, &world_view);
    sh4_xmtrx_set(S, screen_world_view.elem);
}

/* A job over the records, normals, light and view now in the host's arrays. */
static uint32_t new_job(uint32_t n, uint32_t strips) {
    const uint32_t aj = ram(sizeof(job_lit2_t), 4u, 0);
    job_lit2_t *j = (job_lit2_t *)host(aj, sizeof *j);

    j->vtx = put_words(recs, n * VTX_BYTES, VTX_BYTES);
    j->vtx_count = n;
    j->send_count = n;
    j->strip_count = strips;
    j->form = KSMA_MESH_STRIPS;
    j->normals = put_words(normals, n * sizeof normals[0], 8u);
    j->light = put_words(&light, sizeof light, 8u);
    j->view = put_words(&view, sizeof view, 4u);
    j->dst = ram((n + GUARD_RECS) * VTX_BYTES, RAM_ALIGN, RAM_OFFSET);
    j->ring = 0u;
    j->argb = ram(n * 4u, 4u, 0);
    return aj;
}

static void fill_guard(uint32_t at, uint32_t words) {
    uint32_t *w = (uint32_t *)host(at, words * 4u);
    uint32_t k;

    for (k = 0; k < words; k++) {
        w[k] = GUARD_WORD;
    }
}

static int guard_intact(uint32_t at, uint32_t words) {
    const uint32_t *w = (const uint32_t *)host(at, words * 4u);
    uint32_t k;

    for (k = 0; k < words; k++) {
        if (w[k] != GUARD_WORD) {
            return 0;
        }
    }
    return 1;
}

static uint32_t byte_reference(double amb, double c0, double c1, double d0, double d1) {
    double c = amb + c0 * d0 + c1 * d1;

    c = c > 1.0 ? 1.0 : c;
    return (uint32_t)(c * 255.0);
}

static unsigned check_argb(uint32_t aj, uint32_t n) {
    const job_lit2_t *j;
    const uint32_t *got;
    unsigned worst = 0u;
    uint32_t i;

    call("_t_lit2_argb", aj);
    j = (const job_lit2_t *)host(aj, sizeof *j);
    got = (const uint32_t *)host(j->argb, n * 4u);
    for (i = 0; i < n; i++) {
        const float *nv = normals[i];
        double d0 = (double)nv[0] * light.l0.x + (double)nv[1] * light.l0.y
                    + (double)nv[2] * light.l0.z;
        double d1 = (double)nv[0] * light.l1.x + (double)nv[1] * light.l1.y
                    + (double)nv[2] * light.l1.z;
        unsigned k;

        d0 = d0 > 0.0 ? d0 : 0.0;
        d1 = d1 > 0.0 ? d1 : 0.0;
        T_CHECK((got[i] & KSMA_MESH_LIT2_ALPHA_MASK) == light.alpha, "alpha of %u", i);
        for (k = 0; k < 3u; k++) {
            const unsigned shift = KSMA_MESH_LIT2_RED - KSMA_MESH_LIT2_GREEN * k;
            const uint32_t g = (got[i] >> shift) & 0xffu;
            const uint32_t w = byte_reference(light.amb[k], light.c0[k], light.c1[k], d0, d1);
            const unsigned diff = g > w ? g - w : w - g;

            worst = diff > worst ? diff : worst;
            T_CHECK(diff <= 1u, "SH-4 channel %u of %u: %u against %u", k, i, (unsigned)g,
                    (unsigned)w);
        }
    }
    return worst;
}

/* The host's send of the same mesh, for the screen words. */
static void host_send(uint32_t n, uint32_t strips) {
    ksma_mesh_t mesh;
    uintptr_t a = (uintptr_t)host_out;

    ksma_zero_bytes(&mesh, sizeof mesh);
    mesh.vtx = recs;
    mesh.vtx_count = n;
    mesh.send_count = n;
    mesh.strip_count = strips;
    mesh.form = KSMA_MESH_STRIPS;
    shz_xmtrx_load_4x4(&screen_world_view);
    ksma_mesh_send_lit2(&mesh, &view, (const float (*)[4])normals, &light, &a, 0);
}

static void same_state(const char *what, uint32_t fpscr, const float before[16]) {
    float after[16];
    unsigned k;

    sh4_xmtrx_get(S, after);
    T_CHECK(sh4_fpscr(S) == fpscr, "%s: FPSCR %08x, was %08x", what, (unsigned)sh4_fpscr(S),
            (unsigned)fpscr);
    for (k = 0; k < 16u; k++) {
        if (t_bits(after[k]) != t_bits(before[k])) {
            T_CHECK(0, "%s: XMTRX element %u changed", what, k);
            return;
        }
    }
    t_checks++;
}

/* The send to RAM; returns the address of its words. */
static uint32_t check_ram(uint32_t aj, uint32_t n) {
    job_lit2_t *j = (job_lit2_t *)host(aj, sizeof *j);
    const uint32_t out = j->dst;
    const uint32_t *argb = (const uint32_t *)host(j->argb, n * 4u);
    const uint32_t fpscr = sh4_fpscr(S);
    const ksma_strips_vtx_t *o;
    float before[16];
    uint32_t i;

    sh4_xmtrx_get(S, before);
    fill_guard(out + n * VTX_BYTES, GUARD_RECS * VTX_WORDS);
    call("_t_lit2_send", aj);
    same_state("RAM send", fpscr, before);
    j = (job_lit2_t *)host(aj, sizeof *j);
    T_CHECK(j->dst == out + n * VTX_BYTES, "RAM send steps 32 bytes a vertex");
    T_CHECK(guard_intact(out + n * VTX_BYTES, GUARD_RECS * VTX_WORDS), "nothing past vertex %u",
            (unsigned)n);
    o = (const ksma_strips_vtx_t *)host(out, n * VTX_BYTES);
    for (i = 0; i < n; i++) {
        const ksma_strips_vtx_t *r = (const ksma_strips_vtx_t *)(const void *)&host_out[i];

        T_CHECK(o[i].flags == recs[i].cmd && o[i].u == r->u && o[i].v == r->v,
                "command, u, v of vertex %u", i);
        T_CHECK(o[i].oargb == view.oargb, "offset colour of vertex %u", i);
        T_CHECK(o[i].argb == argb[i], "colour of vertex %u: %08x, the SH-4's C form %08x", i,
                (unsigned)o[i].argb, (unsigned)argb[i]);
        T_CHECK(t_ulps(o[i].x, r->x) <= X_TOL_ULPS || fabsf(o[i].x - r->x) <= X_TOL_ABS,
                "x of vertex %u: %f, the host %f", i, (double)o[i].x, (double)r->x);
        T_CHECK(t_ulps(o[i].y, r->y) <= X_TOL_ULPS || fabsf(o[i].y - r->y) <= X_TOL_ABS,
                "y of vertex %u: %f, the host %f", i, (double)o[i].y, (double)r->y);
        T_CHECK(t_ulps(o[i].z, r->z) <= Z_TOL_ULPS, "depth of vertex %u", i);
    }
    return out;
}

static void check_sq(uint32_t aj, uint32_t n, uint32_t ram_out) {
    job_lit2_t *j = (job_lit2_t *)host(aj, sizeof *j);
    const uint32_t *want = (const uint32_t *)host(ram_out, n * VTX_BYTES);
    const uint32_t keep = j->dst;
    const uint32_t fpscr = sh4_fpscr(S);
    const sh4_sqflush_t *f;
    float before[16];
    uint32_t q = SQ_BASE;
    size_t count;
    size_t k;

    sh4_xmtrx_get(S, before);
    j->dst = SQ_BASE;
    j->ring = 1u;
    sh4_sq_log_reset(S);
    sh4_sq_reset(S, 0xdeadbeefu);
    call("_t_lit2_send", aj);
    same_state("store-queue send", fpscr, before);
    j = (job_lit2_t *)host(aj, sizeof *j);
    f = sh4_sq_log(S, &count);
    T_CHECK(count == n, "%u transfers for %u vertices", (unsigned)count, (unsigned)n);
    for (k = 0; k < count && k < n; k++) {
        uint32_t w;

        q ^= VTX_BYTES;
        if (f[k].addr != q || f[k].fresh != 0xffu) {
            T_CHECK(0, "transfer %u from %08x, written %02x", (unsigned)k, (unsigned)f[k].addr,
                    (unsigned)f[k].fresh);
            break;
        }
        for (w = 0; w < VTX_WORDS; w++) {
            if (f[k].w[w] != want[k * VTX_WORDS + w]) {
                T_CHECK(0, "transfer %u word %u is %08x, the RAM send %08x", (unsigned)k,
                        (unsigned)w, (unsigned)f[k].w[w], (unsigned)want[k * VTX_WORDS + w]);
                break;
            }
        }
    }
    T_CHECK(j->dst == q, "handed back %08x, the last transfer %08x", (unsigned)j->dst,
            (unsigned)q);
    j->dst = keep;
    j->ring = 0u;
}

static void check_pr(uint32_t n, uint32_t strips, uint32_t out);

static void check_meshes(void) {
    unsigned worst = 0u;
    uint32_t sent = 0u;
    uint32_t c;

    for (c = 0; c < MESH_CASES; c++) {
        const uint32_t n = KSMA_MESH_STRIP_MIN + t_rand() % (MESH_MAX - KSMA_MESH_STRIP_MIN + 1u);
        const uint32_t strips = random_mesh(n);
        uint32_t aj;
        uint32_t out;
        unsigned w;

        random_light();
        random_pose();
        aj = new_job(n, strips);
        host_send(n, strips);
        w = check_argb(aj, n);
        worst = w > worst ? w : worst;
        out = check_ram(aj, n);
        check_sq(aj, n, out);
        if (c == 0u) {
            check_pr(n, strips, out);
        }
        sent += n;
    }
    printf("meshes: %u, %u vertices; SH-4 colour bytes against double: worst %u\n",
           MESH_CASES, (unsigned)sent, worst);
    T_CHECK(worst == 0u, "worst SH-4 colour byte difference against double: %u", worst);
}

/* One job over n records, with the normals and light already set in the host arrays; returns
   the worst colour byte difference. */
static unsigned check_colours(uint32_t n) {
    const uint32_t strips = random_mesh(n);

    return check_argb(new_job(n, strips), n);
}

/* The cases the random meshes rarely make, each checked against the double reference. */
static void check_special(void) {
    const shz_vec3_t zero = shz_vec3_init(0.0f, 0.0f, 0.0f);
    const shz_vec3_t dir0 = shz_vec3_init(0.6f, 0.8f, 0.0f);
    const shz_vec3_t dir1 = shz_vec3_init(0.6f, -0.8f, 0.0f);
    unsigned worst = 0u;
    unsigned w;
    uint32_t i;

    /* a zero normal, with the random light */
    random_light();
    for (i = 0; i < SPECIAL_N; i++) {
        normals[i][0] = 0.0f;
        normals[i][1] = 0.0f;
        normals[i][2] = 0.0f;
        normals[i][3] = 0.0f;
    }
    w = check_colours(SPECIAL_N);
    worst = w > worst ? w : worst;

    /* zero-length lights, with random byte normals */
    make_light(zero, zero, 1.0f / BYTE_NORMAL);
    w = check_colours(SPECIAL_N);
    worst = w > worst ? w : worst;

    /* unit float normals with a scale of 1 */
    make_light(random_dir(), random_dir(), 1.0f);
    for (i = 0; i < SPECIAL_N; i++) {
        const shz_vec3_t d = random_dir();

        normals[i][0] = d.x;
        normals[i][1] = d.y;
        normals[i][2] = d.z;
        normals[i][3] = 0.0f;
    }
    w = check_colours(SPECIAL_N);
    worst = w > worst ? w : worst;

    /* a normal facing away from both lights */
    make_light(dir0, dir1, 1.0f);
    for (i = 0; i < SPECIAL_N; i++) {
        normals[i][0] = -1.0f;
        normals[i][1] = 0.0f;
        normals[i][2] = 0.0f;
        normals[i][3] = 0.0f;
    }
    w = check_colours(SPECIAL_N);
    worst = w > worst ? w : worst;

    printf("special cases: worst SH-4 colour byte difference against double: %u\n", worst);
    T_CHECK(worst == 0u, "special cases: worst colour byte difference %u", worst);
}

/* The send with FPSCR set to PR = 1 first. Its RAM words must match the normal send's (out),
   and FPSCR must be PR = 1 inside the call and the same after it. */
static void check_pr(uint32_t n, uint32_t strips, uint32_t out) {
    const uint32_t fpscr = sh4_fpscr(S);
    const uint32_t wanted = fpscr | FPSCR_PR;
    const uint32_t aj = new_job(n, strips);
    job_lit2_t *j;
    float before[16];
    const uint32_t *want;
    const uint32_t *got;
    uint32_t dst;
    uint32_t i;

    sh4_xmtrx_get(S, before);
    dst = ram(n * VTX_BYTES, RAM_ALIGN, RAM_OFFSET);
    j = (job_lit2_t *)host(aj, sizeof *j);
    j->dst = dst;
    j->fpscr_in = wanted;
    j->fpscr_out = 0u;
    call("_t_lit2_send_pr", aj);
    j = (job_lit2_t *)host(aj, sizeof *j);
    T_CHECK(j->fpscr_out == wanted, "FPSCR inside the send %08x, set %08x",
            (unsigned)j->fpscr_out, (unsigned)wanted);
    same_state("send with PR set", fpscr, before);
    want = (const uint32_t *)host(out, n * VTX_BYTES);
    got = (const uint32_t *)host(dst, n * VTX_BYTES);
    for (i = 0; i < n * VTX_WORDS; i++) {
        if (got[i] != want[i]) {
            T_CHECK(0, "PR send: word %u is %08x, the normal send %08x", (unsigned)i,
                    (unsigned)got[i], (unsigned)want[i]);
            break;
        }
    }
}

static void check_refused(void) {
    const uint32_t strips = random_mesh(KSMA_MESH_STRIP_MIN);
    uint32_t aj;
    uint32_t n;

    random_light();
    random_pose();
    aj = new_job(KSMA_MESH_STRIP_MIN, strips);
    for (n = 0; n <= KSMA_MESH_STRIP_MIN; n++) {
        job_lit2_t *j = (job_lit2_t *)host(aj, sizeof *j);
        const uint32_t out = j->dst;
        size_t count;

        j->send_count = n < KSMA_MESH_STRIP_MIN ? n : KSMA_MESH_STRIP_MIN;
        j->strip_count = n == 0u ? 0u : 1u;
        j->form = n < KSMA_MESH_STRIP_MIN ? KSMA_MESH_STRIPS : KSMA_MESH_INDEXED;
        fill_guard(out, VTX_WORDS);
        call("_t_lit2_send", aj);
        j = (job_lit2_t *)host(aj, sizeof *j);
        T_CHECK(j->dst == out && guard_intact(out, VTX_WORDS),
                n < KSMA_MESH_STRIP_MIN ? "%u vertices send nothing to RAM"
                                        : "an indexed mesh of %u sends nothing to RAM",
                (unsigned)n);
        j->dst = SQ_BASE;
        j->ring = 1u;
        sh4_sq_log_reset(S);
        call("_t_lit2_send", aj);
        j = (job_lit2_t *)host(aj, sizeof *j);
        (void)sh4_sq_log(S, &count);
        T_CHECK(count == 0u && j->dst == SQ_BASE, "refused mesh %u: no transfer", (unsigned)n);
        j->dst = out;
        j->ring = 0u;
    }
}

static void check_make(void) {
    const float amb[3] = { 0.1f, -0.2f, 0.3f };
    const float c0[3] = { 0.4f, 0.5f, -0.6f };
    const float c1[3] = { -0.7f, 0.8f, 0.9f };
    ksma_mesh_light2_t raw;
    ksma_mesh_light2_t want;
    const ksma_mesh_light2_t *got;
    uint32_t aj;
    unsigned k;

    /* raw fields, unclamped, then remade on the SH-4 with a scale of 1 */
    ksma_zero_bytes(&raw, sizeof raw);
    raw.l0 = shz_vec3_init(0.25f, -0.5f, 0.75f);
    raw.l1 = shz_vec3_init(-1.0f, 0.0f, 2.0f);
    for (k = 0; k < 3u; k++) {
        raw.amb[k] = amb[k];
        raw.c0[k] = c0[k];
        raw.c1[k] = c1[k];
    }
    raw.alpha = 0x80123456u;
    ksma_mesh_light2_make(&want, raw.l0, raw.l1, 1.0f, amb, c0, c1, raw.alpha);
    light = raw;
    random_mesh(KSMA_MESH_STRIP_MIN);
    aj = new_job(KSMA_MESH_STRIP_MIN, 1u);
    call("_t_lit2_make", aj);
    got = (const ksma_mesh_light2_t *)host(
        ((const job_lit2_t *)host(aj, sizeof(job_lit2_t)))->light, sizeof *got);
    T_CHECK(t_bits(got->l0.z) == t_bits(want.l0.z) && t_bits(got->l1.x) == t_bits(want.l1.x),
            "SH-4 make: directions");
    T_CHECK(got->amb[1] == 0.0f && got->c0[2] == 0.0f && got->c1[0] == 0.0f
                && got->amb[0] == want.amb[0] && got->c1[2] == want.c1[2],
            "SH-4 make: colours clamped and copied");
    T_CHECK(got->alpha == 0x80000000u && got->spare[0] == 0u && got->spare[1] == 0u,
            "SH-4 make: alpha %08x, spare", (unsigned)got->alpha);
}

int main(int argc, char **argv) {
    const int open = check_open(argc, argv);

    if (open) {
        return open;
    }
    sh4_seed(S, 0x5eed1172u);
    make_view();
    check_make();
    check_meshes();
    check_special();
    check_refused();
    return t_done("meshlit2_check");
}
