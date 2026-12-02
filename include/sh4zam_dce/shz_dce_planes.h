/* <sh4zam_dce/shz_dce_planes.h>: forwards to <kosmaths/ksma_planes.h> and gives its names their old shz_dce_ / SHZ_DCE_ spelling.
   New code includes <kosmaths/ksma_planes.h> and uses ksma_ / KSMA_. See ../../README.md. */
#ifndef SHZ_DCE_FORWARD_SHZ_DCE_PLANES_H
#define SHZ_DCE_FORWARD_SHZ_DCE_PLANES_H

#include <kosmaths/ksma_planes.h>

#ifndef SHZ_DCE_ASSERT_ALIGNED
#define SHZ_DCE_ASSERT_ALIGNED KSMA_ASSERT_ALIGNED
#endif
#ifndef SHZ_DCE_OUTCODE_ALL
#define SHZ_DCE_OUTCODE_ALL KSMA_OUTCODE_ALL
#endif
#ifndef SHZ_DCE_OUTCODE_ANY
#define SHZ_DCE_OUTCODE_ANY KSMA_OUTCODE_ANY
#endif
#ifndef SHZ_DCE_SH4
#define SHZ_DCE_SH4 KSMA_SH4
#endif
#ifndef SHZ_DCE_SPHERE_CROSS
#define SHZ_DCE_SPHERE_CROSS KSMA_SPHERE_CROSS
#endif
#ifndef SHZ_DCE_SPHERE_OUT
#define SHZ_DCE_SPHERE_OUT KSMA_SPHERE_OUT
#endif
#ifndef shz_dce_outcode4
#define shz_dce_outcode4 ksma_outcode4
#endif
#ifndef shz_dce_planes4
#define shz_dce_planes4 ksma_planes4
#endif
#ifndef shz_dce_planes4_dist
#define shz_dce_planes4_dist ksma_planes4_dist
#endif
#ifndef shz_dce_planes4_load
#define shz_dce_planes4_load ksma_planes4_load
#endif
#ifndef shz_dce_planes4_outcode
#define shz_dce_planes4_outcode ksma_planes4_outcode
#endif
#ifndef shz_dce_planes4_outcode_batch
#define shz_dce_planes4_outcode_batch ksma_planes4_outcode_batch
#endif
#ifndef shz_dce_planes4_outcode_batch_c
#define shz_dce_planes4_outcode_batch_c ksma_planes4_outcode_batch_c
#endif
#ifndef shz_dce_planes4_outcode_batch_sh4
#define shz_dce_planes4_outcode_batch_sh4 ksma_planes4_outcode_batch_sh4
#endif
#ifndef shz_dce_planes4_set
#define shz_dce_planes4_set ksma_planes4_set
#endif
#ifndef shz_dce_planes4_t
#define shz_dce_planes4_t ksma_planes4_t
#endif
#ifndef shz_dce_planes6
#define shz_dce_planes6 ksma_planes6
#endif
#ifndef shz_dce_planes6_cull_batch
#define shz_dce_planes6_cull_batch ksma_planes6_cull_batch
#endif
#ifndef shz_dce_planes6_cull_batch_c
#define shz_dce_planes6_cull_batch_c ksma_planes6_cull_batch_c
#endif
#ifndef shz_dce_planes6_cull_batch_sh4
#define shz_dce_planes6_cull_batch_sh4 ksma_planes6_cull_batch_sh4
#endif
#ifndef shz_dce_planes6_dist
#define shz_dce_planes6_dist ksma_planes6_dist
#endif
#ifndef shz_dce_planes6_load
#define shz_dce_planes6_load ksma_planes6_load
#endif
#ifndef shz_dce_planes6_set
#define shz_dce_planes6_set ksma_planes6_set
#endif
#ifndef shz_dce_planes6_sphere
#define shz_dce_planes6_sphere ksma_planes6_sphere
#endif
#ifndef shz_dce_planes6_t
#define shz_dce_planes6_t ksma_planes6_t
#endif

#endif /* SHZ_DCE_FORWARD_SHZ_DCE_PLANES_H */
