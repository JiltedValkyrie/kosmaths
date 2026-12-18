/* KOSMOS Maths tests: ksma_mesh_ram.h as the SH-4 runs it

   mesh_ram_check.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   mesh_ram_check <mesh_ram_kernels.elf>
   Streams of 1 to 9 vertices, then random streams of up to 400, with random strip ends,
   positions in front of the eye under random matrices, and random carried words. XMTRX is a
   random matrix with a random view's projection folded in on the SH-4 (t_meshr_apply). For
   each stream, against the plain C form (ksma_meshr_send_c) run on the same machine and XMTRX:
   - to the tile accelerator (the loop and the public call): one transfer per vertex, from the
     two queues in turn starting at the address given, all eight longwords of each written,
     the words the C form's, word 0 the end-of-strip command exactly where the stream marks a
     strip's end; the address handed back is the last transfer's
   - to RAM (the loop and the public call): one transfer per vertex at 32-byte steps from the
     address given plus 32, the same words; the address handed back is the last
   - to two RAM buffers (the loop, and the public call with the two in step and out of step):
     the same words at both, in order; out of step, the whole stream to the first, then to the
     second
   - one PREF per vertex for each destination and one per block read, so the prefetch of the
     stream stops KSMA_MESHR_PREF_AHEAD blocks past the last block read
   - no read touches the 32 bytes before or after the stream (the interpreter's watch)
   - entered with FPSCR.PR = 1 or RM = 1, the same words, and the mode handed back; entered
     with PR = 0, FPSCR comes back as it went in
   - the lit form (ksma_mesh_ram_lit.h) the same way against ksma_meshr_lit_send_c, with three
     stream PREFs every two vertices and the intensity word within LIT_TOL (FIPR against a
     plain sum)
*/

#include <ksma_mesh_ram.h>
#include <ksma_mesh_ram_lit.h>

#include "sh4_check.h"
#include "mesh_ram_jobs.h"

#define SQ_BASE   0xe0000000u
#define RAM_A     0xe0100000u   /* a queue address for RAM, as ksma_meshr_ram_addr gives */
#define RAM_B     0xe0300000u   /* a second, in step with RAM_A */
#define RAM_B_OFF 0xe0300020u   /* a second, out of step */
#define N_MAX     400u
#define SMALL_N   9u
#define RANDOM_N  60u
#define FPSCR_PR  0x00080000u
#define FPSCR_SZ  0x00100000u
#define FPSCR_RM  0x00000003u

#define LIT_WORD  6u            /* the intensity word of a lit vertex */
#define LIT_TOL   1.0e-5f       /* FIPR on the SH-4 against the C form's plain sum */

#define ENTRY_PLAIN 0
#define ENTRY_PR1   1
#define ENTRY_RM1   2

static ksma_meshr_blk_t stream[N_MAX + 1u];
static uint8_t eol[N_MAX];
static uint32_t lit_stream[10u * (N_MAX + 1u)] __attribute__((aligned(32)));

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

static uint32_t put_words(const void *from, uint32_t bytes, uint32_t align, uint32_t room) {
    const uint32_t a = ram(bytes, align, room);
    const uint8_t *s = (const uint8_t *)from;
    uint8_t *d = (uint8_t *)host(a, bytes);
    uint32_t i;

    for (i = 0; i < bytes; i++) {
        d[i] = s[i];
    }
    return a;
}

static uint32_t new_view(void) {
    static const ksma_mesh_view_t zero;
    ksma_mesh_view_t v = zero;

    v.sx = t_frand(200.0f, 600.0f);
    v.sy = v.sx;
    v.cx = 320.0f;
    v.cy = 240.0f;
    v.zs = t_frand(0.5f, 2.0f);
    return put_words(&v, sizeof v, 4u, 0u);
}

/* A stream of n random vertices, strips ending at random, the last vertex always an end. */
static void random_stream(uint32_t n) {
    uint32_t i;

    for (i = 0; i < n; i++) {
        eol[i] = (uint8_t)(i + 1u == n || t_rand() % 5u == 0u);
        ksma_meshr_put(stream, i, t_frand(-3.0f, 3.0f), t_frand(-3.0f, 3.0f),
                       t_frand(-3.0f, 3.0f), eol[i], t_rand(), t_rand(), t_rand(), t_rand());
    }
    ksma_meshr_put_pad(stream, n);
}

