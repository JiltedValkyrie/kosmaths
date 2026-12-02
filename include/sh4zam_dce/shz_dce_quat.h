/* <sh4zam_dce/shz_dce_quat.h>: forwards to <kosmaths/ksma_quat.h> and gives its names their old shz_dce_ / SHZ_DCE_ spelling.
   New code includes <kosmaths/ksma_quat.h> and uses ksma_ / KSMA_. See ../../README.md. */
#ifndef SHZ_DCE_FORWARD_SHZ_DCE_QUAT_H
#define SHZ_DCE_FORWARD_SHZ_DCE_QUAT_H

#include <kosmaths/ksma_quat.h>

#ifndef SHZ_DCE_ASSERT_ALIGNED
#define SHZ_DCE_ASSERT_ALIGNED KSMA_ASSERT_ALIGNED
#endif
#ifndef SHZ_DCE_SH4
#define SHZ_DCE_SH4 KSMA_SH4
#endif
#ifndef shz_dce_quat_mult
#define shz_dce_quat_mult ksma_quat_mult
#endif
#ifndef shz_dce_quat_mult_batch
#define shz_dce_quat_mult_batch ksma_quat_mult_batch
#endif
#ifndef shz_dce_quat_mult_batch_c
#define shz_dce_quat_mult_batch_c ksma_quat_mult_batch_c
#endif
#ifndef shz_dce_quat_mult_batch_sh4
#define shz_dce_quat_mult_batch_sh4 ksma_quat_mult_batch_sh4
#endif
#ifndef shz_dce_quat_nlerp
#define shz_dce_quat_nlerp ksma_quat_nlerp
#endif
#ifndef shz_dce_quat_nlerp_batch
#define shz_dce_quat_nlerp_batch ksma_quat_nlerp_batch
#endif
#ifndef shz_dce_quat_nlerp_batch_c
#define shz_dce_quat_nlerp_batch_c ksma_quat_nlerp_batch_c
#endif
#ifndef shz_dce_quat_nlerp_batch_sh4
#define shz_dce_quat_nlerp_batch_sh4 ksma_quat_nlerp_batch_sh4
#endif
#ifndef shz_dce_quat_normalize
#define shz_dce_quat_normalize ksma_quat_normalize
#endif
#ifndef shz_dce_quat_normalize_batch
#define shz_dce_quat_normalize_batch ksma_quat_normalize_batch
#endif
#ifndef shz_dce_quat_normalize_batch_c
#define shz_dce_quat_normalize_batch_c ksma_quat_normalize_batch_c
#endif
#ifndef shz_dce_quat_normalize_batch_sh4
#define shz_dce_quat_normalize_batch_sh4 ksma_quat_normalize_batch_sh4
#endif

#endif /* SHZ_DCE_FORWARD_SHZ_DCE_QUAT_H */
