/* KOSMOS Maths tests: ksma_mesh.h as the SH-4 runs it

   mesh_check.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   mesh_check <mesh_kernels.elf>
   Meshes are baked on the SH-4 from random sources: one strip of 3, 4, 5 and 40 vertices, then
   random meshes of up to 200 vertices in strips of 3 to 40 (up to a few hundred sent), under
   random matrices that keep every vertex in front. For the strip-ordered SH-4 loop
   (ksma_mesh_send_strips_sh4) and the public call (ksma_mesh_send), against the C form
   with FSRRA, and for the loop's FDIV build against the C form with FDIV; then the same
   mesh baked in the indexed form, for the indexed SH-4 loop (both reciprocals,
   ksma_mesh_send_indexed_sh4) and the public call:
   - the store-queue transfers are the plain C form's words, run on the same machine and
     XMTRX, in order, all eight longwords of each written
   - the queues alternate from the address given, and the address handed back is the last
   - no read touches the 32 bytes before or after the records or the strip list (the
     interpreter's watch), and
     the call issues exactly one PREF per vertex for the queue and one per record from record
     3 to the last, so no prefetch reaches past the array (the watch does not see PREF);
     the indexed loop issues one PREF per vertex, for the queue alone
   - every strip ends with the end-of-strip command: the C form sends it on each strip's
     last vertex, and the loops' words equal the C form's
   - entered with FPSCR.PR = 1, the words are the same and PR = 1 comes back; entered with
     RM = 1 (round to zero), the words are the same and RM = 1 comes back; entered with
     PR = 0, FPSCR comes back as it went in
   Then small meshes of one to four records with a pattern in words 6 and 7, adopted in place
   on the SH-4 (ksma_mesh_adopt), for the indexed loop (both reciprocals, and RM = 1), the
   public call and both C forms:
   - neither the adopt nor any send reads words 6 or 7 of a record (a watch on each), and the
     pattern is unchanged afterwards
   - the loops' words are the C form's, as above
*/

#include <ksma_mesh.h>

#include "sh4_check.h"
#include "mesh_jobs.h"

#define SQ_BASE   0xe0000000u
#define SRC_MAX   200u
#define LIST_MAX  800u
#define MESH_RAM  256u
#define RANDOM_N  40u
#define FPSCR_PR  0x00080000u
#define FPSCR_SZ  0x00100000u
#define FPSCR_RM  0x00000003u

/* Adopted meshes: at most four records, one watch each beside the four around the arrays (the
   interpreter has eight), with a pattern in words 6 and 7. */
#define ADOPT_MAX   4u
#define ADOPT_N     40u
#define SPARE_AT    24u
#define SPARE_BYTES 8u
#define WORD6       0xdeadbeefu
#define WORD7       0x0badf00du

/* How a loop is entered: FPSCR as the check left it, with PR = 1, or with RM = 1. */
#define ENTRY_PLAIN 0
#define ENTRY_PR1   1
#define ENTRY_RM1   2

static ksma_mesh_vtx_t src[SRC_MAX];
static uint16_t list[LIST_MAX];
static uint32_t list_len;
static uint32_t send_count;
static uint32_t mesh_form;      /* the form of the mesh baked last */
static uint32_t mesh_records;   /* records in its baked array */
static uint32_t spare_watch[ADOPT_MAX];   /* words 6 and 7 of each adopted record */
static uint32_t spare_watch_n;

static void random_vertices(uint32_t n) {
    uint32_t i;

    for (i = 0; i < n; i++) {
        src[i].x = t_frand(-3.0f, 3.0f);
        src[i].y = t_frand(-3.0f, 3.0f);
        src[i].z = t_frand(-3.0f, 3.0f);
        src[i].u = t_frand(0.0f, 1.0f);
        src[i].v = t_frand(0.0f, 1.0f);
        src[i].argb = t_rand();
        src[i].cmd = t_rand();
        src[i].spare = t_rand();
    }
}

static void add_strip(uint32_t n, uint32_t nv) {
    uint32_t i;

    list[list_len++] = (uint16_t)n;
    for (i = 0; i < n; i++) {
        list[list_len++] = (uint16_t)(t_rand() % nv);
    }
    send_count += n;
}

