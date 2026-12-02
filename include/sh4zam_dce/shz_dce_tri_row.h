/* <sh4zam_dce/shz_dce_tri_row.h>: forwards to <kosmaths/ksma_tri_row.h> and gives its names their old shz_dce_ / SHZ_DCE_ spelling.
   New code includes <kosmaths/ksma_tri_row.h> and uses ksma_ / KSMA_. See ../../README.md. */
#ifndef SHZ_DCE_FORWARD_SHZ_DCE_TRI_ROW_H
#define SHZ_DCE_FORWARD_SHZ_DCE_TRI_ROW_H

#include <kosmaths/ksma_tri_row.h>

#ifndef SHZ_DCE_ASSERT_ALIGNED
#define SHZ_DCE_ASSERT_ALIGNED KSMA_ASSERT_ALIGNED
#endif
#ifndef SHZ_DCE_SH4
#define SHZ_DCE_SH4 KSMA_SH4
#endif
#ifndef SHZ_DCE_TRI_ROW_IW_FLOOR
#define SHZ_DCE_TRI_ROW_IW_FLOOR KSMA_TRI_ROW_IW_FLOOR
#endif
#ifndef shz_dce_tri_row_step
#define shz_dce_tri_row_step ksma_tri_row_step
#endif
#ifndef shz_dce_tri_row_step_c
#define shz_dce_tri_row_step_c ksma_tri_row_step_c
#endif
#ifndef shz_dce_tri_row_step_sh4
#define shz_dce_tri_row_step_sh4 ksma_tri_row_step_sh4
#endif
#ifndef shz_dce_tri_row_t
#define shz_dce_tri_row_t ksma_tri_row_t
#endif

#endif /* SHZ_DCE_FORWARD_SHZ_DCE_TRI_ROW_H */
