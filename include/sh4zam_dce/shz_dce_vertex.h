/* <sh4zam_dce/shz_dce_vertex.h>: forwards to <kosmaths/ksma_vertex.h> and gives its names their old shz_dce_ / SHZ_DCE_ spelling.
   New code includes <kosmaths/ksma_vertex.h> and uses ksma_ / KSMA_. See ../../README.md. */
#ifndef SHZ_DCE_FORWARD_SHZ_DCE_VERTEX_H
#define SHZ_DCE_FORWARD_SHZ_DCE_VERTEX_H

#include <kosmaths/ksma_vertex.h>

#ifndef SHZ_DCE_ASSERT_ALIGNED
#define SHZ_DCE_ASSERT_ALIGNED KSMA_ASSERT_ALIGNED
#endif
#ifndef SHZ_DCE_IS_ALIGNED
#define SHZ_DCE_IS_ALIGNED KSMA_IS_ALIGNED
#endif
#ifndef SHZ_DCE_SH4
#define SHZ_DCE_SH4 KSMA_SH4
#endif
#ifndef SHZ_DCE_VERTEX_CLOBBERS
#define SHZ_DCE_VERTEX_CLOBBERS KSMA_VERTEX_CLOBBERS
#endif
#ifndef shz_dce_vertex20
#define shz_dce_vertex20 ksma_vertex20
#endif
#ifndef shz_dce_vertex20_grid
#define shz_dce_vertex20_grid ksma_vertex20_grid
#endif
#ifndef shz_dce_vertex20_grid_size_ok
#define shz_dce_vertex20_grid_size_ok ksma_vertex20_grid_size_ok
#endif
#ifndef shz_dce_vertex20_grid_t
#define shz_dce_vertex20_grid_t ksma_vertex20_grid_t
#endif
#ifndef shz_dce_vertex20_one_c
#define shz_dce_vertex20_one_c ksma_vertex20_one_c
#endif
#ifndef shz_dce_vertex20_pairs_movca_sh4
#define shz_dce_vertex20_pairs_movca_sh4 ksma_vertex20_pairs_movca_sh4
#endif
#ifndef shz_dce_vertex20_pairs_plain_sh4
#define shz_dce_vertex20_pairs_plain_sh4 ksma_vertex20_pairs_plain_sh4
#endif
#ifndef shz_dce_vertex20_size_ok
#define shz_dce_vertex20_size_ok ksma_vertex20_size_ok
#endif
#ifndef shz_dce_vertex20_t
#define shz_dce_vertex20_t ksma_vertex20_t
#endif
#ifndef shz_dce_vertex20_unpack
#define shz_dce_vertex20_unpack ksma_vertex20_unpack
#endif
#ifndef shz_dce_vertex20_unpack_c
#define shz_dce_vertex20_unpack_c ksma_vertex20_unpack_c
#endif
#ifndef shz_dce_vertex20_unpack_sh4
#define shz_dce_vertex20_unpack_sh4 ksma_vertex20_unpack_sh4
#endif
#ifndef shz_dce_vertex32
#define shz_dce_vertex32 ksma_vertex32
#endif
#ifndef shz_dce_vertex32_size_ok
#define shz_dce_vertex32_size_ok ksma_vertex32_size_ok
#endif
#ifndef shz_dce_vertex32_t
#define shz_dce_vertex32_t ksma_vertex32_t
#endif
#ifndef shz_dce_vertex_fmaf
#define shz_dce_vertex_fmaf ksma_vertex_fmaf
#endif
#ifndef shz_dce_vertex_fmaf_sw
#define shz_dce_vertex_fmaf_sw ksma_vertex_fmaf_sw
#endif

#endif /* SHZ_DCE_FORWARD_SHZ_DCE_VERTEX_H */
