/* <sh4zam_dce/shz_dce_xform.h>: forwards to <kosmaths/ksma_xform.h> and gives its names their old shz_dce_ / SHZ_DCE_ spelling.
   New code includes <kosmaths/ksma_xform.h> and uses ksma_ / KSMA_. See ../../README.md. */
#ifndef SHZ_DCE_FORWARD_SHZ_DCE_XFORM_H
#define SHZ_DCE_FORWARD_SHZ_DCE_XFORM_H

#include <kosmaths/ksma_xform.h>

#ifndef SHZ_DCE_ASSERT_ALIGNED
#define SHZ_DCE_ASSERT_ALIGNED KSMA_ASSERT_ALIGNED
#endif
#ifndef SHZ_DCE_CLIP_BOTTOM
#define SHZ_DCE_CLIP_BOTTOM KSMA_CLIP_BOTTOM
#endif
#ifndef SHZ_DCE_CLIP_FAR
#define SHZ_DCE_CLIP_FAR KSMA_CLIP_FAR
#endif
#ifndef SHZ_DCE_CLIP_GUARD
#define SHZ_DCE_CLIP_GUARD KSMA_CLIP_GUARD
#endif
#ifndef SHZ_DCE_CLIP_LEFT
#define SHZ_DCE_CLIP_LEFT KSMA_CLIP_LEFT
#endif
#ifndef SHZ_DCE_CLIP_NEAR
#define SHZ_DCE_CLIP_NEAR KSMA_CLIP_NEAR
#endif
#ifndef SHZ_DCE_CLIP_RIGHT
#define SHZ_DCE_CLIP_RIGHT KSMA_CLIP_RIGHT
#endif
#ifndef SHZ_DCE_CLIP_TOP
#define SHZ_DCE_CLIP_TOP KSMA_CLIP_TOP
#endif
#ifndef SHZ_DCE_IS_ALIGNED
#define SHZ_DCE_IS_ALIGNED KSMA_IS_ALIGNED
#endif
#ifndef SHZ_DCE_SH4
#define SHZ_DCE_SH4 KSMA_SH4
#endif
#ifndef SHZ_DCE_XFORM_FULL
#define SHZ_DCE_XFORM_FULL KSMA_XFORM_FULL
#endif
#ifndef SHZ_DCE_XFORM_NONE
#define SHZ_DCE_XFORM_NONE KSMA_XFORM_NONE
#endif
#ifndef SHZ_DCE_XFORM_SIDES
#define SHZ_DCE_XFORM_SIDES KSMA_XFORM_SIDES
#endif
#ifndef shz_dce_clip
#define shz_dce_clip ksma_clip
#endif
#ifndef shz_dce_clip_full
#define shz_dce_clip_full ksma_clip_full
#endif
#ifndef shz_dce_clip_sides
#define shz_dce_clip_sides ksma_clip_sides
#endif
#ifndef shz_dce_clip_t
#define shz_dce_clip_t ksma_clip_t
#endif
#ifndef shz_dce_xform_vertex32
#define shz_dce_xform_vertex32 ksma_xform_vertex32
#endif
#ifndef shz_dce_xform_vertex32_c
#define shz_dce_xform_vertex32_c ksma_xform_vertex32_c
#endif
#ifndef shz_dce_xform_vertex32_full_sh4
#define shz_dce_xform_vertex32_full_sh4 ksma_xform_vertex32_full_sh4
#endif
#ifndef shz_dce_xform_vertex32_none_sh4
#define shz_dce_xform_vertex32_none_sh4 ksma_xform_vertex32_none_sh4
#endif
#ifndef shz_dce_xform_vertex32_sides_sh4
#define shz_dce_xform_vertex32_sides_sh4 ksma_xform_vertex32_sides_sh4
#endif

#endif /* SHZ_DCE_FORWARD_SHZ_DCE_XFORM_H */