/* The job for the current stream, the stream in SH-4 RAM with 32 bytes of room either side,
   XMTRX a random matrix with a random view folded in, and the C form's words at out. */
static uint32_t new_job(uint32_t n) {
    const uint32_t aj = ram(sizeof(job_meshr_t), 4u, 0);
    job_meshr_t *j = (job_meshr_t *)host(aj, sizeof *j);
    const uint32_t blocks = ksma_meshr_blocks(n);

    j->blk = put_words(stream, blocks * 32u, 32u, 32u);
    j->lit = 0u;
    j->light = 0u;
    j->n = n;
    j->view = new_view();
    j->out = ram(n * 32u, 32u, 0);
    random_xmtrx();
    call("_t_meshr_apply", aj);
    j = (job_meshr_t *)host(aj, sizeof *j);
    j->out -= 32u;
    call("_t_meshr_c", aj);
    j = (job_meshr_t *)host(aj, sizeof *j);
    j->out -= (n - 1u) * 32u;   /* back to the first record */
    return aj;
}

/* Transfer k of the log against the C form's record r; fresh 1 when all eight longwords must
   have been written since the queue's last transfer. */
static int same_word(uint32_t got, uint32_t want, uint32_t w, int lit) {
    float a;
    float b;

    if (got == want) {
        return 1;
    }
    if (!lit || w != LIT_WORD) {
        return 0;
    }
    a = ksma_meshr_bitsf_(got);
    b = ksma_meshr_bitsf_(want);
    return fabsf(a - b) <= LIT_TOL;
}

static int same_record(const char *what, const sh4_sqflush_t *f, uint32_t k, uint32_t addr,
                       const uint32_t *want, uint32_t r, int fresh, int lit) {
    uint32_t w;

    if (f[k].addr != addr || (fresh && f[k].fresh != 0xffu)) {
        T_CHECK(0, "%s: transfer %u to %08x, want %08x, written %02x", what, (unsigned)k,
                (unsigned)f[k].addr, (unsigned)addr, (unsigned)f[k].fresh);
        return 0;
    }
    for (w = 0; w < 8u; w++) {
        if (!same_word(f[k].w[w], want[r * 8u + w], w, lit)) {
            T_CHECK(0, "%s: transfer %u word %u is %08x, the C form %08x", what, (unsigned)k,
                    (unsigned)w, (unsigned)f[k].w[w], (unsigned)want[r * 8u + w]);
            return 0;
        }
    }
    if ((want[r * 8u] == KSMA_MESH_VERTEX_EOL) != (eol[r] != 0u)) {
        T_CHECK(0, "%s: vertex %u's command %08x, end of strip %u", what, (unsigned)r,
                (unsigned)want[r * 8u], (unsigned)eol[r]);
        return 0;
    }
    return 1;
}

