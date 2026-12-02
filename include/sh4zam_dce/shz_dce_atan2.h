/* <sh4zam_dce/shz_dce_atan2.h>: forwards to <kosmaths/ksma_atan2.h> and gives its names their old shz_dce_ / SHZ_DCE_ spelling.
   New code includes <kosmaths/ksma_atan2.h> and uses ksma_ / KSMA_. See ../../README.md. */
#ifndef SHZ_DCE_FORWARD_SHZ_DCE_ATAN2_H
#define SHZ_DCE_FORWARD_SHZ_DCE_ATAN2_H

#include <kosmaths/ksma_atan2.h>

#ifndef SHZ_DCE_ATAN2_TERMS
#define SHZ_DCE_ATAN2_TERMS KSMA_ATAN2_TERMS
#endif
#ifndef shz_dce_atan2f
#define shz_dce_atan2f ksma_atan2f
#endif

#endif /* SHZ_DCE_FORWARD_SHZ_DCE_ATAN2_H */
