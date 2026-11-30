/* SH4ZAM-DCE host test: shz_dce_sqsend.h

   tests/host/sqsend_test.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Verifies:
   1. Struct sizes (32 B gvtx, 16 B mvtx, 32 B rec).
   2. shz_dce_sqsend_pack_ground / _model match their _c references bit-for-bit across
      counts 0, 1, 2, 3, odd, and full 11,000-vertex scene, with guard bytes intact.
   3. Ground and model strip emitters produce bit-identical 32-byte TA records compared to
      direct SoA emission across 530 strips (11,000 vertices).
   4. Edge cases: degenerate strips (cols < 2, count < 3) emit nothing; overflow counter works.
*/

#include "shz_dce_test.h"
#include <sh4zam_dce/shz_dce_sqsend.h>

#define G_ROWS    31u
#define G_COLS    100u
#define G_VERTS   (G_ROWS * G_COLS)
#define G_STRIPS  (G_ROWS - 1u)
#define G_OUT     (G_STRIPS * G_COLS * 2u)

#define M_VERTS   2500u
#define M_STRIPS  500u
#define M_SLEN    10u
#define M_OUT     (M_STRIPS * M_SLEN)
#define TOTAL_OUT (G_OUT + M_OUT)

static float    g_scr[G_VERTS * 3u];
static float    g_uv[G_VERTS * 2u];
static float    g_uv2[G_VERTS * 2u];
static uint32_t g_col[G_VERTS];

static float    m_scr[M_VERTS * 3u];
static uint32_t m_col[M_VERTS];
static uint16_t m_idx[M_STRIPS * M_SLEN];

static shz_dce_sqsend_gvtx_t g_aos[G_VERTS + 2u];
static shz_dce_sqsend_gvtx_t g_aos_c[G_VERTS + 2u];
static shz_dce_sqsend_mvtx_t m_aos[M_VERTS + 2u];
static shz_dce_sqsend_mvtx_t m_aos_c[M_VERTS + 2u];

static shz_dce_sqsend_rec_t rec_soa[TOTAL_OUT];
static shz_dce_sqsend_rec_t rec_aos[TOTAL_OUT];

