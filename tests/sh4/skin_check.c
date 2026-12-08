/* KOSMOS Maths tests: ksma_skin.h as the SH-4 runs it

   skin_check.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   skin_check <skin_kernels.elf>
   - a vertex on one bone: the SH-4 loop's 12 bytes equal the plain C form's (the same FTRV on the same XMTRX): "bit-identical: yes"
   - a blended vertex: the SH-4 loop and the C form each within the header's bound of the exact w A v + (1 - w) B v (in double, with
     the float w both compute); the count of blended vertices whose bytes differ between the two is printed
   - a vertex cut at 0.999 (q at least KSMA_SKIN_SOLO, two different bones): within FTRV's bound of A v, and within that bound plus
     (1 - w) |B v - A v| of the exact blend
   - indices past bone_count up to 255, bone counts 1 to 40, the weights either side of KSMA_SKIN_SOLO, the second bone equal to the first
   - only the 12 bytes of each output position are written, nothing past the last; XMTRX afterwards is the last vertex's first bone
     after the index rule (its rows, last row 0 0 0 1); count 0 leaves XMTRX as it was; a second run with other garbage in the
     scratch registers gives the same bytes
   - nothing is read in the 64 bytes before and after the records and the bones, nor anywhere in the outputs, and count 0 reads no
     bone (the interpreter faults a read there)
   - records, bones and outputs on a multiple of 4 that is not one of 8; record strides 12, 16, 20, 24, 32 with the skin word at 0, 4,
     8 (inside x, y, z), 12, 16, 20, 28; output strides 12, 16, 20, 24, 32; counts 0 to 41 and 257; runs of one first bone from 1 to
     20 vertices
*/

#include <ksma_skin.h>

#include "sh4_check.h"
#include "skin_jobs.h"

#define BOUND_RUN 9.5367431640625e-07   /* 2^-20 */
#define BOUND_OUT 2.384185791015625e-07 /* 2^-22 */
#define GUARD 64u

static long blended_seen, blended_differ, solo_seen, cut_seen;

/* the exact image of (x, y, z, 1) under a bone, and the largest of its four products, axis r */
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

