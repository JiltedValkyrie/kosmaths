/* KOSMOS Maths tests: ksma_strips.h as the SH-4 runs it

   strips_check.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   strips_check <strips_kernels.elf>
   - the SH-4 loop against the plain C form, both on the SH-4, over random batches of short
     strips:
     every vertex word, in order, to the store queues (the transfer log: queue bit, all 8 words
     written) and to RAM; the triangles handed back to the clipper; the budget, triangle and strip
     counts; the number of calls; the walk's state after the last call; FPSCR as it was
   - in the builds that contract a product and a sum (-ffp-contract=fast): the same stream
     against the loop written the plain way, which calls the clipper in place
   - the stream's shape: runs of vertices each ended by one end-of-strip vertex, as many runs as
     strips counted, triangles + 2 strips vertices; a vertex's screen x and y near
     cx + x sx / |z| and cy - y sy / |z|
   - batches: 0 to 40 strips of 0 to 12 indices, mostly 3 and 4; codes mostly 0, with reject and
     clip bits; cull on and off; a large budget and budgets that run out inside a strip; a count
     that runs past the list's end; the vertices, colours and the index list on a multiple of 4
     or 2 that is not one of 8, the codes on an odd address, the RAM destination on a multiple
     of 4 only
*/

#include <math.h>
#include <ksma_strips.h>

#include "sh4_check.h"
#include "strips_jobs.h"

#define NV      40u
#define MAXV    2048u
#define LOGCAP  256u
#define MAXIDX  600u

static unsigned plain_runs, plain_vertices, total_vertices, total_clipped, total_runs;
static unsigned total_flushed;

typedef struct {
    uint32_t n, addr;
    uint32_t w[MAXV][8];
    uint32_t log[LOGCAP * 3];
    job_strips_t j;
    uint32_t fpscr;
} result_t;

/* form (routine, C form, plain loop) x destination (RAM, store queues) */
static result_t res[3][2];

typedef struct {
    float xf[NV * 8];
    uint8_t codes[NV];
    uint32_t argb[NV];
    uint16_t idx[MAXIDX];
    uint32_t count, budget, reserve, reject, clip, cull, oargb;
    float sx, sy, cx, cy, zs;
} scene_t;

/* Now and then a tiny input, which FPSCR.DN = 1 (KallistiOS's setting, and the interpreter's)
   flushes to zero: a denormal x, a y whose products underflow, a z whose square underflows. */
static void tiny(float *v) {
    const uint32_t d = t_rand() % 12u;

    if (d == 0u)
        v[0] = t_rand() % 2u ? 1e-40f : -1e-40f;
    else if (d == 1u)
        v[1] = 1e-30f * t_frand(-1, 1);
    else if (d == 2u)
        v[2] = 1e-20f;
}

static void make_scene(scene_t *sc, uint32_t strips, int budget_kind) {
    uint32_t k, n = 0;

    for (k = 0; k < NV; k++) {
        const uint32_t r = t_rand() % 16u;
        float *v = sc->xf + 8 * k;
        v[0] = t_frand(-30, 30);
        v[1] = t_frand(-20, 20);
        if (r == 0)
            v[2] = 0.0f;
        else if (r == 1)
            v[2] = t_frand(-5, -0.01f);
        else if (r == 2)
            v[2] = t_frand(1e-3f, 0.1f);
        else
            v[2] = t_frand(0.5f, 80);
        v[3] = t_float(t_rand());
        v[4] = t_float(t_rand());
        v[5] = t_frand(0, 1);
        v[6] = t_float(t_rand());
        v[7] = t_float(t_rand());
        tiny(v);
        sc->argb[k] = t_rand();
        {
            const uint32_t c = t_rand() % 20u;
            uint32_t code;

            if (c < 12)
                code = 0u;
            else if (c < 16)
                code = 1u << (t_rand() % 8u);
            else
                code = t_rand();
            sc->codes[k] = (uint8_t)code;
        }
    }
    for (k = 0; k < strips && n + 14 < MAXIDX; k++) {
        static const uint8_t lens[] = { 3, 3, 3, 3, 3, 3, 4, 4, 4, 5, 6, 2, 1, 0, 8, 12 };
        const uint32_t len = lens[t_rand() % sizeof lens];
        uint32_t i;
        sc->idx[n++] = (uint16_t)len;
        for (i = 0; i < len; i++)
            sc->idx[n++] = (uint16_t)(t_rand() % NV);
    }
    /* the last count runs past the end */
    if (strips && t_rand() % 6u == 0u && n > 2) {
        sc->idx[n++] = 7;
        sc->idx[n++] = (uint16_t)(t_rand() % NV);
    }
    sc->count = n;
    sc->reserve = t_rand() % 4u == 0u ? 2u + t_rand() % 9u : 6u;
    sc->budget = budget_kind ? sc->reserve + t_rand() % 40u : 20000u;
    sc->reject = t_rand() % 4u == 0u ? t_rand() & 0xffu : 63u;
    sc->clip = t_rand() % 4u == 0u ? t_rand() & 0xffu : 65u;
    sc->cull = t_rand() % 5u != 0u;
    sc->oargb = t_rand();
    sc->sx = t_frand(100, 400);
    sc->sy = t_frand(100, 400);
    sc->cx = t_frand(200, 400);
    sc->cy = t_frand(150, 300);
    sc->zs = t_rand() % 3u == 0u ? t_frand(0.9f, 1.1f) : 1.0f;
}

