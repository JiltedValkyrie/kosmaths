/* <sh4zam_dce/shz_dce_gather.h>: forwards to <kosmaths/ksma_gather.h> and gives its names their old shz_dce_ / SHZ_DCE_ spelling.
   New code includes <kosmaths/ksma_gather.h> and uses ksma_ / KSMA_. See ../../README.md. */
#ifndef SHZ_DCE_FORWARD_SHZ_DCE_GATHER_H
#define SHZ_DCE_FORWARD_SHZ_DCE_GATHER_H

#include <kosmaths/ksma_gather.h>

#ifndef SHZ_DCE_ASSERT_ALIGNED
#define SHZ_DCE_ASSERT_ALIGNED KSMA_ASSERT_ALIGNED
#endif
#ifndef SHZ_DCE_GATHER_BLOCK
#define SHZ_DCE_GATHER_BLOCK KSMA_GATHER_BLOCK
#endif
#ifndef SHZ_DCE_GATHER_INDEX_LIMIT
#define SHZ_DCE_GATHER_INDEX_LIMIT KSMA_GATHER_INDEX_LIMIT
#endif
#ifndef SHZ_DCE_GATHER_PREF
#define SHZ_DCE_GATHER_PREF KSMA_GATHER_PREF
#endif
#ifndef shz_dce_copy3_gather
#define shz_dce_copy3_gather ksma_copy3_gather
#endif
#ifndef shz_dce_gather_move32
#define shz_dce_gather_move32 ksma_gather_move32
#endif
#ifndef shz_dce_gather_unpack3_core
#define shz_dce_gather_unpack3_core ksma_gather_unpack3_core
#endif
#ifndef shz_dce_prefetch_copy3_gather
#define shz_dce_prefetch_copy3_gather ksma_prefetch_copy3_gather
#endif
#ifndef shz_dce_prefetch_gather
#define shz_dce_prefetch_gather ksma_prefetch_gather
#endif
#ifndef shz_dce_unpack3_gather
#define shz_dce_unpack3_gather ksma_unpack3_gather
#endif

#endif /* SHZ_DCE_FORWARD_SHZ_DCE_GATHER_H */
