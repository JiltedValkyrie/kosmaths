/* <sh4zam_dce/shz_dce_vector.h>: forwards to <kosmaths/ksma_vector.h> and gives its names their old shz_dce_ / SHZ_DCE_ spelling.
   New code includes <kosmaths/ksma_vector.h> and uses ksma_ / KSMA_. See ../../README.md. */
#ifndef SHZ_DCE_FORWARD_SHZ_DCE_VECTOR_H
#define SHZ_DCE_FORWARD_SHZ_DCE_VECTOR_H

#include <kosmaths/ksma_vector.h>

#ifndef SHZ_DCE_ASSERT_ALIGNED
#define SHZ_DCE_ASSERT_ALIGNED KSMA_ASSERT_ALIGNED
#endif
#ifndef SHZ_DCE_REWORK_FIPR
#define SHZ_DCE_REWORK_FIPR KSMA_REWORK_FIPR
#endif
#ifndef SHZ_DCE_SH4
#define SHZ_DCE_SH4 KSMA_SH4
#endif
#ifndef shz_dce_vec3_cross_batch
#define shz_dce_vec3_cross_batch ksma_vec3_cross_batch
#endif
#ifndef shz_dce_vec3_dot4
#define shz_dce_vec3_dot4 ksma_vec3_dot4
#endif
#ifndef shz_dce_vec3_dot_batch
#define shz_dce_vec3_dot_batch ksma_vec3_dot_batch
#endif
#ifndef shz_dce_vec3_dot_batch_c
#define shz_dce_vec3_dot_batch_c ksma_vec3_dot_batch_c
#endif
#ifndef shz_dce_vec3_dot_batch_sh4
#define shz_dce_vec3_dot_batch_sh4 ksma_vec3_dot_batch_sh4
#endif
#ifndef shz_dce_vec3_dot_fipr_one_sh4
#define shz_dce_vec3_dot_fipr_one_sh4 ksma_vec3_dot_fipr_one_sh4
#endif
#ifndef shz_dce_vec3_magnitude_fipr
#define shz_dce_vec3_magnitude_fipr ksma_vec3_magnitude_fipr
#endif
#ifndef shz_dce_vec3_normalize_batch
#define shz_dce_vec3_normalize_batch ksma_vec3_normalize_batch
#endif
#ifndef shz_dce_vec3_normalize_batch_sh4
#define shz_dce_vec3_normalize_batch_sh4 ksma_vec3_normalize_batch_sh4
#endif
#ifndef shz_dce_vec3_normalize_one_sh4
#define shz_dce_vec3_normalize_one_sh4 ksma_vec3_normalize_one_sh4
#endif
#ifndef shz_dce_vec4_normalize
#define shz_dce_vec4_normalize ksma_vec4_normalize
#endif

#endif /* SHZ_DCE_FORWARD_SHZ_DCE_VECTOR_H */