/* the scene into the interpreter's RAM; addresses into a job */
static void put_scene(const scene_t *sc, job_strips_t *j) {
    const uint32_t axf = ram(sizeof sc->xf, 8, 4);
    const uint32_t acodes = ram(NV + 3, 2, 1);
    const uint32_t aargb = ram(NV * 4, 8, 4);
    const uint32_t aidx = ram(MAXIDX * 2 + 8, 4, 2);

    memcpy(host(axf, sizeof sc->xf), sc->xf, sizeof sc->xf);
    memcpy(host(acodes, NV), sc->codes, NV);
    memcpy(host(aargb, NV * 4), sc->argb, NV * 4);
    memset(host(aidx, MAXIDX * 2 + 8), 0x77, MAXIDX * 2 + 8);
    memcpy(host(aidx, sc->count * 2), sc->idx, sc->count * 2);
    memset(j, 0, sizeof *j);
    j->xf = axf;
    j->codes = acodes;
    j->argb = aargb;
    j->idx = aidx;
    j->count = sc->count;
    j->budget = sc->budget;
    j->reserve = sc->reserve;
    j->reject = sc->reject;
    j->clip = sc->clip;
    j->cull = sc->cull;
    j->oargb = sc->oargb;
    j->sx = sc->sx;
    j->sy = sc->sy;
    j->cx = sc->cx;
    j->cy = sc->cy;
    j->zs = sc->zs;
}

