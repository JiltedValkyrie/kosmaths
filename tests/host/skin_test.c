/* KOSMOS Maths tests: ksma_skin.h on the host (SH4ZAM's software back end)

   skin_test.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   What is checked:
   - KSMA_SKIN_SOLO is the first q whose weight q x (1 / 32767) reaches 0.999, and KSMA_SKIN_ONE gives a weight of exactly 1
   - the index rules: a past bone_count is 0, b past bone_count is a
   - a vertex on one bone: bit for bit shz_xmtrx_transform_point3 after shz_xmtrx_load_rows_3x4 of its first bone, and within FTRV's
     bound of the exact image
   - a blended vertex: within the header's bound of the exact w A v + (1 - w) B v
   - a vertex cut at 0.999 (q at least KSMA_SKIN_SOLO, two different bones): within FTRV's bound plus (1 - w) |B v - A v| of the
     exact blend
   - indices past bone_count up to 255, bone counts 1 to 40
   - only the 12 bytes of each output position are written, nothing past the last, count 0 writes nothing and leaves XMTRX as it
     was; otherwise XMTRX afterwards holds the last vertex's first bone after the index rule
   - record strides 12 to 32 with the skin word at several places (0, 4 and 8: inside x, y, z), output strides 12 to 32
*/

#include <ksma_skin.h>

#include "ksma_test.h"

#define BOUND_RUN 9.5367431640625e-07   /* 2^-20 */
#define BOUND_OUT 2.384185791015625e-07 /* 2^-22 */
#define N 67
#define NB 40

static double image(const ksma_skin_bone_t *bone, const float s[3], int r, double *pmax) {
    const float *row = &bone->row[r].x;
    double e = (double)row[3], pm = fabs((double)row[3]);
    int c;
    for (c = 0; c < 3; c++) { const double t = (double)row[c] * (double)s[c]; e += t; if (fabs(t) > pm) pm = fabs(t); }
    *pmax = pm;
    return e;
}

/* a bone index: in range, or now and then anything from bone_count to 255 */
static uint32_t index_of(uint32_t bone_count) {
    const uint32_t past = t_rand() % 8u == 0u;
    const uint32_t r = t_rand();
    return past ? bone_count + r % (256u - bone_count) : r % bone_count;
}