static void run(uint32_t count, uint32_t in_stride, uint32_t word_at, uint32_t out_stride, uint32_t bone_count, uint32_t blend_pct) {
    const uint32_t ob = count * out_stride + 64, ib = count * in_stride, bb = bone_count * 48u;
    const uint32_t aj = ram(sizeof(job_skin_t), 4, 0), ab0 = ram(bb + 2u * GUARD, 8, 4), ain0 = ram(ib + 2u * GUARD, 8, 4);
    const uint32_t ab = ab0 + GUARD, ain = ain0 + GUARD;
    const uint32_t ao1 = ram(ob, 8, 4), ao2 = ram(ob, 8, 4), ax = ram(64, 8, 0);
    const int in_xyz = word_at < 12u;   /* the skin word is one of x, y, z */
    job_skin_t *j = (job_skin_t *)host(aj, sizeof *j);
    ksma_skin_bone_t *bones = (ksma_skin_bone_t *)host(ab, bb);
    uint8_t *in = (uint8_t *)host(ain0, ib + 2u * GUARD) + GUARD, *o1 = (uint8_t *)host(ao1, ob), *o2 = (uint8_t *)host(ao2, ob);
    float *xm = (float *)host(ax, 64);
    uint8_t *keep = (uint8_t *)malloc(ob);
    float before[16];
    uint32_t k, a = 0, left = 0, last_a = 0;

    for (k = 0; k < bone_count * 12u; k++) ((float *)bones)[k] = k % 4 == 3 ? t_frand(-20, 20) : t_frand(-1, 1);
    for (k = 0; k < ib / 4u; k++) { const uint32_t bits = t_rand(); memcpy(in + 4 * k, &bits, 4); }   /* the bytes not read: anything */
    for (k = 0; k < count; k++) {
        float *s = (float *)(in + k * in_stride);
        uint32_t b, q, word;
        const uint32_t pick = t_rand() % 100u;
        if (!left) { a = index_of(bone_count); left = 1u + t_rand() % 20u; }
        left--;
        s[0] = t_frand(-25, 25); s[1] = t_frand(-25, 25); s[2] = t_frand(-25, 25);
        b = index_of(bone_count);
        if (in_xyz) q = 0x3c00u + t_rand() % 0x680u;   /* the word is a float in [2^-7, 2^6): blended unless b is a */
        else if (pick < blend_pct) q = t_rand() % KSMA_SKIN_SOLO;   /* blended unless b is a */
        else q = (const uint32_t[]){ KSMA_SKIN_ONE, KSMA_SKIN_SOLO, KSMA_SKIN_SOLO - 1u, 0u, KSMA_SKIN_ONE - 1u }[t_rand() % 5u];
        if (t_rand() % 10u == 0u) b = a;
        word = (k + 1u == count && count % 5u == 4u ? 255u : a) | (b << 8) | (q << 16);   /* now and then the last first bone past the end */
        memcpy(in + k * in_stride + word_at, &word, 4);
        last_a = ksma_skin_a(word, bone_count);
    }
    memset(o1, 0x5a, ob); memset(o2, 0x5a, ob);
    j->bones = ab; j->bone_count = bone_count; j->in = ain; j->in_stride = in_stride; j->word_at = word_at; j->count = count; j->out_stride = out_stride;
    j->out_asm = ao1; j->out_c = ao2; j->xmtrx_asm = ax;
    for (k = 0; k < 16; k++) before[k] = (float)k * 0.5f - 3.0f;
    sh4_xmtrx_set(S, before);
    sh4_watch(S, 0, 0);
    T_CHECK(sh4_watch(S, ain0, ain) == 0 && sh4_watch(S, ain + ib, ain + ib + GUARD) == 0 && sh4_watch(S, ao1, ao1 + ob) == 0 &&
            sh4_watch(S, ao2, ao2 + ob) == 0, "count %u: a read watch was refused", (unsigned)count);
    if (count) T_CHECK(sh4_watch(S, ab0, ab) == 0 && sh4_watch(S, ab + bb, ab + bb + GUARD) == 0, "count %u: a read watch was refused", (unsigned)count);
    else T_CHECK(sh4_watch(S, ab0, ab + bb + GUARD) == 0, "count 0: a read watch was refused");   /* count 0 reads no bone at all */
    call("_t_skin", aj);
    for (k = 0; k < count; k++) {
        const uint8_t *rec = in + k * in_stride;
        const float *s = (const float *)rec, *p1 = (const float *)(o1 + k * out_stride), *p2 = (const float *)(o2 + k * out_stride);
        uint32_t word, q, ia, ib2, r;
        int blended, cut;
        memcpy(&word, rec + word_at, 4);
        ia = ksma_skin_a(word, bone_count); ib2 = ksma_skin_b(word, bone_count); q = word >> 16;
        blended = q < KSMA_SKIN_SOLO && ib2 != ia;
        cut = q >= KSMA_SKIN_SOLO && ib2 != ia;
        if (!blended) {
            solo_seen++;
            cut_seen += cut;
            T_CHECK(!memcmp(p1, p2, 12), "count %u: vertex %u on one bone differs from the C form", (unsigned)count, (unsigned)k);
        } else {
            blended_seen++;
            blended_differ += memcmp(p1, p2, 12) != 0;
        }
        for (r = 0; r < 3; r++) {
            const float w = (float)q * (1.0f / 32767.0f);
            double pa, pb, e, bound;
            const double ea = image(&bones[ia], s, (int)r, &pa), eb = image(&bones[ib2], s, (int)r, &pb);
            if (blended) {
                e = (double)w * ea + (double)(1.0f - w) * eb;
                bound = ((double)w * (pa + fabs(ea)) + (double)(1.0f - w) * (pb + fabs(eb))) * BOUND_RUN + fabs(e) * BOUND_OUT;
            } else {
                e = ea;
                bound = (pa + fabs(ea)) * BOUND_RUN * 0.5;
            }
            T_CHECK(fabs((double)p1[r] - e) <= bound, "count %u: vertex %u axis %u (blended %d): %.9g, exact %.9g", (unsigned)count, (unsigned)k, (unsigned)r,
                    blended, (double)p1[r], e);
            T_CHECK(fabs((double)p2[r] - e) <= bound, "count %u: vertex %u axis %u (blended %d): C form %.9g, exact %.9g", (unsigned)count, (unsigned)k,
                    (unsigned)r, blended, (double)p2[r], e);
            if (cut) {   /* the header's cut term against the exact blend (the last addend: double rounding of the reference) */
                const double eb2 = (double)w * ea + (double)(1.0f - w) * eb;
                const double cb = bound + (double)(1.0f - w) * fabs(eb - ea) + (fabs(ea) + fabs(eb)) * 0x1p-50;
                T_CHECK(fabs((double)p1[r] - eb2) <= cb, "count %u: vertex %u axis %u cut at 0.999: %.9g, exact blend %.9g", (unsigned)count, (unsigned)k,
                        (unsigned)r, (double)p1[r], eb2);
                T_CHECK(fabs((double)p2[r] - eb2) <= cb, "count %u: vertex %u axis %u cut at 0.999: C form %.9g, exact blend %.9g", (unsigned)count,
                        (unsigned)k, (unsigned)r, (double)p2[r], eb2);
            }
        }
        for (r = 12; r < out_stride; r++) T_CHECK(o1[k * out_stride + r] == 0x5a, "count %u: vertex %u: byte %u of the output written", (unsigned)count, (unsigned)k, (unsigned)r);
    }
    for (k = 0; k < 64; k++) T_CHECK(o1[count * out_stride + k] == 0x5a, "count %u: written past the last position", (unsigned)count);
    if (count) {   /* XMTRX: the last first bone's rows, as SH4ZAM's row loader leaves them */
        float want[16];
        uint32_t r;
        for (r = 0; r < 3; r++) { const float *row = &bones[last_a].row[r].x; want[r] = row[0]; want[4 + r] = row[1]; want[8 + r] = row[2]; want[12 + r] = row[3]; }
        want[3] = want[7] = want[11] = 0.0f; want[15] = 1.0f;
        T_CHECK(!memcmp(xm, want, 64), "count %u: XMTRX is not the last vertex's first bone", (unsigned)count);
    } else {
        T_CHECK(!memcmp(xm, before, 64), "count 0: XMTRX changed");
    }
    memcpy(keep, o1, ob);
    memset(o1, 0x5a, ob);
    call("_t_skin", aj);   /* again, other garbage in the scratch registers */
    T_CHECK(!memcmp(keep, o1, ob), "count %u: a second run gave other bytes", (unsigned)count);
    sh4_watch(S, 0, 0);
    free(keep);
    sh4_alloc_reset(S);
}

