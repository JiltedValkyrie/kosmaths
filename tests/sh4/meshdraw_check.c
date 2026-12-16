/* KOSMOS Maths tests: ksma_mesh_draw as the SH-4 runs it

   meshdraw_check.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   meshdraw_check <meshdraw_kernels.elf>
   Meshes of up to 200 vertices in strips of 3 to 40, both forms, are baked on the SH-4 and
   drawn under random turned and stretched matrices that place them well in front (FAST), across
   the near plane, and across a side plane close to the eye (CLIPPED); each FAST mesh is also
   forced down the clipping path. Then a mesh whose every triangle crosses the near plane, the
   bound's worst case. The kernels are built with KSMA_MESH_WALK_MOST 15, so the clipping path
   tops the walk up many times per draw. For each draw, the public call to the store queues
   (the SH-4 loops, the SH-4 strip walk and its write-back) against the same steps in plain C
   to RAM, on the same machine and XMTRX:
   - the same path, the same budget left, and the store-queue transfers are the C form's words
     (header first), in order, all eight longwords written, the queues alternating from the
     address given, and the address handed back the last transfer's
   - one vertex short of the path's need: NO_ROOM, no transfer, budget and address kept
   - no read touches the 32 bytes before or after the records or the strip list
   The random draws run twice: with one header, and with a second header for the clipping
   path (ksma_mesh_set_clip) and the CPU facing test on. The facing decision itself is
   checked against a hand-written reference in tests/host/meshadopt_test.c; here the SH-4
   code is checked against the same walk in plain C.
   And a triangle that crosses the near plane, clipped with too little room: ksma_strips_near_send
   and ksma_strips_near_clip both return KSMA_STRIPS_NEAR_NO_ROOM with no transfer, no word
   written to RAM and the addresses kept; with enough room the same triangle sends 6.
*/

#include <ksma_mesh.h>

#include "sh4_check.h"
#include "meshdraw_jobs.h"

#define SQ_BASE   0xe0000000u
#define SRC_MAX   200u
#define LIST_MAX  800u
#define MESH_RAM  256u
#define RANDOM_N  24u
#define BIG       100000u
#define SIX_TRIS  20u
#define GUARD     0xa5a5a5a5u

static ksma_mesh_vtx_t src[SRC_MAX];
static uint16_t list[LIST_MAX];
static uint32_t list_len;
static uint32_t send_count;
static uint32_t strip_count;
static uint32_t mesh_records;
static uint32_t cpu_cull;       /* 1: meshes baked next get a clipping header and the CPU cull */

static void random_vertex(uint32_t i, float x, float y, float z) {
    src[i].x = x;
    src[i].y = y;
    src[i].z = z;
    src[i].u = t_frand(0.0f, 1.0f);
    src[i].v = t_frand(0.0f, 1.0f);
    src[i].argb = t_rand();
    src[i].cmd = t_rand();
    src[i].spare = t_rand();
}

static void add_strip(uint32_t n, uint32_t nv) {
    uint32_t i;

    list[list_len++] = (uint16_t)n;
    for (i = 0; i < n; i++) {
        list[list_len++] = (uint16_t)(t_rand() % nv);
    }
    send_count += n;
    strip_count++;
}

/* A turn, a stretch of 0.5 to 2 per axis, and a move to (x, y, z), column major. */
static void set_xmtrx(float x, float y, float z) {
    const float a = t_frand(-3.1f, 3.1f);
    const float b = t_frand(-3.1f, 3.1f);
    const float r[3][3] = {
        { cosf(a), -sinf(a) * cosf(b), sinf(a) * sinf(b) },
        { sinf(a), cosf(a) * cosf(b), -cosf(a) * sinf(b) },
        { 0.0f, sinf(b), cosf(b) },
    };
    float m[16];
    uint32_t i;
    uint32_t c;

    for (c = 0; c < 3u; c++) {
        const float s = t_frand(0.5f, 2.0f);

        for (i = 0; i < 3u; i++) {
            m[c * 4u + i] = r[i][c] * s;
        }
        m[c * 4u + 3u] = 0.0f;
    }
    m[12] = x;
    m[13] = y;
    m[14] = z;
    m[15] = 1.0f;
    sh4_xmtrx_set(S, m);
}

static void identity_xmtrx(void) {
    float m[16];
    uint32_t i;

    for (i = 0; i < 16u; i++) {
        m[i] = (i % 5u == 0u) ? 1.0f : 0.0f;
    }
    sh4_xmtrx_set(S, m);
}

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