int main(void) {
    static const uint32_t layouts[8][2] = { { 12, 0 }, { 12, 8 }, { 16, 4 }, { 16, 12 }, { 20, 16 }, { 24, 20 }, { 24, 12 }, { 32, 28 } };
    static const uint32_t outs[5] = { 12, 16, 20, 24, 32 };
    static uint32_t in[N * 8 + 8], out[N * 8 + 32];
    static ksma_skin_bone_t bones[NB];
    long blended = 0, solo = 0, cut_seen = 0;
    int trial;

    T_CHECK((float)(KSMA_SKIN_SOLO - 1u) * (1.0f / 32767.0f) < 0.999f && (float)KSMA_SKIN_SOLO * (1.0f / 32767.0f) >= 0.999f, "KSMA_SKIN_SOLO is the first q of 0.999");
    T_CHECK((float)KSMA_SKIN_ONE * (1.0f / 32767.0f) == 1.0f, "KSMA_SKIN_ONE is a whole weight");
    T_CHECK(ksma_skin_a(0x00000507u, 8) == 7u && ksma_skin_a(0x00000508u, 8) == 0u, "a past the end is 0");
    T_CHECK(ksma_skin_b(0x00000507u, 8) == 5u && ksma_skin_b(0x00000907u, 8) == 7u && ksma_skin_b(0x00000908u, 8) == 0u, "b past the end is a");
    T_CHECK(ksma_skin_a(0x0000ff10u, 17) == 16u && ksma_skin_b(0x0000ff10u, 17) == 16u && ksma_skin_a(0x000000ffu, 40) == 0u, "indices 16 and 255");

    for (trial = 0; trial < 2400; trial++) {
        const uint32_t count = (uint32_t)(trial % (N + 1)), in_stride = layouts[trial % 8][0], word_at = layouts[trial % 8][1];
        const uint32_t out_stride = outs[(trial / 8) % 5], bone_count = 1u + (uint32_t)trial % NB;
        const int in_xyz = word_at < 12u;   /* the skin word is one of x, y, z */
        uint8_t *ib = (uint8_t *)in + 4, *ob = (uint8_t *)out + 4;   /* on a multiple of 4, not of 8 */
        uint32_t k, a = 0, left = 0, last_a = 0, r;
        shz_mat4x4_t xm, before;

        for (k = 0; k < NB * 12u; k++) ((float *)bones)[k] = k % 4 == 3 ? t_frand(-20, 20) : t_frand(-1, 1);
        for (k = 0; k < count * in_stride / 4u; k++) { const uint32_t bits = t_rand(); memcpy(ib + 4 * k, &bits, 4); }
        for (k = 0; k < count; k++) {
            float *s = (float *)(ib + k * in_stride);
            uint32_t b, q, word;
            if (!left) { a = index_of(bone_count); left = 1u + t_rand() % 20u; }
            left--;
            s[0] = t_frand(-25, 25); s[1] = t_frand(-25, 25); s[2] = t_frand(-25, 25);
            b = index_of(bone_count);
            if (in_xyz) q = 0x3c00u + t_rand() % 0x680u;   /* the word is a float in [2^-7, 2^6) */
            else if (t_rand() % 2u) q = t_rand() % KSMA_SKIN_SOLO;
            else q = (const uint32_t[]){ KSMA_SKIN_ONE, KSMA_SKIN_SOLO, KSMA_SKIN_SOLO - 1u, 0u, KSMA_SKIN_ONE - 1u }[t_rand() % 5u];
            if (t_rand() % 10u == 0u) b = a;
            word =(k + 1u == count && count % 5u == 4u ? 255u : a) | (b << 8) | (q << 16);   /* now and then the last first bone past the end */
            memcpy(ib + k * in_stride + word_at, &word, 4);
            last_a = ksma_skin_a(word, bone_count);
        }
        memset(out, 0x5a, sizeof out);
        for (k = 0; k < 16; k++) before.elem[k] = (float)k * 0.5f - 3.0f;
        shz_xmtrx_load_4x4(&before);
        ksma_skin_blend2((float *)ob, out_stride, ib, in_stride, word_at, bones, bone_count, count);
        shz_xmtrx_store_4x4(&xm);
        if (!count) T_CHECK(!memcmp(&xm, &before, sizeof xm), "count 0: XMTRX changed");
        for (k = 0; k < count; k++) {
            const float *s = (const float *)(ib + k * in_stride), *p = (const float *)(ob + k * out_stride);
            uint32_t word, q, ia, ibn;
            int bl, cut;
            memcpy(&word, ib + k * in_stride + word_at, 4);
            ia = ksma_skin_a(word, bone_count); ibn = ksma_skin_b(word, bone_count); q = word >> 16;
            bl = q < KSMA_SKIN_SOLO && ibn != ia;
            cut = q >= KSMA_SKIN_SOLO && ibn != ia;
            if (!bl) {
                shz_vec3_t want;
                solo++;
                cut_seen += cut;
                shz_xmtrx_load_rows_3x4(&bones[ia].row[0], &bones[ia].row[1], &bones[ia].row[2]);
                want = shz_xmtrx_transform_point3(shz_vec3_init(s[0], s[1], s[2]));
                T_CHECK(!memcmp(p, &want, 12), "vertex %u on one bone: not the plain transform's bits", (unsigned)k);
            } else {
                blended++;
            }
            for (r = 0; r < 3; r++) {
                const float w = (float)q * (1.0f / 32767.0f);
                double pa, pb, e, bound;
                const double ea = image(&bones[ia], s, (int)r, &pa), eb = image(&bones[ibn], s, (int)r, &pb);
                if (bl) {
                    e = (double)w * ea + (double)(1.0f - w) * eb;
                    bound = ((double)w * (pa + fabs(ea)) + (double)(1.0f - w) * (pb + fabs(eb))) * BOUND_RUN + fabs(e) * BOUND_OUT;
                } else {
                    e = ea;
                    bound = (pa + fabs(ea)) * BOUND_RUN * 0.5;
                }
                T_CHECK(fabs((double)p[r] - e) <= bound, "vertex %u axis %u (blended %d): %.9g, exact %.9g", (unsigned)k, (unsigned)r, bl, (double)p[r], e);
                if (cut) {   /* the header's cut term against the exact blend (the last addend: double rounding of the reference) */
                    const double e2 = (double)w * ea + (double)(1.0f - w) * eb;
                    const double cb = bound + (double)(1.0f - w) * fabs(eb - ea) + (fabs(ea) + fabs(eb)) * 0x1p-50;
                    T_CHECK(fabs((double)p[r] - e2) <= cb, "vertex %u axis %u cut at 0.999: %.9g, exact blend %.9g", (unsigned)k, (unsigned)r, (double)p[r], e2);
                }
            }
            for (r = 12; r < out_stride; r++) T_CHECK(ob[k * out_stride + r] == 0x5a, "vertex %u: byte %u of the output written", (unsigned)k, (unsigned)r);
        }
        for (k = 0; k < 32; k++) T_CHECK(ob[count * out_stride + k] == 0x5a, "count %u: written past the last position", (unsigned)count);
        if (count) {
            ksma_skin_blend2((float *)ob, out_stride, ib, in_stride, word_at, bones, bone_count, count);   /* XMTRX as the routine leaves it */
            shz_xmtrx_store_4x4(&xm);
            for (r = 0; r < 3; r++) {
                const float *row = &bones[last_a].row[r].x;
                T_CHECK(xm.elem[r] == row[0] && xm.elem[4 + r] == row[1] && xm.elem[8 + r] == row[2] && xm.elem[12 + r] == row[3], "XMTRX row %u is not the last first bone's", (unsigned)r);
            }
            T_CHECK(xm.elem[3] == 0.0f && xm.elem[7] == 0.0f && xm.elem[11] == 0.0f && xm.elem[15] == 1.0f, "XMTRX's last row is not 0 0 0 1");
        }
    }
    T_CHECK(solo > 0 && cut_seen > 0 && blended > 0, "a kind of vertex was never generated");
    printf("skin: %ld vertices on one bone (%ld cut at 0.999), %ld blended\n", solo, cut_seen, blended);
    return t_done("skin_test");
}