/* a turn, a stretch of 0.5 to 2 per axis and a move to depth 20 to 60, column major */
static void random_xmtrx(void) {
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
    m[12] = t_frand(-20.0f, 20.0f);
    m[13] = t_frand(-20.0f, 20.0f);
    m[14] = t_frand(20.0f, 60.0f);
    m[15] = 1.0f;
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

/* Bake the current source on the SH-4 in `form`; returns the job. The records and the strip
   list each have 32 bytes of room on either side, for the watch. */
static uint32_t bake(uint32_t nv, uint32_t form) {
    const uint32_t aj = ram(sizeof(job_mesh_t), 4u, 0);
    job_mesh_t *j = (job_mesh_t *)host(aj, sizeof *j);
    uint32_t hdr[8];
    uint32_t i;

    for (i = 0; i < 8u; i++) {
        hdr[i] = t_rand();
    }
    j->src_vtx = put_words(src, nv * 32u, 32u);
    j->src_count = nv;
    j->src_list = put_words(list, list_len * 2u, 2u);
    j->list_len = list_len;
    mesh_form = form;
    mesh_records = form == KSMA_MESH_INDEXED ? nv : send_count;
    j->form = form;
    j->vtx = ram(mesh_records * 32u + 64u, 32u, 32u);
    j->vtx_cap = mesh_records;
    j->list = ram(list_len * 2u + 64u, 2u, 32u);
    j->list_cap = list_len;
    j->hdr = put_words(hdr, 32u, 32u);
    j->mesh = ram(MESH_RAM, 32u, 0);
    j->view = new_view();
    j->sq = SQ_BASE;
    j->out = ram(send_count * 32u, 32u, 0);
    call("_t_mesh_prepare", aj);
    T_CHECK(j->ok == 1u, "bake on the SH-4");
    return aj;
}

/* The records the loop prefetches. The strip loop: record k + KSMA_MESH_PREF_AHEAD while
   vertex k is sent, for every k whose record exists, so records AHEAD to the last; one more
   PREF would reach past the array. The indexed loop prefetches none. */
static uint32_t want_prefetches(void) {
    const uint32_t ahead = KSMA_MESH_PREF_AHEAD;

    if (mesh_form == KSMA_MESH_INDEXED) {
        return 0u;
    }
    return send_count > ahead ? send_count - ahead : 0u;
}

/* Watch the 32 bytes before and after the records and the strip list, and words 6 and 7 of
   each adopted record. */
static void watch_arrays(const job_mesh_t *j) {
    uint32_t k;

    sh4_watch(S, j->vtx - 32u, j->vtx);
    sh4_watch(S, j->vtx + mesh_records * 32u, j->vtx + mesh_records * 32u + 32u);
    sh4_watch(S, j->list - 32u, j->list);
    sh4_watch(S, j->list + list_len * 2u, j->list + list_len * 2u + 32u);
    for (k = 0; k < spare_watch_n; k++) {
        sh4_watch(S, spare_watch[k], spare_watch[k] + SPARE_BYTES);
    }
}

/* Run `name` to the store queues and compare its transfers with the C form's words. */
static void run_cmp(const char *what, const char *name, uint32_t aj, int entry) {
    job_mesh_t *j = (job_mesh_t *)host(aj, sizeof *j);
    const uint32_t *want = (const uint32_t *)host(j->out, send_count * 32u);
    const sh4_sqflush_t *f;
    size_t n;
    size_t k;
    uint32_t q = SQ_BASE;
    int bad = 0;

    j->sq = SQ_BASE;
    j->fpscr = 0;
    watch_arrays(j);
    sh4_sq_log_reset(S);
    sh4_sq_reset(S, 0xdeadbeefu);
    call(name, aj);
    sh4_watch(S, 0, 0);
    f = sh4_sq_log(S, &n);
    T_CHECK(n == send_count, "%s: %u transfers, %u vertices", what, (unsigned)n,
            (unsigned)send_count);
    if (n != send_count) {
        return;
    }
    for (k = 0; k < n && !bad; k++) {
        uint32_t w;

        q ^= 32u;
        if (f[k].addr != q || f[k].fresh != 0xffu) {
            bad = 1;
            T_CHECK(0, "%s: transfer %u from %08x, written %02x", what, (unsigned)k,
                    (unsigned)f[k].addr, (unsigned)f[k].fresh);
        }
        for (w = 0; w < 8u && !bad; w++) {
            if (f[k].w[w] != want[k * 8u + w]) {
                bad = 1;
                T_CHECK(0, "%s: transfer %u word %u is %08x, the C form %08x", what,
                        (unsigned)k, (unsigned)w, (unsigned)f[k].w[w],
                        (unsigned)want[k * 8u + w]);
            }
        }
    }
    t_checks++;
    T_CHECK(sh4_stats(S)->pref == send_count + want_prefetches(), "%s: %u PREFs, want %u", what,
            (unsigned)sh4_stats(S)->pref, (unsigned)(send_count + want_prefetches()));
    q = send_count % 2u ? SQ_BASE ^ 32u : SQ_BASE;   /* the queue of the last transfer */
    T_CHECK(j->sq == q, "%s: handed back %08x, last %08x", what, (unsigned)j->sq, (unsigned)q);
    if (entry == ENTRY_PR1) {
        T_CHECK((j->fpscr & (FPSCR_PR | FPSCR_SZ)) == FPSCR_PR, "%s: FPSCR %08x after", what,
                (unsigned)j->fpscr);
    } else if (entry == ENTRY_RM1) {
        T_CHECK((j->fpscr & (FPSCR_PR | FPSCR_SZ | FPSCR_RM)) == 1u, "%s: FPSCR %08x after",
                what, (unsigned)j->fpscr);
    } else {
        T_CHECK((sh4_fpscr(S) & (FPSCR_PR | FPSCR_SZ)) == 0u, "%s: FPSCR %08x after", what,
                (unsigned)sh4_fpscr(S));
    }
}

/* The indexed form, both reciprocals, and the public call, under the XMTRX already set. */
static void check_indexed(uint32_t nv, const char *what) {
    const uint32_t aj = bake(nv, KSMA_MESH_INDEXED);
    job_mesh_t *j = (job_mesh_t *)host(aj, sizeof *j);
    char label[96];

    call("_t_mesh_c_fsrra", aj);
    j = (job_mesh_t *)host(aj, sizeof *j);
    j->out -= send_count * 32u;
    snprintf(label, sizeof label, "%s, indexed loop", what);
    run_cmp(label, "_t_mesh_indexed_sh4", aj, ENTRY_PLAIN);
    snprintf(label, sizeof label, "%s, indexed loop, PR = 1", what);
    run_cmp(label, "_t_pr1_mesh_indexed_sh4", aj, ENTRY_PR1);
    snprintf(label, sizeof label, "%s, indexed loop, RM = 1", what);
    run_cmp(label, "_t_rm1_mesh_indexed_sh4", aj, ENTRY_RM1);
    snprintf(label, sizeof label, "%s, indexed, ksma_mesh_send", what);
    run_cmp(label, "_t_mesh_send", aj, ENTRY_PLAIN);
    call("_t_mesh_c_fdiv", aj);
    j = (job_mesh_t *)host(aj, sizeof *j);
    j->out -= send_count * 32u;
    snprintf(label, sizeof label, "%s, indexed loop, FDIV", what);
    run_cmp(label, "_t_mesh_indexed_fdiv_sh4", aj, ENTRY_PLAIN);
    snprintf(label, sizeof label, "%s, indexed loop, FDIV, PR = 1", what);
    run_cmp(label, "_t_pr1_mesh_indexed_fdiv_sh4", aj, ENTRY_PR1);
    snprintf(label, sizeof label, "%s, indexed loop, FDIV, RM = 1", what);
    run_cmp(label, "_t_rm1_mesh_indexed_fdiv_sh4", aj, ENTRY_RM1);
}

static void check_mesh(uint32_t nv, const char *what) {
    const uint32_t aj = bake(nv, KSMA_MESH_STRIPS);
    job_mesh_t *j = (job_mesh_t *)host(aj, sizeof *j);
    char label[96];

    random_xmtrx();
    call("_t_mesh_c_fsrra", aj);
    j = (job_mesh_t *)host(aj, sizeof *j);
    j->out -= send_count * 32u;
    snprintf(label, sizeof label, "%s, strips loop", what);
    run_cmp(label, "_t_mesh_strips_sh4", aj, ENTRY_PLAIN);
    snprintf(label, sizeof label, "%s, strips loop, PR = 1", what);
    run_cmp(label, "_t_pr1_mesh_strips_sh4", aj, ENTRY_PR1);
    snprintf(label, sizeof label, "%s, strips loop, RM = 1", what);
    run_cmp(label, "_t_rm1_mesh_strips_sh4", aj, ENTRY_RM1);
    snprintf(label, sizeof label, "%s, ksma_mesh_send", what);
    run_cmp(label, "_t_mesh_send", aj, ENTRY_PLAIN);
    snprintf(label, sizeof label, "%s, ksma_mesh_send, PR = 1", what);
    run_cmp(label, "_t_pr1_mesh_send", aj, ENTRY_PR1);
    call("_t_mesh_c_fdiv", aj);
    j = (job_mesh_t *)host(aj, sizeof *j);
    j->out -= send_count * 32u;
    snprintf(label, sizeof label, "%s, strips loop, FDIV", what);
    run_cmp(label, "_t_mesh_strips_fdiv_sh4", aj, ENTRY_PLAIN);
    snprintf(label, sizeof label, "%s, strips loop, FDIV, PR = 1", what);
    run_cmp(label, "_t_pr1_mesh_strips_fdiv_sh4", aj, ENTRY_PR1);
    snprintf(label, sizeof label, "%s, strips loop, FDIV, RM = 1", what);
    run_cmp(label, "_t_rm1_mesh_strips_fdiv_sh4", aj, ENTRY_RM1);
    check_indexed(nv, what);
    sh4_alloc_reset(S);
}

/* The source copied to SH-4 RAM with 32 bytes of room either side, words 6 and 7 of each
   record holding the pattern, and adopted there on the SH-4 (ksma_mesh_adopt) under the
   watch; returns the job. */
static uint32_t adopt(uint32_t nv) {
    const uint32_t aj = ram(sizeof(job_mesh_t), 4u, 0);
    job_mesh_t *j = (job_mesh_t *)host(aj, sizeof *j);
    ksma_mesh_vtx_t *rec;
    uint16_t *entries;
    uint32_t hdr[8];
    uint32_t i;

    for (i = 0; i < 8u; i++) {
        hdr[i] = t_rand();
    }
    j->src_vtx = ram(nv * 32u + 64u, 32u, 32u);
    rec = (ksma_mesh_vtx_t *)host(j->src_vtx, nv * 32u);
    for (i = 0; i < nv; i++) {
        rec[i] = src[i];
        rec[i].cmd = WORD6;
        rec[i].spare = WORD7;
        spare_watch[i] = j->src_vtx + i * 32u + SPARE_AT;
    }
    spare_watch_n = nv;
    j->src_count = nv;
    j->src_list = ram(list_len * 2u + 64u, 2u, 32u);
    entries = (uint16_t *)host(j->src_list, list_len * 2u);
    for (i = 0; i < list_len; i++) {
        entries[i] = list[i];
    }
    j->list_len = list_len;
    mesh_form = KSMA_MESH_INDEXED;
    mesh_records = nv;
    j->form = KSMA_MESH_INDEXED;
    j->vtx = j->src_vtx;
    j->vtx_cap = nv;
    j->list = j->src_list;
    j->list_cap = list_len;
    j->hdr = put_words(hdr, 32u, 32u);
    j->mesh = ram(MESH_RAM, 32u, 0);
    j->view = new_view();
    j->sq = SQ_BASE;
    j->out = ram(send_count * 32u, 32u, 0);
    watch_arrays(j);
    call("_t_mesh_adopt", aj);
    sh4_watch(S, 0, 0);
    j = (job_mesh_t *)host(aj, sizeof *j);
    T_CHECK(j->ok == 1u, "adopt on the SH-4");
    return aj;
}

/* 1: words 6 and 7 of every adopted record still hold the pattern. */
static int pattern_kept(const job_mesh_t *j) {
    const ksma_mesh_vtx_t *rec = (const ksma_mesh_vtx_t *)host(j->vtx, mesh_records * 32u);
    uint32_t i;

    for (i = 0; i < mesh_records; i++) {
        if (rec[i].cmd != WORD6 || rec[i].spare != WORD7) {
            return 0;
        }
    }
    return 1;
}

/* The C form named `c_form` to RAM under the watch, then the out address set back. */
static void run_c(const char *c_form, uint32_t aj) {
    job_mesh_t *j = (job_mesh_t *)host(aj, sizeof *j);

    watch_arrays(j);
    call(c_form, aj);
    sh4_watch(S, 0, 0);
    j = (job_mesh_t *)host(aj, sizeof *j);
    j->out -= send_count * 32u;
}

/* An adopted mesh: no send loop, C or SH-4, reads words 6 and 7 of a record (the watch), the
   loops agree with the C form, and the pattern is unchanged. */
static void check_adopted(uint32_t nv, const char *what) {
    const uint32_t aj = adopt(nv);
    char label[96];

    run_c("_t_mesh_c_fsrra", aj);
    snprintf(label, sizeof label, "%s, adopted, indexed loop", what);
    run_cmp(label, "_t_mesh_indexed_sh4", aj, ENTRY_PLAIN);
    snprintf(label, sizeof label, "%s, adopted, indexed loop, RM = 1", what);
    run_cmp(label, "_t_rm1_mesh_indexed_sh4", aj, ENTRY_RM1);
    snprintf(label, sizeof label, "%s, adopted, ksma_mesh_send", what);
    run_cmp(label, "_t_mesh_send", aj, ENTRY_PLAIN);
    run_c("_t_mesh_c_fdiv", aj);
    snprintf(label, sizeof label, "%s, adopted, indexed loop, FDIV", what);
    run_cmp(label, "_t_mesh_indexed_fdiv_sh4", aj, ENTRY_PLAIN);
    T_CHECK(pattern_kept((const job_mesh_t *)host(aj, sizeof(job_mesh_t))),
            "%s, adopted: words 6 and 7 unchanged", what);
    spare_watch_n = 0;
    sh4_alloc_reset(S);
}

int main(int argc, char **argv) {
    static const uint32_t one_strip[] = { 3u, 4u, 5u, 40u };
    const int open = check_open(argc, argv);
    uint32_t i;
    char what[64];

    if (open) {
        return open;
    }
    sh4_seed(S, 0x5eed1234u);
    for (i = 0; i < sizeof one_strip / sizeof one_strip[0]; i++) {
        random_vertices(SRC_MAX);
        list_len = 0;
        send_count = 0;
        add_strip(one_strip[i], SRC_MAX);
        snprintf(what, sizeof what, "one strip of %u", (unsigned)one_strip[i]);
        check_mesh(SRC_MAX, what);
    }
    for (i = 0; i < RANDOM_N; i++) {
        const uint32_t nv = 1u + t_rand() % SRC_MAX;

        random_vertices(nv);
        list_len = 0;
        send_count = 0;
        do {
            add_strip(3u + t_rand() % 38u, nv);
        } while (list_len + 41u < LIST_MAX && t_rand() % 6u != 0u);
        snprintf(what, sizeof what, "random mesh %u (%u sent)", (unsigned)i,
                 (unsigned)send_count);
        check_mesh(nv, what);
    }
    for (i = 0; i < ADOPT_N; i++) {
        const uint32_t nv = 1u + t_rand() % ADOPT_MAX;

        random_vertices(nv);
        list_len = 0;
        send_count = 0;
        do {
            add_strip(3u + t_rand() % 10u, nv);
        } while (list_len + 13u < LIST_MAX && t_rand() % 3u != 0u);
        random_xmtrx();
        snprintf(what, sizeof what, "adopted mesh %u (%u records, %u sent)", (unsigned)i,
                 (unsigned)nv, (unsigned)send_count);
        check_adopted(nv, what);
    }
    return t_done("mesh_check");
}
