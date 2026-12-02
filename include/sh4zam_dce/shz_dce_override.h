/* <sh4zam_dce/shz_dce_override.h>: forwards to <kosmaths/ksma_override.h> and gives its names their old shz_dce_ / SHZ_DCE_ spelling.
   New code includes <kosmaths/ksma_override.h> and uses ksma_ / KSMA_. See ../../README.md. */
#ifndef SHZ_DCE_FORWARD_SHZ_DCE_OVERRIDE_H
#define SHZ_DCE_FORWARD_SHZ_DCE_OVERRIDE_H

#include <kosmaths/ksma_override.h>

#ifndef SHZ_DCE_OVERRIDE_ALL
#define SHZ_DCE_OVERRIDE_ALL KSMA_OVERRIDE_ALL
#endif
#ifndef SHZ_DCE_OVERRIDE_APPROX
#define SHZ_DCE_OVERRIDE_APPROX KSMA_OVERRIDE_APPROX
#endif
#ifndef SHZ_DCE_USE_ASIN_ACOS
#define SHZ_DCE_USE_ASIN_ACOS KSMA_USE_ASIN_ACOS
#endif
#ifndef SHZ_DCE_USE_ATAN2
#define SHZ_DCE_USE_ATAN2 KSMA_USE_ATAN2
#endif
#ifndef SHZ_DCE_USE_DISTANCE
#define SHZ_DCE_USE_DISTANCE KSMA_USE_DISTANCE
#endif
#ifndef SHZ_DCE_USE_EXP
#define SHZ_DCE_USE_EXP KSMA_USE_EXP
#endif
#ifndef SHZ_DCE_USE_FIPR
#define SHZ_DCE_USE_FIPR KSMA_USE_FIPR
#endif
#ifndef SHZ_DCE_USE_INV_SQRT
#define SHZ_DCE_USE_INV_SQRT KSMA_USE_INV_SQRT
#endif
#ifndef SHZ_DCE_USE_MAGNITUDE
#define SHZ_DCE_USE_MAGNITUDE KSMA_USE_MAGNITUDE
#endif
#ifndef SHZ_DCE_USE_NORMALIZE
#define SHZ_DCE_USE_NORMALIZE KSMA_USE_NORMALIZE
#endif
#ifndef SHZ_DCE_USE_SQRT
#define SHZ_DCE_USE_SQRT KSMA_USE_SQRT
#endif
#ifndef shz_dce_acosf
#define shz_dce_acosf ksma_acosf
#endif
#ifndef shz_dce_asinf
#define shz_dce_asinf ksma_asinf
#endif
#ifndef shz_dce_atan2f
#define shz_dce_atan2f ksma_atan2f
#endif
#ifndef shz_dce_exp2f
#define shz_dce_exp2f ksma_exp2f
#endif
#ifndef shz_dce_expf
#define shz_dce_expf ksma_expf
#endif
#ifndef shz_dce_hypotf
#define shz_dce_hypotf ksma_hypotf
#endif
#ifndef shz_dce_inv_sqrtf
#define shz_dce_inv_sqrtf ksma_inv_sqrtf
#endif
#ifndef shz_dce_sqrtf
#define shz_dce_sqrtf ksma_sqrtf
#endif
#ifndef shz_dce_vec2_distance
#define shz_dce_vec2_distance ksma_vec2_distance
#endif
#ifndef shz_dce_vec2_magnitude
#define shz_dce_vec2_magnitude ksma_vec2_magnitude
#endif
#ifndef shz_dce_vec2_magnitude_inv
#define shz_dce_vec2_magnitude_inv ksma_vec2_magnitude_inv
#endif
#ifndef shz_dce_vec2_normalize_safe
#define shz_dce_vec2_normalize_safe ksma_vec2_normalize_safe
#endif
#ifndef shz_dce_vec3_distance
#define shz_dce_vec3_distance ksma_vec3_distance
#endif
#ifndef shz_dce_vec3_magnitude
#define shz_dce_vec3_magnitude ksma_vec3_magnitude
#endif
#ifndef shz_dce_vec3_magnitude_fipr
#define shz_dce_vec3_magnitude_fipr ksma_vec3_magnitude_fipr
#endif
#ifndef shz_dce_vec3_magnitude_inv
#define shz_dce_vec3_magnitude_inv ksma_vec3_magnitude_inv
#endif
#ifndef shz_dce_vec3_normalize_safe
#define shz_dce_vec3_normalize_safe ksma_vec3_normalize_safe
#endif
#ifndef shz_dce_vec4_distance
#define shz_dce_vec4_distance ksma_vec4_distance
#endif
#ifndef shz_dce_vec4_magnitude
#define shz_dce_vec4_magnitude ksma_vec4_magnitude
#endif
#ifndef shz_dce_vec4_magnitude_inv
#define shz_dce_vec4_magnitude_inv ksma_vec4_magnitude_inv
#endif
#ifndef shz_dce_vec4_normalize
#define shz_dce_vec4_normalize ksma_vec4_normalize
#endif
#ifndef shz_dce_vec4_normalize_safe
#define shz_dce_vec4_normalize_safe ksma_vec4_normalize_safe
#endif

#endif /* SHZ_DCE_FORWARD_SHZ_DCE_OVERRIDE_H */