int main(int argc, char **argv) {
    static const uint32_t layouts[8][2] = { { 12, 0 }, { 12, 8 }, { 16, 4 }, { 16, 12 }, { 20, 16 }, { 24, 20 }, { 24, 12 }, { 32, 28 } };
    static const uint32_t outs[5] = { 12, 16, 20, 24, 32 };
    const int rc = check_open(argc, argv);
    uint32_t count, l, o;
    if (rc) return rc;
    for (l = 0; l < 8; l++)
        for (o = 0; o < 5; o++) {
            for (count = 0; count <= 41; count++) run(count, layouts[l][0], layouts[l][1], outs[o], 1u + count % 40u, count % 3u == 0 ? 0u : count % 3u == 1 ? 30u : 90u);
            run(257, layouts[l][0], layouts[l][1], outs[o], 40, 40);
        }
    T_CHECK(solo_seen > 0 && cut_seen > 0 && blended_seen > 0, "a kind of vertex was never generated");
    printf("skin: %ld vertices on one bone (bit-identical to the C form; %ld of them cut at 0.999, within the cut's bound of the blend), %ld blended "
           "(%ld of them differ from the C form in the last bits, all within the bound)\n", solo_seen, cut_seen, blended_seen, blended_differ);
    return t_done("skin_check");
}