static void run_form(const job_strips_t *base, int form, int ring, const char *what) {
    static const char *names[3] = { "_t_strips_asm", "_t_strips_c", "_t_strips_plain" };
    result_t *r = &res[form][ring];
    const uint32_t aj = ram(sizeof(job_strips_t), 4, 0);
    const uint32_t aout = ram(MAXV * 32 + 64, 8, 4);
    const uint32_t alog = ram(LOGCAP * 12, 4, 0);
    job_strips_t *j = (job_strips_t *)host(aj, sizeof *j);
    uint8_t *out = (uint8_t *)host(aout, MAXV * 32 + 64);

    *j = *base;
    j->ring = (uint32_t)ring;
    j->out = aout;
    j->log = alog;
    j->log_cap = LOGCAP;
    memset(out, 0x5a, MAXV * 32 + 64);
    sh4_sq_log_reset(S);
    call(names[form], aj);
    r->j = *j;
    r->fpscr = sh4_fpscr(S);
    if (form == 0)
        total_flushed += sh4_stats(S)->denorm;
    r->addr = j->addr_out;
    memcpy(r->log, host(alog, LOGCAP * 12), LOGCAP * 12);
    if (ring) {
        size_t n, k;
        const sh4_sqflush_t *f = sh4_sq_log(S, &n);
        uint32_t q = STRIPS_SQ_BASE;
        int bad = 0;
        T_CHECK(n <= MAXV, "%s %s: %u transfers", what, names[form], (unsigned)n);
        r->n = n > MAXV ? MAXV : (uint32_t)n;
        for (k = 0; k < r->n; k++) {
            q ^= 32u;
            if (f[k].addr != q || f[k].fresh != 0xffu) {
                if (!bad++)
                    T_CHECK(0, "%s %s: transfer %u from %08x (want %08x), longwords %02x",
                            what, names[form], (unsigned)k, (unsigned)f[k].addr, (unsigned)q,
                            (unsigned)f[k].fresh);
            }
            memcpy(r->w[k], f[k].w, 32);
        }
        T_CHECK(j->plain == 0u && form == 2 ? 1 : r->addr == q,
                "%s %s: address back %08x, last transfer %08x", what, names[form],
                (unsigned)r->addr, (unsigned)q);
    } else {
        uint32_t k;
        r->n = (j->addr_out - aout) / 32u;
        T_CHECK((j->plain == 0u && form == 2) ||
                    (j->addr_out >= aout && (j->addr_out - aout) % 32u == 0u && r->n <= MAXV),
                "%s %s: address back %08x from %08x", what, names[form],
                (unsigned)j->addr_out, (unsigned)aout);
        if (r->n > MAXV)
            r->n = 0;
        memcpy(r->w, out, r->n * 32);
        for (k = r->n * 32; k < MAXV * 32 + 64; k++) {
            if (out[k] != 0x5a) {
                T_CHECK(0, "%s %s: byte %u past the stream written", what, names[form],
                        (unsigned)k);
                break;
            }
        }
    }
}

/* form b against form a, one destination */
static void compare(int a, int b, int ring, const char *what) {
    const result_t *x = &res[a][ring], *y = &res[b][ring];
    uint32_t k;

    T_CHECK(x->n == y->n, "%s %s: %u vertices against %u", what, ring ? "sq" : "ram",
            (unsigned)y->n, (unsigned)x->n);
    for (k = 0; k < x->n && k < y->n; k++) {
        if (memcmp(x->w[k], y->w[k], 32)) {
            unsigned i = 0;

            while (x->w[k][i] == y->w[k][i])
                i++;
            T_CHECK(0, "%s %s form %d: vertex %u word %u is %08x, form %d %08x", what,
                    ring ? "sq" : "ram", b, (unsigned)k, i, (unsigned)y->w[k][i], a,
                    (unsigned)x->w[k][i]);
            break;
        }
    }
    T_CHECK(x->j.n_log == y->j.n_log &&
                !memcmp(x->log, y->log, 12u * (x->j.n_log < LOGCAP ? x->j.n_log : LOGCAP)),
            "%s: the clipped triangles differ (%u against %u)", what, (unsigned)y->j.n_log,
            (unsigned)x->j.n_log);
    T_CHECK(x->j.budget_out == y->j.budget_out && x->j.tris == y->j.tris &&
                x->j.strips == y->j.strips,
            "%s form %d: budget %u tris %u strips %u, form %d: %u %u %u", what, b,
            (unsigned)y->j.budget_out, (unsigned)y->j.tris, (unsigned)y->j.strips, a,
            (unsigned)x->j.budget_out, (unsigned)x->j.tris, (unsigned)x->j.strips);
    if (b < 2) {
        T_CHECK(x->j.calls == y->j.calls && x->j.next == y->j.next &&
                    x->j.strip_end == y->j.strip_end && x->j.odd == y->j.odd &&
                    x->fpscr == y->fpscr,
                "%s: calls %u/%u next %08x/%08x end %08x/%08x odd %u/%u fpscr %08x/%08x", what,
                (unsigned)y->j.calls, (unsigned)x->j.calls, (unsigned)y->j.next,
                (unsigned)x->j.next, (unsigned)y->j.strip_end, (unsigned)x->j.strip_end,
                (unsigned)y->j.odd, (unsigned)x->j.odd, (unsigned)y->fpscr, (unsigned)x->fpscr);
    }
}

