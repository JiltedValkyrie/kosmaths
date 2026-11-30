/* SH4ZAM-DCE tests: shz_dce_xmtrx.h built without its prefetches, the SH-4 side

   xmtrxnp_kernels.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   The same kernels as xmtrx_kernels.c with SHZ_DCE_XMTRX_PREFETCH 0: the loops are other instruction sequences, so they are
   run and checked on their own (xmtrxnp_check.c).
*/

#define SHZ_DCE_XMTRX_PREFETCH 0
#include "xmtrx_kernels.c"
