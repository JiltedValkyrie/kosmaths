/* KOSMOS Maths tests: ksma_mesh_send_lit2, the SH-4 side

   meshlit2_kernels.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   Built by sh-elf-gcc (-ml -m4-single; -O2 and -O3; the strict flags and the -ffast-math flags)
   and run by meshlit2_check.c through the interpreter.
   - t_lit2_send: the public send, to RAM or to the store queues
   - t_lit2_argb: the colour word of each normal, as the send works it out on the SH-4
   - t_lit2_make: ksma_mesh_light2_make, from the light's own fields
*/

#include <ksma_mesh_lit2.h>

#include "meshlit2_jobs.h"

#define P(type, addr) ((type)(uintptr_t)(addr))

/* Zeroed once by the loader; only the fields the send reads are set for each job. */
static ksma_mesh_t job_mesh;

static const ksma_mesh_t *mesh_of(const job_lit2_t *j) {
    job_mesh.vtx = P(ksma_mesh_vtx_t *, j->vtx);
    job_mesh.vtx_count = j->vtx_count;
    job_mesh.send_count = j->send_count;
    job_mesh.strip_count = j->strip_count;
    job_mesh.form = j->form;
    return &job_mesh;
}

void t_lit2_send(job_lit2_t *j) {
    uintptr_t a = j->dst;

    ksma_mesh_send_lit2(mesh_of(j), P(const ksma_mesh_view_t *, j->view),
                        P(const float (*)[4], j->normals),
                        P(const ksma_mesh_light2_t *, j->light), &a, (int)j->ring);
    j->dst = (uint32_t)a;
}

void t_lit2_argb(job_lit2_t *j) {
    const float (*n)[4] = P(const float (*)[4], j->normals);
    const ksma_mesh_light2_t *light = P(const ksma_mesh_light2_t *, j->light);
    uint32_t *out = P(uint32_t *, j->argb);
    uint32_t i;

    for (i = 0; i < j->vtx_count; i++) {
        out[i] = ksma_mesh_lit2_argb_c(n[i], light);
    }
}

/* Remakes the light in place from its own fields, with a scale of 1: the check compares it
   with the host's make. */
void t_lit2_make(job_lit2_t *j) {
    ksma_mesh_light2_t *light = P(ksma_mesh_light2_t *, j->light);
    const shz_vec3_t l0 = light->l0;
    const shz_vec3_t l1 = light->l1;
    float amb[3];
    float c0[3];
    float c1[3];
    unsigned k;

    for (k = 0u; k < 3u; k++) {
        amb[k] = light->amb[k];
        c0[k] = light->c0[k];
        c1[k] = light->c1[k];
    }
    ksma_mesh_light2_make(light, l0, l1, 1.0f, amb, c0, c1, light->alpha);
}