/* the stream of the C form: its shape, and the screen points against the projection in double */
static void shape(const scene_t *sc, const char *what) {
    const result_t *r = &res[1][0];
    uint32_t k, runs = 0, verts = 0, marks = 0;
    int open = 0;

    for (k = 0; k < r->n; k++) {
        const uint32_t *w = r->w[k];
        if ((w[0] & 0xff000000u) == STRIPS_MARK) {
            T_CHECK(!open, "%s: the clipper's vertex %u inside a run", what, (unsigned)k);
            marks++;
            continue;
        }
        T_CHECK(w[0] == KSMA_STRIPS_VERTEX || w[0] == KSMA_STRIPS_VERTEX_EOL,
                "%s: vertex %u flags %08x", what, (unsigned)k, (unsigned)w[0]);
        verts++;
        open = w[0] == KSMA_STRIPS_VERTEX;
        runs += !open;
        T_CHECK(w[7] == sc->oargb, "%s: vertex %u oargb", what, (unsigned)k);
        {
            uint32_t i;
            for (i = 0; i < NV; i++) {
                if (w[4] == t_bits(sc->xf[8 * i + 3]) && w[5] == t_bits(sc->xf[8 * i + 4]) &&
                    w[6] == sc->argb[i])
                    break;
            }
            T_CHECK(i < NV, "%s: vertex %u carries no vertex's u, v and colour", what,
                    (unsigned)k);
            if (i < NV && fabsf(sc->xf[8 * i + 2]) > 1e-3f) {
                const double inv = 1.0 / fabs((double)sc->xf[8 * i + 2]);
                const double ex = sc->cx + (double)sc->xf[8 * i] * sc->sx * inv;
                const double ey = sc->cy - (double)sc->xf[8 * i + 1] * sc->sy * inv;

                T_CHECK(fabs(t_float(w[1]) - ex) <= 1e-4 * (fabs(ex) + 1.0) &&
                            fabs(t_float(w[2]) - ey) <= 1e-4 * (fabs(ey) + 1.0),
                        "%s: vertex %u at (%g, %g), want (%g, %g)", what, (unsigned)k,
                        t_float(w[1]), t_float(w[2]), ex, ey);
            }
        }
    }
    T_CHECK(!open, "%s: the stream ends inside a run", what);
    T_CHECK(marks == r->j.n_log, "%s: %u clipper vertices, %u triangles handed back", what, marks,
            (unsigned)r->j.n_log);
    T_CHECK(runs == r->j.strips && verts == r->j.tris + 2u * r->j.strips,
            "%s: %u runs %u vertices, counts %u strips %u tris", what, runs, verts,
            (unsigned)r->j.strips, (unsigned)r->j.tris);
    total_vertices += verts;
    total_clipped += marks;
    total_runs += runs;
}

static void one(uint32_t strips, int budget_kind) {
    scene_t sc;
    job_strips_t base;
    int form, ring;
    char what[64];

    make_scene(&sc, strips, budget_kind);
    put_scene(&sc, &base);
    snprintf(what, sizeof what, "strips %u budget %u cull %u", (unsigned)strips,
             (unsigned)sc.budget, (unsigned)sc.cull);
    sh4_sq_volatile(S, 1);
    for (form = 0; form < 3; form++)
        for (ring = 0; ring < 2; ring++)
            run_form(&base, form, ring, what);
    sh4_sq_volatile(S, 0);
    for (ring = 0; ring < 2; ring++) {
        compare(1, 0, ring, what);
        if (res[2][ring].j.plain) {
            compare(1, 2, ring, what);
            if (ring) {
                plain_runs++;
                plain_vertices += res[2][ring].n;
            }
        }
    }
    /* the same words to both destinations */
    for (form = 0; form < 2; form++) {
        T_CHECK(res[form][0].n == res[form][1].n &&
                    !memcmp(res[form][0].w, res[form][1].w, 32u * res[form][0].n),
                "%s form %d: the store queues and RAM got different streams", what, form);
    }
    shape(&sc, what);
    sh4_alloc_reset(S);
}

/* ---- the fan sender ---- */

#define FAN_STRIDE 9u
#define FAN_MAXV   (3u * (KSMA_STRIPS_FAN_MAX - 2u))

