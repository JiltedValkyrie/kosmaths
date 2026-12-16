/* KOSMOS Maths tests: ksma_mesh_draw, the SH-4 side

   meshdraw_kernels.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Built by sh-elf-gcc (-ml -m4-single; -O2 and -O3; the strict flags and the -ffast-math flags)
   and run by meshdraw_check.c through the interpreter. KSMA_MESH_WALK_MOST is made small, so
   the clipping path tops its walk up many times in one draw.
   - t_draw_sq: the public call, to the store queues: the SH-4 send loops, the SH-4 strip walk
     (ksma_strips_send) and its write-back of the walk's state
   - t_draw_ref: the same steps in plain C, to RAM, on the same machine: ksma_mesh_send_c, or
     ksma_project_vertices_c and ksma_strips_walk_c with the same top-ups
   - t_near_no_room: a clipped triangle sent with too little budget, then with enough
*/

#define KSMA_MESH_WALK_MOST 15u
#define KSMA_SQSEND_NO_QACR_CHECK 1   /* QACR is a hardware register: the interpreter has none */

#include <ksma_mesh.h>

#include "meshdraw_jobs.h"

#define P(type, addr) ((type)(uintptr_t)(addr))
#define MESH(j) P(const ksma_mesh_t *, (j)->mesh)
#define VIEW(j) P(const ksma_mesh_view_t *, (j)->view)

static ksma_mesh_scratch_t job_scratch(const job_draw_t *j) {
    ksma_mesh_scratch_t s;

    s.xf = P(float *, j->xf);
    s.codes = P(uint8_t *, j->codes);
    s.argb = P(uint32_t *, j->argb);
    s.cap = j->cap;
    return s;
}

void t_draw_prepare(job_draw_t *j) {
    ksma_mesh_src_t s;
    uint32_t vtx_n;
    uint32_t list_n;

    s.vtx = P(const ksma_mesh_vtx_t *, j->src_vtx);
    s.vtx_count = j->src_count;
    s.strips = P(const uint16_t *, j->src_list);
    s.strips_len = j->list_len;
    j->ok = (uint32_t)ksma_mesh_bake_size(&s, j->form, &vtx_n, &list_n)
            && ksma_mesh_bake(P(ksma_mesh_t *, j->mesh), P(ksma_mesh_vtx_t *, j->vtx),
                              j->vtx_cap, P(uint16_t *, j->list), j->list_cap, &s, j->form,
                              P(const void *, j->hdr));
    if (j->ok) {
        ksma_mesh_set_clip(P(ksma_mesh_t *, j->mesh), P(const void *, j->hdr_clip),
                           (int)j->cpu_cull);
    }
}

/* The public call to the store queues. */
void t_draw_sq(job_draw_t *j) {
    const ksma_mesh_scratch_t s = job_scratch(j);
    uint32_t sq = j->sq;
    uint32_t budget = j->budget;

    j->path = (uint32_t)ksma_mesh_draw_with(MESH(j), VIEW(j), &s, &sq, &budget, (int)j->how);
    j->sq = sq;
    j->budget = budget;
}

/* ksma_mesh_fallback_ in plain C to RAM: the C projection and the C walk, topped up the
   same way. */