static void check_fpscr(const char *what, const job_meshr_t *j, int entry) {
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

/* Destinations of a run: the tile accelerator's ring, one RAM buffer, two in one pass, or two
   one after the other. */
enum {
    DEST_TA,
    DEST_RAM,
    DEST_RAM2,
    DEST_RAM_TWICE
};

static void run(const char *what, const char *name, uint32_t aj, int dest, int entry) {
    job_meshr_t *j = (job_meshr_t *)host(aj, sizeof *j);
    const uint32_t n = j->n;
    const uint32_t *want = (const uint32_t *)host(j->out, n * 32u);
    const uint32_t blk = j->blk;
    const uint32_t bytes = j->lit ? ksma_meshr_lit_words(n) * 4u : ksma_meshr_blocks(n) * 32u;
    const uint32_t per = dest == DEST_RAM2 || dest == DEST_RAM_TWICE ? 2u : 1u;
    const sh4_sqflush_t *f;
    size_t got;
    uint32_t k;
    uint32_t q = SQ_BASE;
    int ok = 1;

    j->sq = SQ_BASE;
    j->ram = RAM_A - 32u;
    j->ram_b = (dest == DEST_RAM_TWICE ? RAM_B_OFF : RAM_B) - 32u;
    j->fpscr = 0;
    sh4_watch(S, blk - 32u, blk);
    sh4_watch(S, blk + bytes, blk + bytes + 32u);
    sh4_sq_log_reset(S);
    sh4_sq_reset(S, 0xdeadbeefu);
    call(name, aj);
    sh4_watch(S, 0, 0);
    j = (job_meshr_t *)host(aj, sizeof *j);
    f = sh4_sq_log(S, &got);
    T_CHECK(got == n * per, "%s: %u transfers, want %u", what, (unsigned)got,
            (unsigned)(n * per));
    if (got != n * per) {
        return;
    }
    for (k = 0; k < n && ok; k++) {
        if (dest == DEST_TA) {
            q ^= 32u;
            ok = same_record(what, f, k, q, want, k, 1, j->lit);
        } else if (dest == DEST_RAM) {
            ok = same_record(what, f, k, RAM_A + k * 32u, want, k, 1, j->lit);
        } else if (dest == DEST_RAM2) {
            ok = same_record(what, f, 2u * k, RAM_A + k * 32u, want, k, 1, j->lit)
                 && same_record(what, f, 2u * k + 1u, RAM_B + k * 32u, want, k, 0, j->lit);
        } else {
            ok = same_record(what, f, k, RAM_A + k * 32u, want, k, 1, j->lit)
                 && same_record(what, f, n + k, RAM_B_OFF + k * 32u, want, k, 1, j->lit);
        }
    }
    t_checks++;
    {
        const uint32_t sends = per == 2u && dest == DEST_RAM_TWICE ? 2u : 1u;
        /* the lit loop prefetches the stream three times every two vertices: two in the
           first step, one in the second */
        const uint32_t reads = j->lit ? n + (n + 1u) / 2u : n;
        const uint32_t prefs = n * per + reads * sends;

        T_CHECK(sh4_stats(S)->pref == prefs, "%s: %u PREFs, want %u", what,
                (unsigned)sh4_stats(S)->pref, (unsigned)prefs);
    }
    if (dest == DEST_TA) {
        q = n % 2u ? SQ_BASE ^ 32u : SQ_BASE;
        T_CHECK(j->sq == q, "%s: handed back %08x, last %08x", what, (unsigned)j->sq,
                (unsigned)q);
    } else {
        T_CHECK(j->ram == RAM_A + (n - 1u) * 32u, "%s: handed back %08x", what,
                (unsigned)j->ram);
    }
    if (per == 2u) {
        const uint32_t b = dest == DEST_RAM_TWICE ? RAM_B_OFF : RAM_B;

        T_CHECK(j->ram_b == b + (n - 1u) * 32u, "%s: second handed back %08x", what,
                (unsigned)j->ram_b);
    }
    check_fpscr(what, j, entry);
}

static void check_stream(uint32_t n, const char *what) {
    uint32_t aj;
    char label[96];

    random_stream(n);
    aj = new_job(n);
#define RUN(tail, name, dest, entry)                                  \
    snprintf(label, sizeof label, "%s, %s", what, tail);              \
    run(label, name, aj, dest, entry)
    RUN("TA loop", "_t_meshr_ta_sh4", DEST_TA, ENTRY_PLAIN);
    RUN("TA loop, PR = 1", "_t_pr1_meshr_ta_sh4", DEST_TA, ENTRY_PR1);
    RUN("TA loop, RM = 1", "_t_rm1_meshr_ta_sh4", DEST_TA, ENTRY_RM1);
    RUN("ksma_meshr_send_ta", "_t_meshr_send_ta", DEST_TA, ENTRY_PLAIN);
    RUN("RAM loop", "_t_meshr_ram_sh4", DEST_RAM, ENTRY_PLAIN);
    RUN("RAM loop, RM = 1", "_t_rm1_meshr_ram_sh4", DEST_RAM, ENTRY_RM1);
    RUN("ksma_meshr_send_ram", "_t_meshr_send_ram", DEST_RAM, ENTRY_PLAIN);
    RUN("two-buffer loop", "_t_meshr_ram2_sh4", DEST_RAM2, ENTRY_PLAIN);
    RUN("two-buffer loop, PR = 1", "_t_pr1_meshr_ram2_sh4", DEST_RAM2, ENTRY_PR1);
    RUN("ksma_meshr_send_ram2", "_t_meshr_send_ram2", DEST_RAM2, ENTRY_PLAIN);
    RUN("ksma_meshr_send_ram2, out of step", "_t_meshr_send_ram2", DEST_RAM_TWICE,
        ENTRY_PLAIN);
#undef RUN
    sh4_alloc_reset(S);
}

/* A lit stream of n vertices: the positions, strip ends and texture coordinates random, the
   normals random unit vectors; a random light in SH-4 RAM. */
static void random_lit_stream(uint32_t n) {
    uint32_t i;

    for (i = 0; i < n; i++) {
        const float pos[3] = { t_frand(-3.0f, 3.0f), t_frand(-3.0f, 3.0f), t_frand(-3.0f, 3.0f) };
        float nrm[3] = { t_frand(-1.0f, 1.0f), t_frand(-1.0f, 1.0f), t_frand(-1.0f, 1.0f) };
        const float len = sqrtf(nrm[0] * nrm[0] + nrm[1] * nrm[1] + nrm[2] * nrm[2]) + 1e-6f;

        nrm[0] /= len;
        nrm[1] /= len;
        nrm[2] /= len;
        eol[i] = (uint8_t)(i + 1u == n || t_rand() % 5u == 0u);
        ksma_meshr_lit_put(lit_stream, i, pos, eol[i], nrm, t_frand(0.0f, 4.0f),
                           t_frand(0.0f, 4.0f));
    }
    ksma_meshr_lit_put_pad(lit_stream, n);
}

static uint32_t new_lit_job(uint32_t n) {
    const uint32_t aj = ram(sizeof(job_meshr_t), 4u, 0);
    job_meshr_t *j = (job_meshr_t *)host(aj, sizeof *j);
    const float dir[3] = { 0.48f, -0.6f, 0.64f };
    ksma_mesh_light_t light;

    ksma_mesh_light_make(&light, dir, t_frand(0.2f, 0.8f), t_frand(0.0f, 0.2f));
    j->blk = put_words(lit_stream, ksma_meshr_lit_words(n) * 4u, 32u, 32u);
    j->lit = 1u;
    j->light = put_words(&light, sizeof light, 8u, 32u);   /* clear of the stream's watch */
    j->n = n;
    j->view = new_view();
    j->out = ram(n * 32u, 32u, 0);
    random_xmtrx();
    call("_t_meshr_apply", aj);
    j = (job_meshr_t *)host(aj, sizeof *j);
    j->out -= 32u;
    call("_t_meshrl_c", aj);
    j = (job_meshr_t *)host(aj, sizeof *j);
    j->out -= (n - 1u) * 32u;
    return aj;
}

static void check_lit_stream(uint32_t n, const char *what) {
    uint32_t aj;
    char label[96];

    random_lit_stream(n);
    aj = new_lit_job(n);
#define RUN(tail, name, dest, entry)                                  \
    snprintf(label, sizeof label, "%s, lit, %s", what, tail);         \
    run(label, name, aj, dest, entry)
    RUN("TA loop", "_t_meshrl_ta_sh4", DEST_TA, ENTRY_PLAIN);
    RUN("TA loop, PR = 1", "_t_pr1_meshrl_ta_sh4", DEST_TA, ENTRY_PR1);
    RUN("TA loop, RM = 1", "_t_rm1_meshrl_ta_sh4", DEST_TA, ENTRY_RM1);
    RUN("ksma_meshr_lit_send_ta", "_t_meshrl_send_ta", DEST_TA, ENTRY_PLAIN);
    RUN("RAM loop", "_t_meshrl_ram_sh4", DEST_RAM, ENTRY_PLAIN);
    RUN("ksma_meshr_lit_send_ram", "_t_meshrl_send_ram", DEST_RAM, ENTRY_PLAIN);
#undef RUN
    sh4_alloc_reset(S);
}

int main(int argc, char **argv) {
    const int open = check_open(argc, argv);
    uint32_t i;
    char what[64];

    if (open) {
        return open;
    }
    sh4_seed(S, 0x5eed4321u);
    for (i = 1; i <= SMALL_N; i++) {
        snprintf(what, sizeof what, "%u vertices", (unsigned)i);
        check_stream(i, what);
        check_lit_stream(i, what);
    }
    for (i = 0; i < RANDOM_N; i++) {
        const uint32_t n = 1u + t_rand() % N_MAX;

        snprintf(what, sizeof what, "random stream %u (%u vertices)", (unsigned)i, (unsigned)n);
        check_stream(n, what);
        check_lit_stream(n, what);
    }
    return t_done("mesh_ram_check");
}
