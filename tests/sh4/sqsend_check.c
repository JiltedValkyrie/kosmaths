/* KOSMOS Maths tests: ksma_sqsend.h as the SH-4 runs it

   sqsend_check.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   sqsend_check <sqsend_kernels.elf> [--alias-only]   (sqsendnd_check.c: the same against the NDEBUG build)
   Every sender runs in the interpreter, whose store queues log each 32-byte transfer (sh4run.h). For each sender:
   - the transfers are the words of its C reference, in order, all 32 bytes of each ("bit-identical: yes" now means this run)
   - the queues alternate SQ1, SQ0, SQ1 .. from the address given, and the sender returns the last one it used
   - the 32-byte senders write all eight longwords of every transfer (none is left from the queue's last use)
   - entered with FPSCR.PR = 1 (a double just before), every asm sender gives the same words and hands back the caller's FPSCR
   - the defaults: records off a multiple of 8 go through the plain C path (no fault), a flags word that is not
     PVR_CMD_VERTEX stops a debug build (KSMA_SQSEND_STAMP 0), the stamp kernels send PVR_CMD_VERTEX whatever the record holds
   - the aliasing case (t_alias_*): a buffer filled through uint64_t is sent as it was filled, both times
   - headers between strips (t_hdr_strip): header, strip, header, strip in one run, every transfer's eight words in order
   - a header before each 16-byte sender (t_hdr_16b), and a header sent with FPSCR.PR = 1 giving FPSCR back unchanged (t_hdr_fpscr)
   --alias-only runs the last part alone, for an ELF built from an older header that has no other sender of this file.
   The 16-byte senders leave words 4, 5 and 7 of the queue from an earlier vertex: they are checked with queues that keep their
   contents (the SH7750's behaviour) and reported, not failed, with queues that do not.
*/

#include <ksma_sqsend.h>

#include "sh4_check.h"
#include "sqsend_jobs.h"

#ifdef SQSEND_CHECK_NDEBUG
#define CHECK_NAME "sqsendnd_check"
#else
#define CHECK_NAME "sqsend_check"
#endif

#define SQ_BASE 0xe0000000u
#define MAXREC  1024u
#define NV      64u

static ksma_sqsend_rec_t want_buf[MAXREC], recs[2u * NV];
static ksma_sqsend_mvtx_t mv[2u * NV];
static ksma_sqsend_gvtx_t gv[2u * NV];
static uint16_t idx[MAXREC];
static ksma_sqsend_ref_t want;

static void want_reset(void) { ksma_sqsend_ref_init(&want, want_buf, MAXREC); }

static void fill_recs(int flags_kind) {   /* 0: PVR_CMD_VERTEX; 1: any word; 2: PVR_CMD_VERTEX, the odd ones PVR_CMD_VERTEX_EOL */
    uint32_t k, w;
    for (k = 0; k < 2u * NV; k++) {
        uint32_t *p = (uint32_t *)(void *)&recs[k];
        for (w = 0; w < 8u; w++) p[w] = t_rand();
        p[0] = flags_kind == 1 ? t_rand() : flags_kind == 2 && (k & 1u) ? KSMA_SQSEND_CMD_EOL : KSMA_SQSEND_CMD_VTX;
    }
}
static void fill_small(void) {
    uint32_t k;
    for (k = 0; k < 2u * NV; k++) {
        mv[k].x = t_float(t_rand()); mv[k].y = t_float(t_rand()); mv[k].iw = t_float(t_rand()); mv[k].argb = t_rand();
        gv[k].x = t_float(t_rand()); gv[k].y = t_float(t_rand()); gv[k].iw = t_float(t_rand()); gv[k].u = t_float(t_rand());
        gv[k].v = t_float(t_rand()); gv[k].argb = t_rand(); gv[k].u2 = t_float(t_rand()); gv[k].v2 = t_float(t_rand());
    }
}
static void fill_idx(uint32_t n) { uint32_t k; for (k = 0; k < n; k++) idx[k] = (uint16_t)(t_rand() % NV); }

