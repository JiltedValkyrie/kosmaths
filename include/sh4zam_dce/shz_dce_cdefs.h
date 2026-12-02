/* <sh4zam_dce/shz_dce_cdefs.h>: forwards to <kosmaths/ksma_cdefs.h> and gives its names their old shz_dce_ / SHZ_DCE_ spelling.
   New code includes <kosmaths/ksma_cdefs.h> and uses ksma_ / KSMA_. See ../../README.md. */
#ifndef SHZ_DCE_FORWARD_SHZ_DCE_CDEFS_H
#define SHZ_DCE_FORWARD_SHZ_DCE_CDEFS_H

#include <kosmaths/ksma_cdefs.h>

#ifndef SHZ_DCE_ASSERT_ALIGNED
#define SHZ_DCE_ASSERT_ALIGNED KSMA_ASSERT_ALIGNED
#endif
#ifndef SHZ_DCE_IS_ALIGNED
#define SHZ_DCE_IS_ALIGNED KSMA_IS_ALIGNED
#endif
#ifndef SHZ_DCE_OPAQUE
#define SHZ_DCE_OPAQUE KSMA_OPAQUE
#endif
#ifndef SHZ_DCE_OPAQUE_SQRT
#define SHZ_DCE_OPAQUE_SQRT KSMA_OPAQUE_SQRT
#endif
#ifndef SHZ_DCE_REWORK_FIPR
#define SHZ_DCE_REWORK_FIPR KSMA_REWORK_FIPR
#endif
#ifndef SHZ_DCE_REWORK_ROOTS
#define SHZ_DCE_REWORK_ROOTS KSMA_REWORK_ROOTS
#endif
#ifndef SHZ_DCE_SH4
#define SHZ_DCE_SH4 KSMA_SH4
#endif
#ifndef SHZ_DCE_VERSION_MAJOR
#define SHZ_DCE_VERSION_MAJOR KSMA_VERSION_MAJOR
#endif
#ifndef SHZ_DCE_VERSION_MINOR
#define SHZ_DCE_VERSION_MINOR KSMA_VERSION_MINOR
#endif
#ifndef SHZ_DCE_VERSION_PATCH
#define SHZ_DCE_VERSION_PATCH KSMA_VERSION_PATCH
#endif
#ifndef shz_dce_opaquef
#define shz_dce_opaquef ksma_opaquef
#endif

#endif /* SHZ_DCE_FORWARD_SHZ_DCE_CDEFS_H */
