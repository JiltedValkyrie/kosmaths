/* SH4ZAM-DCE tests: shz_dce_sqsend.h as the SH-4 runs it in a release build (NDEBUG)

   sqsendnd_check.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   sqsendnd_check <sqsendnd_kernels.elf>: every check of sqsend_check.c but the debug build's flags-word asserts (NDEBUG has none).
*/

#define SQSEND_CHECK_NDEBUG 1
#include "sqsend_check.c"
