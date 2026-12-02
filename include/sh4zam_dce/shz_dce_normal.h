/* <sh4zam_dce/shz_dce_normal.h>: forwards to <kosmaths/ksma_normal.h> and gives its names their old shz_dce_ / SHZ_DCE_ spelling.
   New code includes <kosmaths/ksma_normal.h> and uses ksma_ / KSMA_. See ../../README.md. */
#ifndef SHZ_DCE_FORWARD_SHZ_DCE_NORMAL_H
#define SHZ_DCE_FORWARD_SHZ_DCE_NORMAL_H

#include <kosmaths/ksma_normal.h>

#ifndef SHZ_DCE_NORMAL_MAX
#define SHZ_DCE_NORMAL_MAX KSMA_NORMAL_MAX
#endif
#ifndef shz_dce_normal_byte
#define shz_dce_normal_byte ksma_normal_byte
#endif
#ifndef shz_dce_normal_dot_folded
#define shz_dce_normal_dot_folded ksma_normal_dot_folded
#endif
#ifndef shz_dce_normal_fold
#define shz_dce_normal_fold ksma_normal_fold
#endif
#ifndef shz_dce_normal_ix
#define shz_dce_normal_ix ksma_normal_ix
#endif
#ifndef shz_dce_normal_iy
#define shz_dce_normal_iy ksma_normal_iy
#endif
#ifndef shz_dce_normal_iz
#define shz_dce_normal_iz ksma_normal_iz
#endif
#ifndef shz_dce_normal_lights4
#define shz_dce_normal_lights4 ksma_normal_lights4
#endif
#ifndef shz_dce_normal_lights4_make
#define shz_dce_normal_lights4_make ksma_normal_lights4_make
#endif
#ifndef shz_dce_normal_lights4_t
#define shz_dce_normal_lights4_t ksma_normal_lights4_t
#endif
#ifndef shz_dce_normal_lit1
#define shz_dce_normal_lit1 ksma_normal_lit1
#endif
#ifndef shz_dce_normal_lit1_c
#define shz_dce_normal_lit1_c ksma_normal_lit1_c
#endif
#ifndef shz_dce_normal_lit4
#define shz_dce_normal_lit4 ksma_normal_lit4
#endif
#ifndef shz_dce_normal_lit4_c
#define shz_dce_normal_lit4_c ksma_normal_lit4_c
#endif
#ifndef shz_dce_normal_oct_decode
#define shz_dce_normal_oct_decode ksma_normal_oct_decode
#endif
#ifndef shz_dce_normal_oct_encode
#define shz_dce_normal_oct_encode ksma_normal_oct_encode
#endif
#ifndef shz_dce_normal_pack
#define shz_dce_normal_pack ksma_normal_pack
#endif
#ifndef shz_dce_normal_t
#define shz_dce_normal_t ksma_normal_t
#endif
#ifndef shz_dce_normal_unpack
#define shz_dce_normal_unpack ksma_normal_unpack
#endif
#ifndef shz_dce_vertex20_unpack
#define shz_dce_vertex20_unpack ksma_vertex20_unpack
#endif

#endif /* SHZ_DCE_FORWARD_SHZ_DCE_NORMAL_H */
