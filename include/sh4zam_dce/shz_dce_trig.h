/* <sh4zam_dce/shz_dce_trig.h>: forwards to <kosmaths/ksma_trig.h> and gives its names their old shz_dce_ / SHZ_DCE_ spelling.
   New code includes <kosmaths/ksma_trig.h> and uses ksma_ / KSMA_. See ../../README.md. */
#ifndef SHZ_DCE_FORWARD_SHZ_DCE_TRIG_H
#define SHZ_DCE_FORWARD_SHZ_DCE_TRIG_H

#include <kosmaths/ksma_trig.h>

#ifndef SHZ_DCE_OPAQUE_ASIN_ACOS
#define SHZ_DCE_OPAQUE_ASIN_ACOS KSMA_OPAQUE_ASIN_ACOS
#endif
#ifndef shz_dce_acosf
#define shz_dce_acosf ksma_acosf
#endif
#ifndef shz_dce_asinf
#define shz_dce_asinf ksma_asinf
#endif

#endif /* SHZ_DCE_FORWARD_SHZ_DCE_TRIG_H */
