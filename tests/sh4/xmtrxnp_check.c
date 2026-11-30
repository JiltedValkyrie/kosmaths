/* SH4ZAM-DCE tests: shz_dce_xmtrx.h built without its prefetches, as the SH-4 runs it

   xmtrxnp_check.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   xmtrxnp_check <xmtrxnp_kernels.elf>: every check of xmtrx_check.c on the kernels built with SHZ_DCE_XMTRX_PREFETCH 0.
*/

#define XMTRX_CHECK_NAME "xmtrxnp_check"
#include "xmtrx_check.c"