/* copy host data into the interpreter's RAM; `off` past a multiple of 32 */
static uint32_t put(const void *src, uint32_t bytes, uint32_t off) {
    const uint32_t a = ram(bytes + 32u, 32, off);
    memcpy(host(a, bytes), src, bytes);
    return a;
}
static job_sq_t *job(uint32_t *aj) {
    *aj = ram(sizeof(job_sq_t), 4, 0);
    job_sq_t *j = (job_sq_t *)host(*aj, sizeof *j);
    memset(j, 0, sizeof *j);
    j->sq = SQ_BASE;
    return j;
}

/* run `name`, then compare the store-queue log with `want` */
static void run_cmp(const char *what, const char *name, uint32_t aj, int full) {
    const job_sq_t *j = (const job_sq_t *)host(aj, sizeof *j);
    const sh4_sqflush_t *f;
    size_t n, k;
    uint32_t q = j->sq;
    int bad = 0;

    sh4_sq_log_reset(S);
    call(name, aj);
    f = sh4_sq_log(S, &n);
    T_CHECK(!want.overflow, "%s: the reference overflowed", what);
    T_CHECK(n == want.n, "%s: %u transfers, the reference has %u", what, (unsigned)n, (unsigned)want.n);
    if (n != want.n) return;
    /* The queue is address bit 5. The batch senders walk the address on (a store-queue address names the bus address of the
       transfer, bits 25 .. 5, and the TA takes vertices anywhere in its first 8 MB), so only the bit and the window are checked. */
    for (k = 0; k < n; k++) {
        q ^= 32u;
        if (((f[k].addr ^ q) & 32u) || f[k].addr < SQ_BASE || f[k].addr >= SQ_BASE + 0x00800000u) {
            if (!bad++) T_CHECK(0, "%s: transfer %u from %08x, want queue %u inside the TA's window", what, (unsigned)k, (unsigned)f[k].addr, (unsigned)(q >> 5) & 1u);
            continue;
        }
        if (memcmp(f[k].w, &want.out[k], 32)) {
            const uint32_t *w = (const uint32_t *)(const void *)&want.out[k];
            unsigned i = 0;
            while (f[k].w[i] == w[i]) i++;
            if (!bad++) T_CHECK(0, "%s: transfer %u word %u is %08x, the reference %08x", what, (unsigned)k, i, (unsigned)f[k].w[i], (unsigned)w[i]);
            continue;
        }
        if (full && f[k].fresh != 0xffu) { if (!bad++) T_CHECK(0, "%s: transfer %u wrote longwords %02x only", what, (unsigned)k, (unsigned)f[k].fresh); }
    }
    t_checks++;
    if (bad) t_fails++;
    /* what the next sender needs from the return: the last queue's bit, inside the window (the batch senders give back the base) */
    T_CHECK(n ? !((j->ret ^ f[n - 1].addr) & 32u) && j->ret >= SQ_BASE && j->ret < SQ_BASE + 0x00800000u : j->ret == j->sq,
            "%s: returned %08x, last transfer from %08x", what, (unsigned)j->ret, (unsigned)(n ? f[n - 1].addr : j->sq));
}

/* a call that must stop on an assert of the SH-4 code (the interpreter's message names the 0xa55e.... store) */
static void run_assert(const char *what, const char *name, uint32_t aj) {
    t_checks++;
    if (sh4_call(S, sh4_sym(S, name), aj, 0, 0, 0) == 0) { if (t_fails++ < 20) printf("FAIL %s: ran to its end, an assert was due\n", what); return; }
    T_CHECK(strstr(sh4_error(S), "a55e") != NULL, "%s: stopped, but not on an assert: %s", what, sh4_error(S));
}