static unsigned fan_runs, fan_vertices, fan_plain_runs;
static int fan_at_o3;   /* the kernels were built at -O3: GCC orders the plain sender otherwise */

typedef struct {
    uint32_t n;
    uint32_t plain;   /* the plain sender ran: the build contracts */
    uint32_t w[FAN_MAXV][8];
} fan_out_t;

/* One form to one destination: the words it sent, in order. */
static void fan_run(const job_fan_t *base, int form, int ring, fan_out_t *r) {
    static const char *names[2] = { "_t_fan_send", "_t_fan_plain" };
    const uint32_t aj = ram(sizeof(job_fan_t), 4, 0);
    const uint32_t aout = ram(FAN_MAXV * 32 + 64, 8, 4);
    job_fan_t *j = (job_fan_t *)host(aj, sizeof *j);
    uint8_t *out = (uint8_t *)host(aout, FAN_MAXV * 32 + 64);
    uint32_t k;

    *j = *base;
    j->ring = (uint32_t)ring;
    j->out = aout;
    memset(out, 0x5a, FAN_MAXV * 32 + 64);
    sh4_sq_log_reset(S);
    call(names[form], aj);
    r->plain = j->plain;
    if (form == 1 && !j->plain) {
        r->n = 0u;
        return;
    }
    if (ring) {
        size_t n;
        const sh4_sqflush_t *f = sh4_sq_log(S, &n);
        uint32_t q = STRIPS_SQ_BASE;

        r->n = n > FAN_MAXV ? FAN_MAXV : (uint32_t)n;
        for (k = 0; k < r->n; k++) {
            q ^= 32u;
            T_CHECK(f[k].addr == q && f[k].fresh == 0xffu, "fan %s: transfer %u at %08x",
                    names[form], (unsigned)k, (unsigned)f[k].addr);
            memcpy(r->w[k], f[k].w, 32);
        }
        T_CHECK(j->addr_out == q, "fan %s: address back %08x, want %08x", names[form],
                (unsigned)j->addr_out, (unsigned)q);
        return;
    }
    r->n = (j->addr_out - aout) / 32u;
    T_CHECK(r->n <= FAN_MAXV && (j->addr_out - aout) % 32u == 0u, "fan %s: address back %08x",
            names[form], (unsigned)j->addr_out);
    if (r->n > FAN_MAXV)
        r->n = 0u;
    memcpy(r->w, out, r->n * 32);
    for (k = r->n * 32; k < FAN_MAXV * 32 + 64; k++) {
        if (out[k] != 0x5a) {
            T_CHECK(0, "fan %s: byte %u past the vertices written", names[form], (unsigned)k);
            break;
        }
    }
}

/* The first word, counted over the whole stream, where y differs from x (8 n when none does). */
static uint32_t first_diff(const fan_out_t *x, const fan_out_t *y) {
    uint32_t w = 0u;

    while (w < 8u * x->n && y->w[w / 8u][w % 8u] == x->w[w / 8u][w % 8u])
        w++;
    return w;
}

static uint32_t bits_set(uint32_t x) {
    uint32_t n = 0u;

    while (x) {
        n += x & 1u;
        x >>= 1;
    }
    return n;
}