static uint32_t new_view(void) {
    ksma_mesh_view_t v;

    v.sx = t_frand(200.0f, 600.0f);
    v.sy = v.sx;   /* square pixels: ksma_mesh_view_set asserts it */
    v.cx = 320.0f;
    v.cy = 240.0f;
    v.zs = t_frand(0.5f, 2.0f);
    v.oargb = t_rand();
    v.clip.kx = 1.0f;
    v.clip.ky = 1.0f;
    v.clip.gkx = 2.0f;
    v.clip.gky = 2.0f;
    v.clip.near_z = 1.0f;
    v.clip.far_z = 100.0f;
    v.scale = 0.0f;   /* the test matrices stretch */
    ksma_mesh_view_set(&v);
    return put_words(&v, sizeof v, 4u);
}

/* The budget the clipping path needs, as ksma_mesh_fallback_need gives it. */
static uint32_t fallback_need(void) {
    return 6u * (send_count - 2u * strip_count) + 2u;
}

/* Bake the current source on the SH-4 in `form` and give it a scratch; returns the job. The
   records and the strip list each have 32 bytes of room on either side, for the watch. */
static uint32_t bake(uint32_t nv, uint32_t form) {
    const uint32_t aj = ram(sizeof(job_draw_t), 4u, 0);
    job_draw_t *j = (job_draw_t *)host(aj, sizeof *j);
    uint32_t hdr[8];
    uint32_t i;

    for (i = 0; i < 8u; i++) {
        hdr[i] = t_rand() | 0x80000000u;
    }
    mesh_records = form == KSMA_MESH_INDEXED ? nv : send_count;
    j->src_vtx = put_words(src, nv * 32u, 32u);
    j->src_count = nv;
    j->src_list = put_words(list, list_len * 2u, 2u);
    j->list_len = list_len;
    j->form = form;
    j->vtx = ram(mesh_records * 32u + 64u, 32u, 32u);
    j->vtx_cap = mesh_records;
    j->list = ram(list_len * 2u + 64u, 2u, 32u);
    j->list_cap = list_len;
    j->hdr = put_words(hdr, 32u, 32u);
    for (i = 0; i < 8u; i++) {
        hdr[i] = t_rand() | 0x40000000u;
    }
    j->hdr_clip = cpu_cull ? put_words(hdr, 32u, 32u) : 0u;
    j->cpu_cull = cpu_cull;
    j->mesh = ram(MESH_RAM, 32u, 0);
    j->view = new_view();
    j->xf = ram(mesh_records * 32u, 32u, 0);
    j->codes = ram(mesh_records, 1u, 0);
    j->argb = ram(mesh_records * 4u, 4u, 0);
    j->cap = mesh_records;
    j->out = ram(fallback_need() * 32u + 64u, 32u, 0);
    call("_t_draw_prepare", aj);
    T_CHECK(j->ok == 1u, "bake on the SH-4");
    return aj;
}

static void watch_mesh(const job_draw_t *j) {
    sh4_watch(S, j->vtx - 32u, j->vtx);
    sh4_watch(S, j->vtx + mesh_records * 32u, j->vtx + mesh_records * 32u + 32u);
    sh4_watch(S, j->list - 32u, j->list);
    sh4_watch(S, j->list + list_len * 2u, j->list + list_len * 2u + 32u);
}

/* Compare the store-queue transfers with `want` (n_vtx 32-byte blocks). */
static void same_transfers(const char *what, const uint32_t *want, uint32_t n_vtx) {
    const sh4_sqflush_t *f;
    size_t n;
    size_t k;
    uint32_t q = SQ_BASE;

    f = sh4_sq_log(S, &n);
    T_CHECK(n == n_vtx, "%s: %u transfers, the C form %u", what, (unsigned)n,
            (unsigned)n_vtx);
    if (n != n_vtx) {
        return;
    }
    for (k = 0; k < n; k++) {
        uint32_t w;

        q ^= 32u;
        if (f[k].addr != q || f[k].fresh != 0xffu) {
            T_CHECK(0, "%s: transfer %u from %08x, written %02x", what, (unsigned)k,
                    (unsigned)f[k].addr, (unsigned)f[k].fresh);
            return;
        }
        for (w = 0; w < 8u; w++) {
            if (f[k].w[w] != want[k * 8u + w]) {
                T_CHECK(0, "%s: transfer %u word %u is %08x, the C form %08x", what,
                        (unsigned)k, (unsigned)w, (unsigned)f[k].w[w],
                        (unsigned)want[k * 8u + w]);
                return;
            }
        }
    }
    t_checks++;
}

