/* KOSMOS Maths tests: the winding of every triangle the strip walk and the near clip send

   stripwind_test.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   The tile accelerator reads a strip's triangles with alternating winding: triangle j of a
   strip is (p[j], p[j+1], p[j+2]) when j is even and (p[j+1], p[j], p[j+2]) when j is odd,
   counted from the strip's first vertex. Its cull mode then drops a triangle by that winding.
   A source strip follows the same rule. So every triangle sent must face the way its source
   triangle faces, or the tile accelerator culls front faces and draws back faces.

   What is checked, over random strips with rejected and near-clipped triangles among them,
   and with no facing test in the walk (cull 0, as the mesh's clipping path runs it):
   - each triangle in the sent stream, read with the alternating rule from the start of its
     run, turned back into view space from its screen words, faces the way its source triangle
     does (the walk's own facing test, ksma_strips_front_c, on both)
   - this holds for the triangles the walk sends and for the pieces the near clip sends
*/

#include <ksma_strips.h>
#include <ksma_project.h>

#include "ksma_test.h"

#define NEAR        1.0f
#define STRIP_MOST  12u
#define STRIPS      40u
#define VERTS       (STRIPS * STRIP_MOST)
#define LIST_MOST   (STRIPS * (STRIP_MOST + 1u))
#define OUT_MOST    (8u * VERTS)
#define BIG_BUDGET  0x7fffu
#define RESERVE     2u
#define ROUNDS      300u
#define FLAT        1.0e-3f   /* |facing| below this share of the scale: too flat to judge */

static float xf[VERTS * 8u];
static uint8_t codes[VERTS];
static uint32_t argb[VERTS];
static uint16_t list[LIST_MOST];
static uint32_t list_len;
static ksma_strips_vtx_t out[OUT_MOST];

static uint32_t wrong_walk;
static uint32_t wrong_clip;
static uint32_t judged_walk;
static uint32_t judged_clip;

/* Vertex i: view space, u holding its own index so a sent vertex can be traced back. */
static void make_vertex(uint32_t i) {
    float *v = xf + 8u * i;
    uint32_t c = 0u;

    v[0] = t_frand(-6.0f, 6.0f);
    v[1] = t_frand(-6.0f, 6.0f);
    v[2] = t_frand(0.3f, 8.0f);
    v[3] = (float)i;
    v[4] = 0.0f;
    if (v[2] < NEAR)
        c |= KSMA_PROJECT_NEAR;
    else if (v[0] < -v[2])
        c |= KSMA_PROJECT_X_LO;
    else if (v[0] > v[2])
        c |= KSMA_PROJECT_X_HI;
    codes[i] = (uint8_t)c;
    argb[i] = 0xff808080u;
}

/* Strips over fresh vertices each, so a triangle's three indices name one source triangle. */
static void make_strips(void) {
    uint32_t next = 0u;
    uint32_t k;

    list_len = 0u;
    for (k = 0u; k < STRIPS; k++) {
        const uint32_t n = 3u + t_rand() % (STRIP_MOST - 2u);
        uint32_t i;

        list[list_len++] = (uint16_t)n;
        for (i = 0u; i < n; i++) {
            make_vertex(next);
            list[list_len++] = (uint16_t)next;
            next++;
        }
    }
}

/* The facing of (a, b, c) by the walk's test; *flat set when it is too small to judge. */
static int facing(const float *a, const float *b, const float *c, int *flat) {
    const float nx = b[1] * c[2] - b[2] * c[1];
    const float ny = b[2] * c[0] - b[0] * c[2];
    const float nz = b[0] * c[1] - b[1] * c[0];
    const float d = nx * a[0] + ny * a[1] + nz * a[2];
    const float scale = (shz_fabsf(nx) + shz_fabsf(ny) + shz_fabsf(nz))
                        * (shz_fabsf(a[0]) + shz_fabsf(a[1]) + shz_fabsf(a[2]));

    *flat = shz_fabsf(d) <= FLAT * scale;
    return ksma_strips_front_c(a, b, c);
}

/* A sent vertex back in view space, from its screen words. */
static void unproject(const ksma_strips_t *s, const ksma_strips_vtx_t *o, float p[3]) {
    const float z = s->zs / o->z;

    p[0] = (o->x - s->cx) * z / s->sx;
    p[1] = (s->cy - o->y) * z / s->sy;
    p[2] = z;
}

/* The source index a sent vertex carries in its u word (a float). */
static uint32_t index_of(const ksma_strips_vtx_t *o) {
    union {
        uint32_t w;
        float f;
    } u;

    u.w = o->u;
    return (uint32_t)u.f;
}

