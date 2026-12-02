/* <sh4zam_dce/shz_dce_pvr.h>: forwards to <kosmaths/ksma_pvr.h> and gives its names their old shz_dce_ / SHZ_DCE_ spelling.
   New code includes <kosmaths/ksma_pvr.h> and uses ksma_ / KSMA_. See ../../README.md. */
#ifndef SHZ_DCE_FORWARD_SHZ_DCE_PVR_H
#define SHZ_DCE_FORWARD_SHZ_DCE_PVR_H

#include <kosmaths/ksma_pvr.h>

#ifndef SHZ_DCE_ASSERT_ALIGNED
#define SHZ_DCE_ASSERT_ALIGNED KSMA_ASSERT_ALIGNED
#endif
#ifndef SHZ_DCE_IS_ALIGNED
#define SHZ_DCE_IS_ALIGNED KSMA_IS_ALIGNED
#endif
#ifndef SHZ_DCE_SH4
#define SHZ_DCE_SH4 KSMA_SH4
#endif
#ifndef shz_dce_pvr_project
#define shz_dce_pvr_project ksma_pvr_project
#endif
#ifndef shz_dce_pvr_project_c
#define shz_dce_pvr_project_c ksma_pvr_project_c
#endif
#ifndef shz_dce_pvr_project_sh4
#define shz_dce_pvr_project_sh4 ksma_pvr_project_sh4
#endif

#endif /* SHZ_DCE_FORWARD_SHZ_DCE_PVR_H */