/* One draw with `budget` and `how`: the C form to RAM, then the public call to the store
   queues, compared. Returns the path. */
static int check_draw(uint32_t aj, uint32_t budget, uint32_t how, const char *what) {
    job_draw_t *j = (job_draw_t *)host(aj, sizeof *j);
    const uint32_t out = j->out;
    uint32_t ref_path;
    uint32_t ref_budget;
    uint32_t words;
    const uint32_t *want;

    j->budget = budget;
    j->how = how;
    call("_t_draw_ref", aj);
    j = (job_draw_t *)host(aj, sizeof *j);
    ref_path = j->path;
    ref_budget = j->budget;
    words = (j->out - out) / 4u;
    j->out = out;
    want = (const uint32_t *)host(out, words * 4u + 4u);

    j->budget = budget;
    j->sq = SQ_BASE;
    j->path = 0xffu;
    watch_mesh(j);
    sh4_sq_log_reset(S);
    sh4_sq_reset(S, 0xdeadbeefu);
    call("_t_draw_sq", aj);
    sh4_watch(S, 0, 0);
    j = (job_draw_t *)host(aj, sizeof *j);
    T_CHECK(j->path == ref_path, "%s: path %u, the C form %u", what, (unsigned)j->path,
            (unsigned)ref_path);
    T_CHECK(j->budget == ref_budget, "%s: budget left %u, the C form %u", what,
            (unsigned)j->budget, (unsigned)ref_budget);
    same_transfers(what, want, words / 8u);
    T_CHECK(j->sq == ((words / 8u) % 2u ? SQ_BASE ^ 32u : SQ_BASE),
            "%s: handed back %08x after %u transfers", what, (unsigned)j->sq,
            (unsigned)(words / 8u));
    return (int)ref_path;
}

/* The path at `budget`, then one vertex short of its need. */
static void check_paths(uint32_t aj, uint32_t how, const char *what, unsigned *counts) {
    char label[96];
    const int path = check_draw(aj, BIG, how, what);
    uint32_t need;

    counts[path]++;
    if (path == KSMA_MESH_CULLED) {
        return;
    }
    need = path == KSMA_MESH_FAST ? send_count : fallback_need();
    snprintf(label, sizeof label, "%s, one short", what);
    T_CHECK(check_draw(aj, need - 1u, how, label) == KSMA_MESH_NO_ROOM,
            "%s: one short is NO_ROOM", what);
    snprintf(label, sizeof label, "%s, exactly the need", what);
    T_CHECK(check_draw(aj, need, how, label) == path, "%s: exactly the need", what);
}

static void random_mesh(uint32_t nv) {
    uint32_t i;

    for (i = 0; i < nv; i++) {
        random_vertex(i, t_frand(-3.0f, 3.0f), t_frand(-3.0f, 3.0f), t_frand(-3.0f, 3.0f));
    }
    list_len = 0;
    send_count = 0;
    strip_count = 0;
    do {
        add_strip(3u + t_rand() % 38u, nv);
    } while (list_len + 41u < LIST_MAX && t_rand() % 6u != 0u);
}

static void check_random(unsigned *counts) {
    uint32_t i;
    char what[96];

    for (i = 0; i < RANDOM_N; i++) {
        const uint32_t nv = 1u + t_rand() % SRC_MAX;
        const uint32_t form = (i & 1u) ? KSMA_MESH_INDEXED : KSMA_MESH_STRIPS;
        uint32_t aj;
        float z;

        random_mesh(nv);
        aj = bake(nv, form);
        set_xmtrx(t_frand(-10.0f, 10.0f), t_frand(-10.0f, 10.0f), t_frand(30.0f, 60.0f));
        snprintf(what, sizeof what, "mesh %u in front", (unsigned)i);
        check_paths(aj, KSMA_MESH_DRAW_AUTO, what, counts);
        snprintf(what, sizeof what, "mesh %u in front, forced", (unsigned)i);
        check_paths(aj, KSMA_MESH_DRAW_FALLBACK, what, counts);
        set_xmtrx(t_frand(-1.0f, 1.0f), t_frand(-1.0f, 1.0f), t_frand(-1.0f, 4.0f));
        snprintf(what, sizeof what, "mesh %u across near", (unsigned)i);
        check_paths(aj, KSMA_MESH_DRAW_AUTO, what, counts);
        z = t_frand(3.0f, 8.0f);
        set_xmtrx(z * t_frand(1.0f, 1.8f), 0.0f, z);
        snprintf(what, sizeof what, "mesh %u across a side", (unsigned)i);
        check_paths(aj, KSMA_MESH_DRAW_AUTO, what, counts);
        sh4_alloc_reset(S);
    }
}

