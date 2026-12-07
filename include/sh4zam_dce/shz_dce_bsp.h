/* <sh4zam_dce/shz_dce_bsp.h>: forwards to <kosmaths/ksma_bsp.h> and gives its names their old shz_dce_ / SHZ_DCE_ spelling.
   New code includes <kosmaths/ksma_bsp.h> and uses ksma_ / KSMA_. See ../../README.md. */
#ifndef SHZ_DCE_FORWARD_SHZ_DCE_BSP_H
#define SHZ_DCE_FORWARD_SHZ_DCE_BSP_H

#include <kosmaths/ksma_bsp.h>

#ifndef SHZ_DCE_ASSERT_ALIGNED
#define SHZ_DCE_ASSERT_ALIGNED KSMA_ASSERT_ALIGNED
#endif
#ifndef SHZ_DCE_SH4
#define SHZ_DCE_SH4 KSMA_SH4
#endif
#ifndef shz_dce_bsp_descend_segment
#define shz_dce_bsp_descend_segment ksma_bsp_descend_segment
#endif
#ifndef shz_dce_bsp_descend_segment_c
#define shz_dce_bsp_descend_segment_c ksma_bsp_descend_segment_c
#endif
#ifndef shz_dce_bsp_descend_segment_sh4
#define shz_dce_bsp_descend_segment_sh4 ksma_bsp_descend_segment_sh4
#endif
#ifndef shz_dce_bsp_descend_single
#define shz_dce_bsp_descend_single ksma_bsp_descend_single
#endif
#ifndef shz_dce_bsp_descend_single_c
#define shz_dce_bsp_descend_single_c ksma_bsp_descend_single_c
#endif
#ifndef shz_dce_bsp_descend_single_sh4
#define shz_dce_bsp_descend_single_sh4 ksma_bsp_descend_single_sh4
#endif

#endif /* SHZ_DCE_FORWARD_SHZ_DCE_BSP_H */