/* One random piece: the routine to both destinations, and against the plain sender. */
static void fan_one(void) {
    float poly[KSMA_STRIPS_FAN_MAX * FAN_STRIDE];
    uint32_t cols[KSMA_STRIPS_FAN_MAX];
    const uint32_t n = 3u + t_rand() % (KSMA_STRIPS_FAN_MAX - 2u);
    const uint32_t apoly = ram(sizeof poly, 8, 4);
    const uint32_t aargb = ram(sizeof cols, 8, 4);
    static fan_out_t r[2][2];
    job_fan_t base;
    uint32_t k;
    int form;
    int ring;

    for (k = 0; k < n * FAN_STRIDE; k++)
        poly[k] = t_float(t_rand());
    for (k = 0; k < n; k++) {
        float *v = poly + k * FAN_STRIDE;

        v[0] = t_frand(-60, 60);
        v[1] = t_frand(-40, 40);
        v[2] = t_frand(0.05f, 80);
        tiny(v);
        cols[k] = t_rand();
    }
    memcpy(host(apoly, sizeof poly), poly, sizeof poly);
    memcpy(host(aargb, sizeof cols), cols, sizeof cols);
    memset(&base, 0, sizeof base);
    base.poly = apoly;
    base.argb = aargb;
    base.n = n;
    base.stride = FAN_STRIDE;
    base.keep = t_rand() % 4u == 0u ? 0xffu : t_rand();
    base.oargb = t_rand();
    base.sx = t_frand(100, 400);
    base.sy = t_frand(100, 400);
    base.cx = t_frand(200, 400);
    base.cy = t_frand(150, 300);
    base.zs = t_rand() % 3u == 0u ? t_frand(0.9f, 1.1f) : 1.0f;
    sh4_sq_volatile(S, 1);
    for (form = 0; form < 2; form++)
        for (ring = 0; ring < 2; ring++)
            fan_run(&base, form, ring, &r[form][ring]);
    sh4_sq_volatile(S, 0);
    k = 3u * bits_set(base.keep & ((1u << (n - 2u)) - 1u));
    T_CHECK(r[0][0].n == k && r[0][1].n == k, "fan of %u: %u and %u vertices, want %u",
            (unsigned)n, (unsigned)r[0][0].n, (unsigned)r[0][1].n, (unsigned)k);
    T_CHECK(!memcmp(r[0][0].w, r[0][1].w, 32u * r[0][0].n),
            "fan of %u: the store queues and RAM got different words", (unsigned)n);
    if (r[1][0].plain && !fan_at_o3) {
        for (ring = 0; ring < 2; ring++) {
            const fan_out_t *x = &r[0][ring];
            const fan_out_t *y = &r[1][ring];
            const uint32_t w = first_diff(x, y);
            const uint32_t v = w / 8u;

            T_CHECK(x->n == y->n && w == 8u * x->n,
                    "fan of %u %s: the plain sender's word %u (vertex %u) is %08x, the "
                    "routine's %08x", (unsigned)n, ring ? "sq" : "ram", (unsigned)(w % 8u),
                    (unsigned)v, (unsigned)y->w[v][w % 8u], (unsigned)x->w[v][w % 8u]);
        }
        fan_plain_runs++;
    }
    fan_runs++;
    fan_vertices += r[0][1].n;
    sh4_alloc_reset(S);
}

int main(int argc, char **argv) {
    const int rc = check_open(argc, argv);
    const char *why = "";
    uint32_t k;

    if (rc)
        return rc;
    fan_at_o3 = strstr(argv[1], "_O3_") != NULL;
    for (k = 0; k <= 40; k++)
        one(k, 0);
    for (k = 0; k < 300; k++)
        one(1u + t_rand() % 40u, (int)(k % 3u == 0u));
    for (k = 0; k < 20; k++)
        one(120u, (int)(k % 2u));
    printf("strips: SH-4 loop == C form on the SH-4 (vertex words to the store queues and to "
           "RAM, clipped triangles, counts, state), "
           "%u vertices, %u runs, %u triangles handed back\n",
           total_vertices, total_runs, total_clipped);
    printf("strips: the loop written the plain way gave the same words in %u runs, "
           "%u vertices%s\n",
           plain_runs, plain_vertices,
           plain_runs ? "" : " (not compared: this build does not contract)");
    for (k = 0; k < 400; k++)
        fan_one();
    if (fan_at_o3)
        why = " (not compared at -O3: GCC orders the plain sender's products differently there)";
    else if (!fan_plain_runs)
        why = " (not compared: this build does not contract)";
    printf("fan: the routine sent the same words to the store queues and to RAM in %u pieces, "
           "%u vertices; the plain sender matched in %u%s\n",
           fan_runs, fan_vertices, fan_plain_runs, why);
    T_CHECK(total_flushed > 0u, "no tiny input was flushed: the FPSCR.DN = 1 path did not run");
    printf("strips: FPSCR.DN = 1, %u operands or results flushed to zero\n", total_flushed);
    return t_done("strips_check");
}
