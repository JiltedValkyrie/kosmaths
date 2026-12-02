/* <sh4zam_dce/shz_dce_exp.h>: forwards to <kosmaths/ksma_exp.h> and gives its names their old shz_dce_ / SHZ_DCE_ spelling.
   New code includes <kosmaths/ksma_exp.h> and uses ksma_ / KSMA_. See ../../README.md. */
#ifndef SHZ_DCE_FORWARD_SHZ_DCE_EXP_H
#define SHZ_DCE_FORWARD_SHZ_DCE_EXP_H

#include <kosmaths/ksma_exp.h>

#ifndef shz_dce_exp2f
#define shz_dce_exp2f ksma_exp2f
#endif
#ifndef shz_dce_exp2f_c
#define shz_dce_exp2f_c ksma_exp2f_c
#endif
#ifndef shz_dce_expf
#define shz_dce_expf ksma_expf
#endif
#ifndef shz_dce_expf_c
#define shz_dce_expf_c ksma_expf_c
#endif

#endif /* SHZ_DCE_FORWARD_SHZ_DCE_EXP_H */
