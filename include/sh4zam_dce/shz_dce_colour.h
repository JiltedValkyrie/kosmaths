/* <sh4zam_dce/shz_dce_colour.h>: forwards to <kosmaths/ksma_colour.h> and gives its names their old shz_dce_ / SHZ_DCE_ spelling.
   New code includes <kosmaths/ksma_colour.h> and uses ksma_ / KSMA_. See ../../README.md. */
#ifndef SHZ_DCE_FORWARD_SHZ_DCE_COLOUR_H
#define SHZ_DCE_FORWARD_SHZ_DCE_COLOUR_H

#include <kosmaths/ksma_colour.h>

#ifndef SHZ_DCE_ASSERT_ALIGNED
#define SHZ_DCE_ASSERT_ALIGNED KSMA_ASSERT_ALIGNED
#endif
#ifndef SHZ_DCE_IS_ALIGNED
#define SHZ_DCE_IS_ALIGNED KSMA_IS_ALIGNED
#endif
#ifndef shz_dce_colour_eval_one
#define shz_dce_colour_eval_one ksma_colour_eval_one
#endif
#ifndef shz_dce_colour_ground
#define shz_dce_colour_ground ksma_colour_ground
#endif
#ifndef shz_dce_colour_ground_c
#define shz_dce_colour_ground_c ksma_colour_ground_c
#endif
#ifndef shz_dce_colour_models
#define shz_dce_colour_models ksma_colour_models
#endif
#ifndef shz_dce_colour_models_c
#define shz_dce_colour_models_c ksma_colour_models_c
#endif
#ifndef shz_dce_colour_pal
#define shz_dce_colour_pal ksma_colour_pal
#endif
#ifndef shz_dce_colour_pal_build
#define shz_dce_colour_pal_build ksma_colour_pal_build
#endif
#ifndef shz_dce_colour_pal_t
#define shz_dce_colour_pal_t ksma_colour_pal_t
#endif
#ifndef shz_dce_colour_rgb_add
#define shz_dce_colour_rgb_add ksma_colour_rgb_add
#endif

#endif /* SHZ_DCE_FORWARD_SHZ_DCE_COLOUR_H */
