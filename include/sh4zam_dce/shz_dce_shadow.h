/* <sh4zam_dce/shz_dce_shadow.h>: forwards to <kosmaths/ksma_shadow.h> and gives its names their old shz_dce_ / SHZ_DCE_ spelling.
   New code includes <kosmaths/ksma_shadow.h> and uses ksma_ / KSMA_. See ../../README.md. */
#ifndef SHZ_DCE_FORWARD_SHZ_DCE_SHADOW_H
#define SHZ_DCE_FORWARD_SHZ_DCE_SHADOW_H

#include <kosmaths/ksma_shadow.h>

#ifndef SHZ_DCE_ASSERT_ALIGNED
#define SHZ_DCE_ASSERT_ALIGNED KSMA_ASSERT_ALIGNED
#endif
#ifndef SHZ_DCE_SH4
#define SHZ_DCE_SH4 KSMA_SH4
#endif
#ifndef shz_dce_shadow_compare_batch
#define shz_dce_shadow_compare_batch ksma_shadow_compare_batch
#endif
#ifndef shz_dce_shadow_compare_batch_c
#define shz_dce_shadow_compare_batch_c ksma_shadow_compare_batch_c
#endif
#ifndef shz_dce_shadow_compare_batch_sh4
#define shz_dce_shadow_compare_batch_sh4 ksma_shadow_compare_batch_sh4
#endif
#ifndef shz_dce_shadow_compare_uniform
#define shz_dce_shadow_compare_uniform ksma_shadow_compare_uniform
#endif
#ifndef shz_dce_shadow_compare_uniform_c
#define shz_dce_shadow_compare_uniform_c ksma_shadow_compare_uniform_c
#endif
#ifndef shz_dce_shadow_compare_uniform_sh4
#define shz_dce_shadow_compare_uniform_sh4 ksma_shadow_compare_uniform_sh4
#endif
#ifndef shz_dce_shadow_is_uniform
#define shz_dce_shadow_is_uniform ksma_shadow_is_uniform
#endif
#ifndef shz_dce_shadow_map
#define shz_dce_shadow_map ksma_shadow_map
#endif
#ifndef shz_dce_shadow_map_t
#define shz_dce_shadow_map_t ksma_shadow_map_t
#endif
#ifndef shz_dce_shadow_uni_prep_t
#define shz_dce_shadow_uni_prep_t ksma_shadow_uni_prep_t
#endif

#endif /* SHZ_DCE_FORWARD_SHZ_DCE_SHADOW_H */