/* Strips of 3 whose third corner is behind the near plane: each triangle costs 6. */
static uint32_t six_mesh(void) {
    uint32_t i;

    list_len = 0;
    send_count = 0;
    strip_count = 0;
    for (i = 0; i < SIX_TRIS; i++) {
        const float x = t_frand(-2.0f, 2.0f);
        const float y = t_frand(-2.0f, 2.0f);

        random_vertex(3u * i, x, y, 5.0f);
        random_vertex(3u * i + 1u, x + 0.5f, y, 5.0f);
        random_vertex(3u * i + 2u, x, y + 0.5f, 0.5f);
        list[list_len++] = 3u;
        list[list_len++] = (uint16_t)(3u * i);
        list[list_len++] = (uint16_t)(3u * i + 1u);
        list[list_len++] = (uint16_t)(3u * i + 2u);
        send_count += 3u;
        strip_count++;
    }
    return bake(3u * SIX_TRIS, KSMA_MESH_STRIPS);
}

static void check_worst_case(unsigned *counts) {
    const uint32_t aj = six_mesh();
    job_draw_t *j;

    identity_xmtrx();
    check_paths(aj, KSMA_MESH_DRAW_AUTO, "every triangle costs 6", counts);
    j = (job_draw_t *)host(aj, sizeof *j);
    j->budget = BIG;
    j->how = KSMA_MESH_DRAW_AUTO;
    call("_t_draw_ref", aj);
    j = (job_draw_t *)host(aj, sizeof *j);
    T_CHECK(BIG - j->budget == 6u * SIX_TRIS, "worst case: %u vertices, want %u",
            (unsigned)(BIG - j->budget), (unsigned)(6u * SIX_TRIS));
    sh4_alloc_reset(S);
}

/* A clip with too little room writes nothing, to the store queues or to RAM. */
static void check_near_no_room(void) {
    const uint32_t aj = six_mesh();
    job_draw_t *j = (job_draw_t *)host(aj, sizeof *j);
    const uint32_t out = j->out;
    uint32_t *o = (uint32_t *)host(out, 64u * 32u);
    const sh4_sqflush_t *f;
    size_t n;
    uint32_t i;
    int clean = 1;

    identity_xmtrx();
    for (i = 0; i < 64u * 8u; i++) {
        o[i] = GUARD;
    }
    j->sq = SQ_BASE;
    sh4_sq_log_reset(S);
    sh4_sq_reset(S, 0xdeadbeefu);
    call("_t_near_no_room", aj);
    j = (job_draw_t *)host(aj, sizeof *j);
    o = (uint32_t *)host(out, 64u * 32u);
    for (i = 0; i < 64u * 8u; i++) {
        clean &= o[i] == GUARD;
    }
    f = sh4_sq_log(S, &n);
    T_CHECK(j->ok == 1u, "the walk hands the first triangle back");
    T_CHECK(j->near_sq == KSMA_STRIPS_NEAR_NO_ROOM && j->sq == SQ_BASE,
            "near_send with no room: %08x, address %08x", (unsigned)j->near_sq,
            (unsigned)j->sq);
    T_CHECK(j->near_ram == KSMA_STRIPS_NEAR_NO_ROOM && j->out == out && clean,
            "near_clip to RAM with no room writes nothing");
    T_CHECK(j->near_fit == 6u && n == 6u, "with room: %u sent, %u transfers",
            (unsigned)j->near_fit, (unsigned)n);
    T_CHECK(n == 6u && f[0].addr == (SQ_BASE ^ 32u), "the first transfer after no room");
    sh4_alloc_reset(S);
}

int main(int argc, char **argv) {
    const int open = check_open(argc, argv);
    unsigned counts[4] = { 0u, 0u, 0u, 0u };

    if (open) {
        return open;
    }
    sh4_seed(S, 0x5eed2468u);
    check_random(counts);
    cpu_cull = 1u;   /* the same checks with a clipping header and the CPU facing test */
    check_random(counts);
    cpu_cull = 0u;
    check_worst_case(counts);
    check_near_no_room();
    printf("draws: %u culled, %u fast, %u clipped\n", counts[KSMA_MESH_CULLED],
           counts[KSMA_MESH_FAST], counts[KSMA_MESH_CLIPPED]);
    T_CHECK(counts[KSMA_MESH_FAST] > 0u && counts[KSMA_MESH_CLIPPED] > 0u, "both paths run");
    return t_done("meshdraw_check");
}
