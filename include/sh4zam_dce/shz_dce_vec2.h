/* <sh4zam_dce/shz_dce_vec2.h>: forwards to <kosmaths/ksma_vec2.h> and gives its names their old shz_dce_ / SHZ_DCE_ spelling.
   New code includes <kosmaths/ksma_vec2.h> and uses ksma_ / KSMA_. See ../../README.md. */
#ifndef SHZ_DCE_FORWARD_SHZ_DCE_VEC2_H
#define SHZ_DCE_FORWARD_SHZ_DCE_VEC2_H

#include <kosmaths/ksma_vec2.h>

#ifndef shz_dce_vec2_perp
#define shz_dce_vec2_perp ksma_vec2_perp
#endif
#ifndef shz_dce_vec2_perp_c
#define shz_dce_vec2_perp_c ksma_vec2_perp_c
#endif
#ifndef shz_dce_vec2_perp_cw
#define shz_dce_vec2_perp_cw ksma_vec2_perp_cw
#endif
#ifndef shz_dce_vec2_perp_cw_c
#define shz_dce_vec2_perp_cw_c ksma_vec2_perp_cw_c
#endif

#endif /* SHZ_DCE_FORWARD_SHZ_DCE_VEC2_H */