static uintptr_t ref_fallback(const ksma_mesh_t *mesh, const ksma_mesh_view_t *view,
                              const ksma_mesh_scratch_t *scratch, uintptr_t a,
                              uint32_t *budget) {
    const uint32_t pool = ksma_mesh_fallback_need(mesh);
    uint32_t held = pool - KSMA_MESH_WALK_RESERVE;
    ksma_view4_t v4;
    ksma_strips_t s;

    ksma_mesh_view4_(&v4, view);
    ksma_project_vertices_c(scratch->xf, scratch->codes, scratch->argb, mesh->vtx,
                            sizeof(ksma_mesh_vtx_t), mesh->vtx_count, &v4, 1, 0);
    ksma_mesh_walk_set_(&s, mesh, view, scratch);
    ksma_strips_begin(&s, mesh->strips, mesh->strips_len, KSMA_MESH_WALK_RESERVE,
                      KSMA_MESH_WALK_RESERVE);
    ksma_mesh_walk_top_up_(&s, &held);
    for (;;) {
        if (ksma_strips_walk_c(&s, &a, 0)) {
            uint32_t spent = ksma_strips_near_clip(&s, &a, 0, view->clip.near_z);

            while (spent == KSMA_STRIPS_NEAR_NO_ROOM && ksma_mesh_walk_top_up_(&s, &held)) {
                spent = ksma_strips_near_clip(&s, &a, 0, view->clip.near_z);
            }
            if (spent == KSMA_STRIPS_NEAR_NO_ROOM) {
                break;
            }
            s.budget -= spent;
        } else if (ksma_mesh_walk_done_(&s) || !ksma_mesh_walk_top_up_(&s, &held)) {
            break;
        }
    }
    *budget -= pool - (s.budget + held);
    return a;
}

/* The draw's steps in plain C, to RAM at j->out. */
void t_draw_ref(job_draw_t *j) {
    const ksma_mesh_scratch_t s = job_scratch(j);
    const ksma_mesh_t *mesh = MESH(j);
    int path = ksma_mesh_classify(mesh, VIEW(j), VIEW(j)->scale);
    uintptr_t a = j->out;
    uint32_t budget = j->budget;
    uint32_t need;

    if (path == KSMA_MESH_FAST && j->how == KSMA_MESH_DRAW_FALLBACK) {
        path = KSMA_MESH_CLIPPED;
    }
    need = path == KSMA_MESH_FAST ? mesh->send_count : ksma_mesh_fallback_need(mesh);
    if (path != KSMA_MESH_CULLED && budget < need) {
        path = KSMA_MESH_NO_ROOM;
    }
    if (path == KSMA_MESH_FAST) {
        a = ksma_mesh_put_hdr_(mesh->hdr, a, 0);
    } else if (path == KSMA_MESH_CLIPPED) {
        a = ksma_mesh_put_hdr_(mesh->hdr_clip ? mesh->hdr_clip : mesh->hdr, a, 0);
    }
    if (path == KSMA_MESH_FAST) {
        ksma_mesh_send_c(mesh, VIEW(j), &a, 0);
        budget -= mesh->send_count;
    } else if (path == KSMA_MESH_CLIPPED) {
        a = ref_fallback(mesh, VIEW(j), &s, a, &budget);
    }
    j->path = (uint32_t)path;
    j->out = (uint32_t)a;
    j->budget = budget;
}

/* The mesh's first triangle, which crosses the near plane, handed back by the walk and
   clipped with 3 vertices of room above the reserve (its 2 pieces need more): to the store
   queues, then to RAM at j->out. Then with 4 above the reserve, to the store queues. */
void t_near_no_room(job_draw_t *j) {
    const ksma_mesh_scratch_t sc = job_scratch(j);
    const ksma_mesh_t *mesh = MESH(j);
    const float near_z = VIEW(j)->clip.near_z;
    ksma_view4_t v4;
    ksma_strips_t s;
    uintptr_t a = j->out;
    uint32_t sq = j->sq;

    ksma_mesh_view4_(&v4, VIEW(j));
    ksma_project_vertices(sc.xf, sc.codes, sc.argb, mesh->vtx, sizeof(ksma_mesh_vtx_t),
                          mesh->vtx_count, &v4, 1, 0);
    ksma_mesh_walk_set_(&s, mesh, VIEW(j), &sc);
    ksma_strips_begin(&s, mesh->strips, mesh->strips_len, 100u, KSMA_MESH_WALK_RESERVE);
    j->ok = (uint32_t)ksma_strips_walk_c(&s, &a, 0);
    s.budget = s.reserve + 3u;
    j->near_sq = ksma_strips_near_send(&s, &sq, near_z);
    j->near_ram = ksma_strips_near_clip(&s, &a, 0, near_z);
    j->out = (uint32_t)a;
    j->sq = sq;
    s.budget = s.reserve + 4u;
    j->near_fit = ksma_strips_near_send(&s, &sq, near_z);
}