static void ground_recs(uint32_t cols, uint32_t off) {
    static const struct { const char *name; int stamp; } k[] = {
        { "_t_ground_fmovd", 1 }, { "_t_ground_swp", 0 }, { "_t_ground_swp_stamp", 1 }, { "_t_ground_swp_xm", 0 },
        { "_t_pr1_ground_fmovd", 1 }, { "_t_pr1_ground_swp", 0 }, { "_t_pr1_ground_swp_stamp", 1 }, { "_t_pr1_ground_swp_xm", 0 },
    };
    unsigned i;
    char what[96];
    fill_recs(1);
    for (i = 0; i < sizeof k / sizeof k[0]; i++) {
        uint32_t aj;
        job_sq_t *j = job(&aj);
        float x[16], x0[16];
        int c;
        for (c = 0; c < 16; c++) x0[c] = t_frand(-4, 4);
        sh4_xmtrx_set(S, x0);
        j->a = put(recs, 2u * cols * 32u, off); j->n0 = cols;
        want_reset();
        if (k[i].stamp) ksma_sqsend_ground_fmovd_ref(&want, recs, recs + cols, cols);
        else ksma_sqsend_ground_pass_ref(&want, recs, recs + cols, cols);
        snprintf(what, sizeof what, "%s cols %u", k[i].name, (unsigned)cols);
        run_cmp(what, k[i].name, aj, 1);
        if (!strncmp(k[i].name, "_t_pr1_", 7))
            T_CHECK((j->fpscr & 0x00180000u) == 0x00080000u, "%s: FPSCR %08x after, want the caller's PR = 1, SZ = 0", what, (unsigned)j->fpscr);
        sh4_xmtrx_get(S, x);
        if (!strstr(k[i].name, "_xm")) T_CHECK(!memcmp(x, x0, 64), "%s: XMTRX changed", what);   /* _swp_xmtrx uses the back bank */
        sh4_alloc_reset(S);
    }
}

static void model_recs(uint32_t nstrips, uint32_t slen, uint32_t off) {
    static const struct { const char *name; int stamp, one; } k[] = {
        { "_t_model_fmovd", 1, 1 }, { "_t_pr1_model_fmovd", 1, 1 },
        { "_t_batch", 0, 0 }, { "_t_batch_stamp", 1, 0 }, { "_t_pr1_batch", 0, 0 }, { "_t_pr1_batch_stamp", 1, 0 },
    };
    unsigned i;
    char what[96];
    fill_recs(1);
    fill_idx(nstrips * slen);
    for (i = 0; i < sizeof k / sizeof k[0]; i++) {
        uint32_t aj;
        job_sq_t *j;
        if (k[i].one && nstrips != 1u) continue;
        j = job(&aj);
        j->a = put(recs, NV * 32u, off); j->b = put(idx, nstrips * slen * 2u + 2u, 2); j->n0 = k[i].one ? slen : nstrips; j->n1 = slen;
        want_reset();
        if (k[i].stamp) ksma_sqsend_model_batch_fmovd_ref(&want, recs, idx, nstrips, slen);
        else ksma_sqsend_model_batch_pass_ref(&want, recs, idx, nstrips, slen);
        snprintf(what, sizeof what, "%s %u x %u", k[i].name, (unsigned)nstrips, (unsigned)slen);
        run_cmp(what, k[i].name, aj, 1);
        if (!strncmp(k[i].name, "_t_pr1_", 7))
            T_CHECK((j->fpscr & 0x00180000u) == 0x00080000u, "%s: FPSCR %08x after", what, (unsigned)j->fpscr);
        sh4_alloc_reset(S);
    }
}

/* the C paths: the aos senders through ksma_sqsend_vtx, the record senders the defaults fall back to */
static void c_paths(uint32_t cols, uint32_t nstrips, uint32_t slen) {
    uint32_t aj, stamp;
    job_sq_t *j;
    char what[96];

    fill_small();
    j = job(&aj); j->a = put(gv, cols * 32u, 0); j->b = put(gv + cols, cols * 32u, 0); j->n0 = cols;
    want_reset(); ksma_sqsend_ground_aos_c(&want, gv, gv + cols, cols);
    snprintf(what, sizeof what, "ground_aos cols %u", (unsigned)cols);
    run_cmp(what, "_t_ground_aos", aj, 1);
    sh4_alloc_reset(S);

    fill_idx(slen);
    j = job(&aj); j->a = put(mv, NV * 16u, 0); j->b = put(idx, slen * 2u + 2u, 2); j->n0 = slen;
    want_reset(); ksma_sqsend_model_aos_c(&want, mv, idx, slen);
    snprintf(what, sizeof what, "model_aos %u", (unsigned)slen);
    run_cmp(what, "_t_model_aos", aj, 1);
    sh4_alloc_reset(S);

    for (stamp = 0; stamp < 2u; stamp++) {
        fill_recs(1);
        j = job(&aj); j->a = put(recs, 2u * cols * 32u, 4); j->n0 = cols; j->n1 = stamp;
        want_reset();
        if (stamp) ksma_sqsend_ground_fmovd_ref(&want, recs, recs + cols, cols);
        else ksma_sqsend_ground_pass_ref(&want, recs, recs + cols, cols);
        snprintf(what, sizeof what, "ground_rec_c stamp %u cols %u", (unsigned)stamp, (unsigned)cols);
        run_cmp(what, "_t_ground_rec_c", aj, 1);
        sh4_alloc_reset(S);

        fill_idx(nstrips * slen);
        j = job(&aj); j->a = put(recs, NV * 32u, 4); j->b = put(idx, nstrips * slen * 2u + 2u, 2); j->n0 = nstrips; j->n1 = slen | stamp << 16;
        want_reset();
        if (stamp) ksma_sqsend_model_batch_fmovd_ref(&want, recs, idx, nstrips, slen);
        else ksma_sqsend_model_batch_pass_ref(&want, recs, idx, nstrips, slen);
        snprintf(what, sizeof what, "model_batch_rec_c stamp %u %u x %u", (unsigned)stamp, (unsigned)nstrips, (unsigned)slen);
        run_cmp(what, "_t_batch_rec_c", aj, 1);
        sh4_alloc_reset(S);
    }
}