int main(void) {
    unsigned r, c, s, i;
    shz_dce_sqsend_ref_t sink_soa, sink_aos;
    shz_dce_sqsend_gvtx_t guard_g;
    shz_dce_sqsend_mvtx_t guard_m;

    T_CHECK(sizeof(shz_dce_sqsend_gvtx_t) == 32u, "gvtx size %zu", sizeof(shz_dce_sqsend_gvtx_t));
    T_CHECK(sizeof(shz_dce_sqsend_mvtx_t) == 16u, "mvtx size %zu", sizeof(shz_dce_sqsend_mvtx_t));
    T_CHECK(sizeof(shz_dce_sqsend_rec_t)  == 32u, "rec size %zu",  sizeof(shz_dce_sqsend_rec_t));

    for (r = 0u; r < G_ROWS; r++) {
        for (c = 0u; c < G_COLS; c++) {
            const unsigned idx = r * G_COLS + c;
            g_scr[idx * 3u + 0u] = 20.0f + (float)c * 6.0f;
            g_scr[idx * 3u + 1u] = 200.0f + (float)r * 8.0f;
            g_scr[idx * 3u + 2u] = 0.05f + (float)r * 0.01f;
            g_uv[idx * 2u + 0u]  = (float)c * 0.25f;
            g_uv[idx * 2u + 1u]  = (float)r * 0.25f;
            g_uv2[idx * 2u + 0u] = (float)c * 0.125f;
            g_uv2[idx * 2u + 1u] = (float)r * 0.125f;
            g_col[idx]           = 0xff000000u | ((r * 7u & 0xffu) << 16) | ((c * 2u & 0xffu) << 8) | 0x40u;
        }
    }
    for (i = 0u; i < M_VERTS; i++) {
        m_scr[i * 3u + 0u] = 80.0f + (float)(i % 64u) * 7.5f;
        m_scr[i * 3u + 1u] = 40.0f + (float)(i / 64u) * 5.0f;
        m_scr[i * 3u + 2u] = 0.20f + (float)(i & 15u) * 0.005f;
        m_col[i]           = 0xff200000u | ((i * 13u) & 0x00ffffu);
    }
    for (s = 0u; s < M_STRIPS; s++) {
        const unsigned base = (s * 5u) % (M_VERTS - M_SLEN);
        for (i = 0u; i < M_SLEN; i++) m_idx[s * M_SLEN + i] = (uint16_t)(base + i);
    }

    memset(&guard_g, 0x5a, sizeof guard_g);
    memset(&guard_m, 0xa5, sizeof guard_m);

    /* Sweep small & odd counts + guard check */
    {
        const size_t counts[] = { 0u, 1u, 2u, 3u, 5u, 7u, 17u, G_VERTS };
        size_t k;
        for (k = 0u; k < sizeof counts / sizeof counts[0]; k++) {
            const size_t n = counts[k];
            memset(g_aos,   0x5a, sizeof g_aos);
            memset(g_aos_c, 0x5a, sizeof g_aos_c);
            shz_dce_sqsend_pack_ground(g_aos, g_scr, g_uv, g_col, (k & 1u) ? g_uv2 : NULL, n);
            shz_dce_sqsend_pack_ground_c(g_aos_c, g_scr, g_uv, g_col, (k & 1u) ? g_uv2 : NULL, n);
            T_CHECK(memcmp(g_aos, g_aos_c, (n + 1u) * sizeof g_aos[0]) == 0, "ground pack mismatch n=%zu", n);
            T_CHECK(memcmp(&g_aos[n], &guard_g, sizeof guard_g) == 0, "ground guard clobbered n=%zu", n);
        }
    }
    {
        const size_t counts[] = { 0u, 1u, 2u, 3u, 5u, 7u, 17u, M_VERTS };
        size_t k;
        for (k = 0u; k < sizeof counts / sizeof counts[0]; k++) {
            const size_t n = counts[k];
            memset(m_aos,   0xa5, sizeof m_aos);
            memset(m_aos_c, 0xa5, sizeof m_aos_c);
            shz_dce_sqsend_pack_model(m_aos, m_scr, m_col, n);
            shz_dce_sqsend_pack_model_c(m_aos_c, m_scr, m_col, n);
            T_CHECK(memcmp(m_aos, m_aos_c, (n + 1u) * sizeof m_aos[0]) == 0, "model pack mismatch n=%zu", n);
            T_CHECK(memcmp(&m_aos[n], &guard_m, sizeof guard_m) == 0, "model guard clobbered n=%zu", n);
        }
    }

    /* Full 11,000-vertex SoA vs AoS bit-identical strip comparison */
    shz_dce_sqsend_pack_ground(g_aos, g_scr, g_uv, g_col, NULL, G_VERTS);
    shz_dce_sqsend_pack_model(m_aos, m_scr, m_col, M_VERTS);

    /* Verify default FMOV.D 32B record packers and strip emitters match SoA/AoS bit-for-bit. */
    {
        static shz_dce_sqsend_rec_t g_rec[G_VERTS], g_rec_c[G_VERTS], m_rec[M_VERTS], m_rec_c[M_VERTS], rec_def[TOTAL_OUT];
        shz_dce_sqsend_ref_t sink_def;

        shz_dce_sqsend_pack_ground_rec(g_rec, g_scr, g_uv, g_col, G_VERTS);
        shz_dce_sqsend_pack_ground_rec_c(g_rec_c, g_scr, g_uv, g_col, G_VERTS);
        T_CHECK(memcmp(g_rec, g_rec_c, sizeof g_rec) == 0, "pack_ground_rec != _c");

        shz_dce_sqsend_pack_model_rec(m_rec, m_scr, m_col, M_VERTS);
        shz_dce_sqsend_pack_model_rec_c(m_rec_c, m_scr, m_col, M_VERTS);
        T_CHECK(memcmp(m_rec, m_rec_c, sizeof m_rec) == 0, "pack_model_rec != _c");

        shz_dce_sqsend_ref_init(&sink_def, rec_def, TOTAL_OUT);
        for (r = 0u; r < G_STRIPS; r++)
            shz_dce_sqsend_ground_ref(&sink_def, &g_rec[r * G_COLS], &g_rec[(r + 1u) * G_COLS], G_COLS);
        for (s = 0u; s < M_STRIPS; s++)
            shz_dce_sqsend_model_ref(&sink_def, m_rec, &m_idx[s * M_SLEN], M_SLEN);
        T_CHECK(sink_def.n == TOTAL_OUT && sink_def.overflow == 0u, "default ref count %zu", sink_def.n);
        T_CHECK(rec_def[G_COLS * 2u - 1u].flags == SHZ_DCE_SQSEND_CMD_EOL, "ground EOL");
        T_CHECK(rec_def[TOTAL_OUT - 1u].flags == SHZ_DCE_SQSEND_CMD_EOL, "model EOL");

        /* Verify model_batch_fmovd_ref & model_batch_16b_ref match per-strip model_ref bit-for-bit */
        {
            static shz_dce_sqsend_rec_t rec_batch[M_OUT], rec_b16[M_OUT];
            shz_dce_sqsend_ref_t sink_batch, sink_b16;
            shz_dce_sqsend_ref_init(&sink_batch, rec_batch, M_OUT);
            shz_dce_sqsend_model_batch_fmovd_ref(&sink_batch, m_rec, m_idx, M_STRIPS, M_SLEN);
            T_CHECK(sink_batch.n == M_OUT && sink_batch.overflow == 0u, "batch ref count %zu", sink_batch.n);
            T_CHECK(memcmp(rec_batch, &rec_def[G_OUT], sizeof rec_batch) == 0, "batch ref != per-strip ref");

            shz_dce_sqsend_ref_init(&sink_b16, rec_b16, M_OUT);
            shz_dce_sqsend_model_batch_16b_ref(&sink_b16, m_aos, m_idx, M_STRIPS, M_SLEN);
            T_CHECK(sink_b16.n == M_OUT && sink_b16.overflow == 0u, "batch 16b ref count %zu", sink_b16.n);
            T_CHECK(memcmp(rec_b16, &rec_def[G_OUT], sizeof rec_b16) == 0, "batch 16b ref != per-strip ref");
        }

        /* Verify ground_16b_ref matches ground_ref bit-for-bit on regular grid UVs (du=0.25, dv=0.25) */
        {
            static shz_dce_sqsend_mvtx_t g_16[G_VERTS];
            static shz_dce_sqsend_rec_t rec_g16[G_OUT];
            shz_dce_sqsend_ref_t sink_g16;
            shz_dce_sqsend_pack_model(g_16, g_scr, g_col, G_VERTS);
            shz_dce_sqsend_ref_init(&sink_g16, rec_g16, G_OUT);
            for (r = 0u; r < G_STRIPS; r++)
                shz_dce_sqsend_ground_16b_ref(&sink_g16, &g_16[r * G_COLS], &g_16[(r + 1u) * G_COLS],
                                              G_COLS, 0.0f, 0.25f, (float)r * 0.25f, (float)(r + 1u) * 0.25f);
            T_CHECK(sink_g16.n == G_OUT && sink_g16.overflow == 0u, "ground 16b ref count %zu", sink_g16.n);
            T_CHECK(memcmp(rec_g16, rec_def, sizeof rec_g16) == 0, "ground 16b ref != ground_ref");
        }
    }

    shz_dce_sqsend_ref_init(&sink_soa, rec_soa, TOTAL_OUT);
    for (r = 0u; r < G_STRIPS; r++) {
        const unsigned r0 = r * G_COLS, r1 = (r + 1u) * G_COLS;
        for (c = 0u; c < G_COLS; c++) {
            const unsigned i0 = r0 + c, i1 = r1 + c;
            const uint32_t f1 = (c + 1u == G_COLS) ? SHZ_DCE_SQSEND_CMD_EOL : SHZ_DCE_SQSEND_CMD_VTX;
            shz_dce_sqsend_ref_emit(&sink_soa, SHZ_DCE_SQSEND_CMD_VTX,
                                    g_scr[i0 * 3u], g_scr[i0 * 3u + 1u], g_scr[i0 * 3u + 2u],
                                    g_uv[i0 * 2u], g_uv[i0 * 2u + 1u], g_col[i0]);
            shz_dce_sqsend_ref_emit(&sink_soa, f1,
                                    g_scr[i1 * 3u], g_scr[i1 * 3u + 1u], g_scr[i1 * 3u + 2u],
                                    g_uv[i1 * 2u], g_uv[i1 * 2u + 1u], g_col[i1]);
        }
    }
    for (s = 0u; s < M_STRIPS; s++) {
        const uint16_t *idx = &m_idx[s * M_SLEN];
        for (i = 0u; i < M_SLEN; i++) {
            const unsigned v = idx[i];
            const uint32_t fl = (i + 1u == M_SLEN) ? SHZ_DCE_SQSEND_CMD_EOL : SHZ_DCE_SQSEND_CMD_VTX;
            shz_dce_sqsend_ref_emit(&sink_soa, fl,
                                    m_scr[v * 3u], m_scr[v * 3u + 1u], m_scr[v * 3u + 2u],
                                    0.0f, 0.0f, m_col[v]);
        }
    }

    shz_dce_sqsend_ref_init(&sink_aos, rec_aos, TOTAL_OUT);
    for (r = 0u; r < G_STRIPS; r++) {
        shz_dce_sqsend_ground_aos_c(&sink_aos, &g_aos[r * G_COLS], &g_aos[(r + 1u) * G_COLS], G_COLS);
    }
    for (s = 0u; s < M_STRIPS; s++) {
        shz_dce_sqsend_model_aos_c(&sink_aos, m_aos, &m_idx[s * M_SLEN], M_SLEN);
    }

    T_CHECK(sink_soa.n == TOTAL_OUT && sink_soa.overflow == 0u, "soa count %zu ovf %zu", sink_soa.n, sink_soa.overflow);
    T_CHECK(sink_aos.n == TOTAL_OUT && sink_aos.overflow == 0u, "aos count %zu ovf %zu", sink_aos.n, sink_aos.overflow);
    T_CHECK(memcmp(rec_soa, rec_aos, sizeof rec_soa) == 0, "11000-vertex SoA vs AoS mismatch");

    /* Degenerate strips & overflow guard */
    {
        shz_dce_sqsend_rec_t small[2];
        shz_dce_sqsend_ref_t sink;
        shz_dce_sqsend_ref_init(&sink, small, 2u);
        shz_dce_sqsend_ground_aos_c(&sink, g_aos, g_aos + G_COLS, 1u);
        shz_dce_sqsend_model_aos_c(&sink, m_aos, m_idx, 2u);
        T_CHECK(sink.n == 0u && sink.overflow == 0u, "degenerate strips emitted %zu", sink.n);
        shz_dce_sqsend_model_aos_c(&sink, m_aos, m_idx, 4u);
        T_CHECK(sink.n == 2u && sink.overflow == 2u, "overflow count %zu/%zu", sink.n, sink.overflow);
    }

    return t_done("sqsend_test");
}