/* The source triangle with these three vertices, in source winding; 0 when there is none. */
static int source_of(uint32_t a, uint32_t b, uint32_t c, uint32_t src[3]) {
    uint32_t p = 0u;

    while (p < list_len) {
        const uint32_t n = list[p];
        const uint16_t *v = list + p + 1u;
        uint32_t k;

        for (k = 0u; k + 2u < n; k++) {
            const uint32_t x = v[k];
            const uint32_t y = v[k + 1u];
            const uint32_t z = v[k + 2u];
            const int has = (a == x || a == y || a == z) && (b == x || b == y || b == z)
                            && (c == x || c == y || c == z);

            if (has) {
                src[0] = (k & 1u) ? y : x;
                src[1] = (k & 1u) ? x : y;
                src[2] = z;
                return 1;
            }
        }
        p += n + 1u;
    }
    return 0;
}

/* One sent triangle, in the tile accelerator's winding, against the source's facing. */
static void judge(const ksma_strips_t *s, const ksma_strips_vtx_t *p0,
                  const ksma_strips_vtx_t *p1, const ksma_strips_vtx_t *p2,
                  const uint32_t *clipped) {
    float a[3];
    float b[3];
    float c[3];
    uint32_t src[3] = { 0u, 0u, 0u };
    int flat_sent;
    int flat_src;
    int sent;
    int want;

    unproject(s, p0, a);
    unproject(s, p1, b);
    unproject(s, p2, c);
    sent = facing(a, b, c, &flat_sent);
    if (clipped) {
        src[0] = clipped[0];
        src[1] = clipped[1];
        src[2] = clipped[2];
    } else {
        const uint32_t ia = index_of(p0);
        const uint32_t ib = index_of(p1);
        const uint32_t ic = index_of(p2);

        const int found = source_of(ia, ib, ic, src);

        T_CHECK(found, "sent triangle %u %u %u has a source", (unsigned)ia, (unsigned)ib,
                (unsigned)ic);
        if (!found)
            return;
    }
    want = facing(xf + 8u * src[0], xf + 8u * src[1], xf + 8u * src[2], &flat_src);
    if (flat_sent || flat_src)
        return;
    if (clipped) {
        judged_clip++;
        wrong_clip += sent != want;
    } else {
        judged_walk++;
        wrong_walk += sent != want;
    }
}

/* The sent vertices [from, to), read as strips that end at the end-of-strip flag. */
static void judge_stream(const ksma_strips_t *s, uint32_t from, uint32_t to,
                         const uint32_t *clipped) {
    uint32_t start = from;
    uint32_t i;

    for (i = from; i < to; i++) {
        if (i >= start + 2u) {
            const uint32_t j = i - start - 2u;   /* the triangle's place in its strip */
            const ksma_strips_vtx_t *first = (j & 1u) ? &out[i - 1u] : &out[i - 2u];
            const ksma_strips_vtx_t *second = (j & 1u) ? &out[i - 2u] : &out[i - 1u];

            judge(s, first, second, &out[i], clipped);
        }
        if (out[i].flags == KSMA_STRIPS_VERTEX_EOL)
            start = i + 1u;
    }
}

static void walk_round(void) {
    ksma_strips_t s;
    uintptr_t a = (uintptr_t)out;

    make_strips();
    s.xf = xf;
    s.codes = codes;
    s.argb = argb;
    s.oargb = 0u;
    s.sx = 400.0f;
    s.sy = 400.0f;
    s.cx = 320.0f;
    s.cy = 240.0f;
    s.zs = 1.0f;
    s.reject_mask = KSMA_PROJECT_NEAR | KSMA_PROJECT_X_LO | KSMA_PROJECT_X_HI;
    s.clip_mask = KSMA_PROJECT_NEAR;
    s.cull = 0u;
    ksma_strips_begin(&s, list, list_len, BIG_BUDGET, RESERVE);
    for (;;) {
        const uint32_t from = (uint32_t)((a - (uintptr_t)out) / 32u);
        int handed_back = ksma_strips_walk_c(&s, &a, 0);
        uint32_t spent;
        uint32_t at;

        judge_stream(&s, from, (uint32_t)((a - (uintptr_t)out) / 32u), NULL);
        if (!handed_back)
            break;
        at = (uint32_t)((a - (uintptr_t)out) / 32u);
        spent = ksma_strips_near_clip(&s, &a, 0, NEAR);
        T_CHECK(spent != KSMA_STRIPS_NEAR_NO_ROOM, "the clip fits");
        s.budget -= spent;
        judge_stream(&s, at, (uint32_t)((a - (uintptr_t)out) / 32u), s.clipped);
    }
}

int main(void) {
    uint32_t i;

    for (i = 0u; i < ROUNDS; i++) {
        walk_round();
    }
    printf("winding: walk %u of %u judged triangles wrong, clip %u of %u\n",
           (unsigned)wrong_walk, (unsigned)judged_walk, (unsigned)wrong_clip,
           (unsigned)judged_clip);
    T_CHECK(judged_walk > 1000u && judged_clip > 100u, "enough triangles judged");
    T_CHECK(wrong_walk == 0u, "walk: every sent triangle faces as its source");
    T_CHECK(wrong_clip == 0u, "near clip: every piece faces as its source");
    return t_done("stripwind_test");
}