/* The 16-byte senders. Their words 4, 5 (model) and 7 come from the queue's earlier contents: the first vertex into each queue
   writes them, later ones do not. Returns 1 when the run matched. */
static int small_senders(uint32_t cols, uint32_t nstrips, uint32_t slen, int report_only) {
    static const char *const names[] = { "_t_batch16", "_t_batch16_pf2", "_t_ground16", "_t_pr1_ground16", "_t_conv_ground16" };
    const int fails0 = t_fails;
    unsigned i;
    char what[96];

    fill_small();
    fill_idx(nstrips * slen);
    for (i = 0; i < sizeof names / sizeof names[0]; i++) {
        const int ground = i >= 2u;
        uint32_t aj, ax = 0;
        job_sq_t *j = job(&aj);
        sh4_sq_reset(S, 0x5a5a5a5au);
        if (ground) {
            j->a = put(mv, 2u * cols * 16u, 0); j->n0 = cols;
            j->u0 = t_frand(-8, 8); j->du = t_frand(-1, 1); j->v0 = t_frand(0, 1); j->v1 = t_frand(0, 1);
            ax = ram(4, 4, 0); j->x = ax; j->qa = t_rand();
            want_reset(); ksma_sqsend_ground_16b_ref(&want, mv, mv + cols, cols, j->u0, j->du, j->v0, j->v1);
            snprintf(what, sizeof what, "%s cols %u%s", names[i], (unsigned)cols, report_only ? " (queues that do not keep)" : "");
        } else {
            j->a = put(mv, NV * 16u, 0); j->b = put(idx, nstrips * slen * 2u + 2u, 2); j->n0 = nstrips; j->n1 = slen;
            want_reset(); ksma_sqsend_model_batch_16b_ref(&want, mv, idx, nstrips, slen);
            snprintf(what, sizeof what, "%s %u x %u%s", names[i], (unsigned)nstrips, (unsigned)slen, report_only ? " (queues that do not keep)" : "");
        }
        if (report_only) {   /* reported by the caller, not counted */
            size_t n, k;
            const sh4_sqflush_t *f;
            sh4_sq_log_reset(S);
            if (sh4_call(S, sh4_sym(S, names[i]), aj, 0, 0, 0) != 0) { sh4_alloc_reset(S); return 0; }
            f = sh4_sq_log(S, &n);
            if (n != want.n) { sh4_alloc_reset(S); return 0; }
            for (k = 0; k < n; k++) if (memcmp(f[k].w, &want.out[k], 32)) { sh4_alloc_reset(S); return 0; }
        } else {
            static unsigned said;
            run_cmp(what, names[i], aj, 0);
            if (!(said & (1u << i))) {   /* the longwords every transfer after a queue's first writes */
                size_t n, k;
                const sh4_sqflush_t *f = sh4_sq_log(S, &n);
                unsigned m = 0xffu;
                for (k = 2; k < n; k++) m &= f[k].fresh;
                if (n > 2) { printf("sqsend: %s writes longwords %02x of a transfer after the first two\n", names[i] + 3, m); said |= 1u << i; }
            }
            if (!strcmp(names[i], "_t_pr1_ground16"))
                T_CHECK((j->fpscr & 0x00180000u) == 0x00080000u, "%s: FPSCR %08x after", what, (unsigned)j->fpscr);
            if (!strcmp(names[i], "_t_conv_ground16")) {
                const float got = *(const float *)host(ax, 4);
                T_CHECK(got == (float)j->qa, "%s: the conversion gave %.9g, want %.9g", what, (double)got, (double)(float)j->qa);
            }
        }
        sh4_alloc_reset(S);
    }
    return t_fails == fails0;
}

