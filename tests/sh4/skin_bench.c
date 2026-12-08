/* KOSMOS Maths tests: ksma_skin.h, the loops its modelled cycles are made from

   skin_bench.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Built by sh-elf-gcc with the fast-math flags and run by tests/sh4run/sh4bench: every bench_ function is
   `void f(void *out, const void *in0, const void *in1, size_t count)`; out takes the positions (32 bytes a vertex), the bones are the
   first 16 x 48 bytes of in1 (the tool's random floats in [-1, 1)), in0 is not read. The vertices are static 24-byte records (x, y, z,
   eight bytes not read, the skin word at byte 20), 192 of them; x, y, z of record k are spread values in [-1, 1) made from k. The
   tool runs 64 and 192 vertices and divides the difference by 128, so a row's figure is for records 64 to 191. Four mixes:
   - solo:  every vertex on one bone (q = 32767), the first bone changing every 16 vertices
   - blend: every vertex on two bones (b = a + 1, q a spread value under KSMA_SKIN_SOLO), the first bone changing every 16 vertices
   - mix:   record k blended when k is a multiple of 3, the rest solo (42 of the 128 timed records blended), the first bone changing
            every 16 vertices
   - churn: every vertex solo on a different first bone than the vertex before (a reload of XMTRX a vertex: the worst case)
   The routine and its plain C form (the loop written with SH4ZAM's calls, which is what it replaces) for each mix.
*/

#include <ksma_skin.h>

#define R SHZ_RESTRICT

typedef struct { float x, y, z; uint32_t pad[2]; uint32_t word; } bench_rec_t;

#define H(k) ((uint32_t)(k) * 2654435761u)
#define F(k) ((float)((H(k) >> 8) & 0xffffu) * (1.0f / 32768.0f) - 1.0f)   /* a spread value in [-1, 1) */
#define W(a, b, q) ((uint32_t)(a) | ((uint32_t)(b) << 8) | ((uint32_t)(q) << 16))
#define A16(k) (((k) / 16u) % 12u)
#define WSOLO(k) W(A16(k), A16(k), 32767u)
#define WBLEND(k) W(A16(k), A16(k) + 1u, (H(k) >> 12) % 32735u)
#define WMIX(k) ((k) % 3u == 0u ? WBLEND(k) : WSOLO(k))
#define WCHURN(k) W((k) % 16u, (k) % 16u, 32767u)
#define REC(k, WF) { F(3u * (k)), F(3u * (k) + 1u), F(3u * (k) + 2u), { 0u, 0u }, WF(k) },
#define R4(WF, k) REC((k), WF) REC((k) + 1u, WF) REC((k) + 2u, WF) REC((k) + 3u, WF)
#define R16(WF, k) R4(WF, (k)) R4(WF, (k) + 4u) R4(WF, (k) + 8u) R4(WF, (k) + 12u)
#define R64(WF, k) R16(WF, (k)) R16(WF, (k) + 16u) R16(WF, (k) + 32u) R16(WF, (k) + 48u)
#define R192(WF) R64(WF, 0u) R64(WF, 64u) R64(WF, 128u)

static const bench_rec_t bench_solo[192] = { R192(WSOLO) };
static const bench_rec_t bench_blend[192] = { R192(WBLEND) };
static const bench_rec_t bench_mix[192] = { R192(WMIX) };
static const bench_rec_t bench_churn[192] = { R192(WCHURN) };

#define BR(fn, recs) \
    void fn(float *R out, const void *in0, const void *in1, size_t n) { (void)in0; ksma_skin_blend2(out, 32, recs, sizeof(bench_rec_t), 20, (const ksma_skin_bone_t *)in1, 16, n); }
#define BC(fn, recs) \
    void fn(float *R out, const void *in0, const void *in1, size_t n) { (void)in0; ksma_skin_blend2_c(out, 32, recs, sizeof(bench_rec_t), 20, (const ksma_skin_bone_t *)in1, 16, n); }

BR(bench_skin_solo, bench_solo)
BC(bench_skin_solo_c, bench_solo)
BR(bench_skin_blend, bench_blend)
BC(bench_skin_blend_c, bench_blend)
BR(bench_skin_mix, bench_mix)
BC(bench_skin_mix_c, bench_mix)
BR(bench_skin_churn, bench_churn)
BC(bench_skin_churn_c, bench_churn)
