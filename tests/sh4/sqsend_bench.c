/* SH4ZAM-DCE tests: shz_dce_sqsend.h, the loops its cycle ESTIMATES are made from

   sqsend_bench.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Built by sh-elf-gcc with the fast-math flags and run by tests/sh4run/sh4bench: every bench_ function is
   `void f(void *out, const void *in0, const void *in1, size_t count)` on 32-byte aligned buffers of random floats, 64 bytes an
   element. The store queues are the interpreter's (every access a hit, no bus): these are issue costs, not the TA's floor.
   - bench_fp_*: a sender call's FPSCR entry and exit (save, clear PR and SZ, give back) against a bare FSCHG pair, an element a call
   - bench_ground_*: one strip of `count` columns (an element: two vertices), the command word passed through or stamped
   - bench_batch_*: `count` strips of 3 indices, all vertex 0 (an element: three vertices and a strip's set-up)
   - bench_call2_*: `count` calls of a 2-column strip (an element: a call, four vertices)
*/

#define _arch_dreamcast 1
#define SHZ_DCE_SQSEND_NO_QACR_CHECK 1

#include <sh4zam_dce/shz_dce_sqsend.h>

#define R SHZ_RESTRICT
#define SQ 0xe0000000u

uint32_t pvr_dr_addr = SQ;
static const uint16_t bench_idx[3u * 256u];   /* zero: every index names vertex 0 */

void bench_fp_enter_leave(void *R out, const void *R in0, const void *R in1, size_t n) {
    uint32_t t, u;
    (void)out; (void)in0; (void)in1;
    while (n--) __asm__ __volatile__(SHZ_DCE_SQSEND_FP_ENTER_("%0", "%1") "fschg\n\t" "fschg\n\t" SHZ_DCE_SQSEND_FP_LEAVE_ : "=&r" (t), "=&r" (u) : : "memory");
}
void bench_fp_fschg2(void *R out, const void *R in0, const void *R in1, size_t n) {
    (void)out; (void)in0; (void)in1;
    while (n--) __asm__ __volatile__("fschg\n\t" "fschg\n\t" : : : "memory");
}

#define G(in) ((const shz_dce_sqsend_rec_t *)(in))
void bench_ground_pass(void *R out, const void *R in0, const void *R in1, size_t n) { (void)out; (void)shz_dce_sqsend_ground_fmovd_swp(SQ, G(in0), G(in1), n); }
void bench_ground_stamp(void *R out, const void *R in0, const void *R in1, size_t n) { (void)out; (void)shz_dce_sqsend_ground_fmovd_swp_stamp(SQ, G(in0), G(in1), n); }
void bench_ground_xmtrx(void *R out, const void *R in0, const void *R in1, size_t n) { (void)out; (void)shz_dce_sqsend_ground_fmovd_swp_xmtrx(SQ, G(in0), G(in1), n); }
void bench_ground_v1(void *R out, const void *R in0, const void *R in1, size_t n) { (void)out; (void)shz_dce_sqsend_ground_fmovd(SQ, G(in0), G(in1), n); }
void bench_ground_c(void *R out, const void *R in0, const void *R in1, size_t n) { (void)out; (void)shz_dce_sqsend_ground_rec_c(SQ, G(in0), G(in1), n, 0); }

void bench_batch_pass(void *R out, const void *R in0, const void *R in1, size_t n) { (void)out; (void)in1; (void)shz_dce_sqsend_model_batch_fmovd_swp(SQ, G(in0), bench_idx, n, 3); }
void bench_batch_stamp(void *R out, const void *R in0, const void *R in1, size_t n) { (void)out; (void)in1; (void)shz_dce_sqsend_model_batch_fmovd_swp_stamp(SQ, G(in0), bench_idx, n, 3); }
void bench_batch_c(void *R out, const void *R in0, const void *R in1, size_t n) { (void)out; (void)in1; (void)shz_dce_sqsend_model_batch_rec_c(SQ, G(in0), bench_idx, n, 3, 0); }

void bench_call2_pass(void *R out, const void *R in0, const void *R in1, size_t n) {
    uint32_t sq = SQ;
    (void)out;
    while (n--) sq = shz_dce_sqsend_ground_fmovd_swp(sq, G(in0), G(in1), 2);
}
void bench_call2_stamp(void *R out, const void *R in0, const void *R in1, size_t n) {
    uint32_t sq = SQ;
    (void)out;
    while (n--) sq = shz_dce_sqsend_ground_fmovd_swp_stamp(sq, G(in0), G(in1), 2);
}
