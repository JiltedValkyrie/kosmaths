/* <sh4zam_dce/shz_dce_sqrt.h>: forwards to <kosmaths/ksma_sqrt.h> and gives its names their old shz_dce_ / SHZ_DCE_ spelling.
   New code includes <kosmaths/ksma_sqrt.h> and uses ksma_ / KSMA_. See ../../README.md. */
#ifndef SHZ_DCE_FORWARD_SHZ_DCE_SQRT_H
#define SHZ_DCE_FORWARD_SHZ_DCE_SQRT_H

#include <kosmaths/ksma_sqrt.h>

#ifndef SHZ_DCE_REWORK_ROOTS
#define SHZ_DCE_REWORK_ROOTS KSMA_REWORK_ROOTS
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
#ifndef shz_dce_vec4_normalize_safe
#define shz_dce_vec4_normalize_safe ksma_vec4_normalize_safe
#endif

#endif /* SHZ_DCE_FORWARD_SHZ_DCE_SQRT_H */