/* the defaults, as this ELF was built (KSMA_SQSEND_STAMP 0: the pass-through kernels) */
static void defaults(uint32_t cols, uint32_t nstrips, uint32_t slen) {
    uint32_t aj, off;
    job_sq_t *j;
    char what[96];

    for (off = 0; off <= 4u; off += 4u) {
        fill_recs(0);
        recs[2u * cols - 1u].flags = KSMA_SQSEND_CMD_EOL;   /* the strip's last may hold either word */
        j = job(&aj); j->a = put(recs, 2u * cols * 32u, off); j->n0 = cols;
        want_reset(); ksma_sqsend_ground_ref(&want, recs, recs + cols, cols);
        snprintf(what, sizeof what, "default ground cols %u, records at 32k + %u", (unsigned)cols, (unsigned)off);
        run_cmp(what, "_t_def_ground", aj, 1);
        sh4_alloc_reset(S);

        j = job(&aj); j->a = put(recs, 2u * cols * 32u, off); j->n0 = cols; j->x = ram(4, 4, 0); j->qa = t_rand();
        want_reset(); ksma_sqsend_ground_ref(&want, recs, recs + cols, cols);
        snprintf(what, sizeof what, "conversion then default ground cols %u at 32k + %u", (unsigned)cols, (unsigned)off);
        run_cmp(what, "_t_conv_ground", aj, 1);
        T_CHECK(*(const float *)host(j->x, 4) == (float)j->qa, "%s: the conversion", what);
        sh4_alloc_reset(S);

        fill_recs(0);
        fill_idx(nstrips * slen);
        j = job(&aj); j->a = put(recs, NV * 32u, off); j->b = put(idx, nstrips * slen * 2u + 2u, 2); j->n0 = nstrips; j->n1 = slen;
        want_reset(); ksma_sqsend_model_batch_ref(&want, recs, idx, nstrips, slen);
        snprintf(what, sizeof what, "default batch %u x %u at 32k + %u", (unsigned)nstrips, (unsigned)slen, (unsigned)off);
        run_cmp(what, "_t_def_batch", aj, 1);
        sh4_alloc_reset(S);

        j = job(&aj); j->a = put(recs, NV * 32u, off); j->b = put(idx, slen * 2u + 2u, 2); j->n0 = slen;
        want_reset(); ksma_sqsend_model_ref(&want, recs, idx, slen);
        snprintf(what, sizeof what, "default model %u at 32k + %u", (unsigned)slen, (unsigned)off);
        run_cmp(what, "_t_def_model", aj, 1);
        sh4_alloc_reset(S);
    }
}

/* A flags word of 0 (a zeroed buffer): the TA's end-of-list command. The pass-through default must stop a debug build; the
   kernel by name passes it on (the reason for the check); the stamp kernel sends PVR_CMD_VERTEX. */
