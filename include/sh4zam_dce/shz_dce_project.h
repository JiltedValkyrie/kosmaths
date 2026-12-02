/* <sh4zam_dce/shz_dce_project.h>: forwards to <kosmaths/ksma_project.h> and gives its names their old shz_dce_ / SHZ_DCE_ spelling.
   New code includes <kosmaths/ksma_project.h> and uses ksma_ / KSMA_. See ../../README.md. */
#ifndef SHZ_DCE_FORWARD_SHZ_DCE_PROJECT_H
#define SHZ_DCE_FORWARD_SHZ_DCE_PROJECT_H

#include <kosmaths/ksma_project.h>

#ifndef SHZ_DCE_ASSERT_ALIGNED
#define SHZ_DCE_ASSERT_ALIGNED KSMA_ASSERT_ALIGNED
#endif
#ifndef SHZ_DCE_IS_ALIGNED
#define SHZ_DCE_IS_ALIGNED KSMA_IS_ALIGNED
#endif
#ifndef SHZ_DCE_PROJECT_NEAR
#define SHZ_DCE_PROJECT_NEAR KSMA_PROJECT_NEAR
#endif
#ifndef SHZ_DCE_PROJECT_SKIP
#define SHZ_DCE_PROJECT_SKIP KSMA_PROJECT_SKIP
#endif
#ifndef SHZ_DCE_PROJECT_X_HI
#define SHZ_DCE_PROJECT_X_HI KSMA_PROJECT_X_HI
#endif
#ifndef SHZ_DCE_PROJECT_X_LO
#define SHZ_DCE_PROJECT_X_LO KSMA_PROJECT_X_LO
#endif
#ifndef SHZ_DCE_PROJECT_Y_HI
#define SHZ_DCE_PROJECT_Y_HI KSMA_PROJECT_Y_HI
#endif
#ifndef SHZ_DCE_PROJECT_Y_LO
#define SHZ_DCE_PROJECT_Y_LO KSMA_PROJECT_Y_LO
#endif
#ifndef SHZ_DCE_SH4
#define SHZ_DCE_SH4 KSMA_SH4
#endif
#ifndef shz_dce_opaquef
#define shz_dce_opaquef ksma_opaquef
#endif
#ifndef shz_dce_project_vertices
#define shz_dce_project_vertices ksma_project_vertices
#endif
#ifndef shz_dce_project_vertices_c
#define shz_dce_project_vertices_c ksma_project_vertices_c
#endif
#ifndef shz_dce_project_vertices_clip_sh4
#define shz_dce_project_vertices_clip_sh4 ksma_project_vertices_clip_sh4
#endif
#ifndef shz_dce_project_vertices_inside_sh4
#define shz_dce_project_vertices_inside_sh4 ksma_project_vertices_inside_sh4
#endif
#ifndef shz_dce_vertex_fmaf
#define shz_dce_vertex_fmaf ksma_vertex_fmaf
#endif
#ifndef shz_dce_view4
#define shz_dce_view4 ksma_view4
#endif
#ifndef shz_dce_view4_size_ok
#define shz_dce_view4_size_ok ksma_view4_size_ok
#endif
#ifndef shz_dce_view4_t
#define shz_dce_view4_t ksma_view4_t
#endif

#endif /* SHZ_DCE_FORWARD_SHZ_DCE_PROJECT_H */