static void zero_flags(void) {
    const uint32_t cols = 5, slen = 6;
    uint32_t aj;
    job_sq_t *j;
    (void)slen; (void)run_assert;
    fill_recs(0);
    recs[3].flags = 0u;
#if !KSMA_SQSEND_STAMP && !defined(SQSEND_CHECK_NDEBUG)
    j = job(&aj); j->a = put(recs, 2u * cols * 32u, 0); j->n0 = cols;
    run_assert("default ground, a flags word of 0", "_t_def_ground", aj);
    sh4_alloc_reset(S);
    j = job(&aj); j->a = put(recs, 2u * cols * 32u, 4); j->n0 = cols;
    run_assert("default ground (the C path), a flags word of 0", "_t_def_ground", aj);
    sh4_alloc_reset(S);
    {
        uint16_t k;
        for (k = 0; k < slen; k++) idx[k] = k;
        j = job(&aj); j->a = put(recs, NV * 32u, 0); j->b = put(idx, slen * 2u + 2u, 2); j->n0 = 1; j->n1 = slen;
        run_assert("default batch, a flags word of 0", "_t_def_batch", aj);
        sh4_alloc_reset(S);
    }
#endif
    j = job(&aj); j->a = put(recs, 2u * cols * 32u, 0); j->n0 = cols;
    want_reset(); ksma_sqsend_ground_pass_ref(&want, recs, recs + cols, cols);
    run_cmp("_t_ground_swp, a flags word of 0 passed on", "_t_ground_swp", aj, 1);
    T_CHECK(want.out[6].flags == 0u, "the pass-through reference should hold the 0 (row0[3]: the strip's 7th vertex)");
    sh4_alloc_reset(S);
    j = job(&aj); j->a = put(recs, 2u * cols * 32u, 0); j->n0 = cols;
    want_reset(); ksma_sqsend_ground_fmovd_ref(&want, recs, recs + cols, cols);
    run_cmp("_t_ground_swp_stamp, a flags word of 0 stamped", "_t_ground_swp_stamp", aj, 1);
    sh4_alloc_reset(S);
}

/* the caller fills a buffer through uint64_t, sends, fills again, sends again */
static void aliasing(void) {
    uint32_t aj, k;
    job_sq_t *j;
    uint64_t qa[16], qb[16], old[16];
    ksma_sqsend_rec_t ra[4], rb[4];

    for (k = 0; k < 16u; k++) {
        qa[k] = (uint64_t)t_rand() << 32 | t_rand();
        qb[k] = (uint64_t)t_rand() << 32 | t_rand();
        old[k] = (uint64_t)t_rand() << 32 | t_rand();
        if (!(k & 3u)) {   /* the flags word of each record (the low half, little endian) */
            qa[k] = (qa[k] & ~0xffffffffull) | KSMA_SQSEND_CMD_VTX;
            qb[k] = (qb[k] & ~0xffffffffull) | KSMA_SQSEND_CMD_VTX;
            old[k] = (old[k] & ~0xffffffffull) | KSMA_SQSEND_CMD_VTX;
        }
    }
    memcpy(ra, qa, 128); memcpy(rb, qb, 128);
    j = job(&aj); j->x = put(old, 128, 0); j->qa = put(qa, 128, 0); j->qb = put(qb, 128, 0);
    want_reset(); ksma_sqsend_ground_ref(&want, ra, ra + 2, 2); ksma_sqsend_ground_ref(&want, rb, rb + 2, 2);
    run_cmp("alias: ground from a uint64_t-filled buffer, twice", "_t_alias_stage", aj, 1);
    sh4_alloc_reset(S);

    {
        uint64_t ix[2], ixold;
        uint16_t ia[4] = { 0, 1, 2, 3 }, ib[4] = { 4, 5, 6, 7 }, io[4] = { 7, 6, 5, 4 };
        fill_recs(0);
        memcpy(&ix[0], ia, 8); memcpy(&ix[1], ib, 8); memcpy(&ixold, io, 8);
        j = job(&aj); j->a = put(recs, 8u * 32u, 0); j->x = put(&ixold, 8, 0); j->qa = put(ix, 16, 0);
        want_reset(); ksma_sqsend_model_batch_ref(&want, recs, ia, 1, 4); ksma_sqsend_model_batch_ref(&want, recs, ib, 1, 4);
        run_cmp("alias: model batch from a uint64_t-filled index, twice", "_t_alias_idx", aj, 1);
        sh4_alloc_reset(S);
    }
}

static void stack_rec(void) {
    uint32_t aj;
    job_sq_t *j;
    uint16_t k;
    fill_recs(0);
    for (k = 0; k < 4u; k++) idx[k] = (uint16_t)(3u - k);
    j = job(&aj); j->a = put(recs, 4u * 32u, 4); j->b = put(idx, 10, 2);
    want_reset(); ksma_sqsend_model_ref(&want, recs, idx, 4);
    run_cmp("records on the stack", "_t_stack_rec", aj, 1);
    T_CHECK(j->x % 32u == 0u, "a stack array of the record type at %08x, not a multiple of 32", (unsigned)j->x);
    sh4_alloc_reset(S);
}

/* Single-vertex emitters: ksma_sqsend_vtx vs ksma_sqsend_vtx_oargb across all 8 words,
   store-queue alternation, full 32-byte writes, and return value. */
static void single_vtx(void) {
    static const uint32_t n = 8u;
    uint32_t aj, k;
    job_sq_t *j;

    fill_recs(2);
    recs[0].oargb = 0u;
    recs[1].oargb = 0xffffffffu;
    recs[2].oargb = 0x12345678u;
    recs[3].oargb = 0x80ff0040u;

    j = job(&aj);
    j->a = put(recs, n * 32u, 0);
    j->n0 = n;
    want_reset();
    for (k = 0u; k < n; k++) {
        ksma_sqsend_ref_emit(&want, recs[k].flags, recs[k].x, recs[k].y, recs[k].z,
                             recs[k].u, recs[k].v, recs[k].argb);
    }
    run_cmp("single vertex: ksma_sqsend_vtx", "_t_vtx", aj, 1);

    want_reset();
    for (k = 0u; k < n; k++) {
        ksma_sqsend_ref_emit_oargb(&want, recs[k].flags, recs[k].x, recs[k].y, recs[k].z,
                                   recs[k].u, recs[k].v, recs[k].argb, recs[k].oargb);
    }
    run_cmp("single vertex: ksma_sqsend_vtx_oargb", "_t_vtx_oargb", aj, 1);
    run_cmp("single vertex: ksma_sqsend_vtx_oargb with FPSCR.PR = 1", "_t_pr1_vtx_oargb", aj, 1);
    T_CHECK((j->fpscr & 0x00180000u) == 0x00080000u, "ksma_sqsend_vtx_oargb with PR = 1: FPSCR %08x after, want the caller's PR = 1, SZ = 0", (unsigned)j->fpscr);
    sh4_alloc_reset(S);
}

/* Header, strip, header, strip in one run (ksma_sqsend_hdr and _hdr32 between the default ground sender's strips): every transfer,
   all eight words, in order; the headers on a multiple of 32 (the type's) and, through _hdr32, on a multiple of 4 only. */
static void hdr_strip(void) {
    static const uint32_t cols[] = { 2, 5, 16 };
    uint32_t hdr[16], aj, i, k, mode;
    job_sq_t *j;
    char what[96];

    for (i = 0; i < sizeof cols / sizeof cols[0]; i++) {
        const uint32_t c = cols[i];
        fill_recs(0);
        recs[2u * c - 1u].flags = KSMA_SQSEND_CMD_EOL;
        recs[4u * c - 1u].flags = KSMA_SQSEND_CMD_EOL;
        for (k = 0; k < 16u; k++) hdr[k] = t_rand() | 1u;   /* word 0 never 0: the senders assert on it */
        for (mode = 0; mode < 2u; mode++) {
            j = job(&aj);
            j->a = put(hdr, sizeof hdr, mode ? 4u : 0u); j->b = put(recs, 4u * c * 32u, 0); j->n0 = c; j->n1 = mode;
            want_reset();
            ksma_sqsend_ref_emit_hdr(&want, hdr);
            ksma_sqsend_ground_ref(&want, recs, recs + c, c);
            ksma_sqsend_ref_emit_hdr(&want, hdr + 8);
            ksma_sqsend_ground_ref(&want, recs + 2u * c, recs + 3u * c, c);
            snprintf(what, sizeof what, "header, strip, header, strip: cols %u, %s", (unsigned)c, mode ? "_hdr32 at 32k + 4" : "_hdr at 32k");
            run_cmp(what, "_t_hdr_strip", aj, 1);
            sh4_alloc_reset(S);
        }
    }

    /* a header before each of the 16-byte senders: their first vertex into each queue writes all eight words, so nothing of
       the header is left in a vertex (queues that keep their contents, as the SH7750's do) */
    fill_small();
    for (i = 0; i < sizeof cols / sizeof cols[0]; i++) {
        const uint32_t c = cols[i], slen = 3u + i * 4u;
        uint16_t ix[16];
        for (k = 0; k < slen; k++) ix[k] = (uint16_t)(t_rand() % (2u * c));
        for (k = 0; k < 16u; k++) hdr[k] = t_rand() | 1u;
        j = job(&aj);
        sh4_sq_reset(S, 0x5a5a5a5au);
        j->a = put(hdr, sizeof hdr, 0); j->b = put(mv, 2u * c * 16u, 0); j->x = put(ix, slen * 2u + 2u, 2);
        j->n0 = c; j->n1 = slen;
        j->u0 = t_frand(-8, 8); j->du = t_frand(-1, 1); j->v0 = t_frand(0, 1); j->v1 = t_frand(0, 1);
        want_reset();
        ksma_sqsend_ref_emit_hdr(&want, hdr);
        ksma_sqsend_ground_16b_ref(&want, mv, mv + c, c, j->u0, j->du, j->v0, j->v1);
        ksma_sqsend_ref_emit_hdr(&want, hdr + 8);
        ksma_sqsend_model_batch_16b_ref(&want, mv, ix, 1u, slen);
        snprintf(what, sizeof what, "header, 16-byte ground, header, 16-byte model: cols %u, strip %u", (unsigned)c, (unsigned)slen);
        run_cmp(what, "_t_hdr_16b", aj, 0);
        sh4_alloc_reset(S);
    }

    /* FPSCR as it was: a header sent with PR = 1 gives the caller's word back unchanged */
    for (k = 0; k < 8u; k++) hdr[k] = t_rand() | 1u;
    j = job(&aj);
    j->a = put(hdr, 32u, 4u);
    want_reset();
    ksma_sqsend_ref_emit_hdr(&want, hdr);
    run_cmp("one header with FPSCR.PR = 1", "_t_hdr_fpscr", aj, 1);
    T_CHECK((j->fpscr & 0x00180000u) == 0x00080000u, "a header with PR = 1: FPSCR %08x after", (unsigned)j->fpscr);
    sh4_alloc_reset(S);
}

int main(int argc, char **argv) {
    static const uint32_t cols[] = { 2, 3, 4, 7, 16, 33 }, shapes[][2] = { { 1, 3 }, { 1, 4 }, { 2, 5 }, { 5, 9 }, { 3, 17 } };
    const int rc = check_open(argc, argv);
    unsigned i, keep_ok = 1;
    if (rc) return rc;
    aliasing();
    if (argc > 2 && !strcmp(argv[2], "--alias-only")) {
        printf("sqsend: the uint64_t-filled buffers sent as filled (the aliasing case)\n");
        return t_done(CHECK_NAME);
    }
    for (i = 0; i < sizeof cols / sizeof cols[0]; i++) {
        ground_recs(cols[i], 0);
        if (cols[i] < 8u) ground_recs(cols[i], 8);
    }
    for (i = 0; i < sizeof shapes / sizeof shapes[0]; i++) {
        model_recs(shapes[i][0], shapes[i][1], 0);
        model_recs(shapes[i][0], shapes[i][1], 8);
    }
    for (i = 0; i < 5u; i++) {
        c_paths(cols[i], shapes[i][0], shapes[i][1]);
        defaults(cols[i], shapes[i][0], shapes[i][1]);
        small_senders(cols[i], shapes[i][0], shapes[i][1], 0);
    }
    sh4_sq_volatile(S, 1);
    for (i = 0; i < 5u; i++) keep_ok &= (unsigned)small_senders(cols[i], shapes[i][0], shapes[i][1], 1);
    sh4_sq_volatile(S, 0);
    zero_flags();
    stack_rec();
    single_vtx();
    hdr_strip();
    printf("sqsend: every sender's store-queue transfers == its C reference (all 32 bytes, queue order, return), PR = 1 entries, "
           "the defaults' C path and flags check, the aliasing case, headers between strips and before the 16-byte senders, FPSCR kept\n");
    printf("sqsend: 16-byte senders with queues that do not keep their contents: %s\n", keep_ok ? "the same words" : "OTHER WORDS (they need the SH7750's keeping queues)");
    return t_done(CHECK_NAME);
}
