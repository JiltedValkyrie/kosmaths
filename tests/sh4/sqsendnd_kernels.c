/* SH4ZAM-DCE tests: shz_dce_sqsend.h, the SH-4 side, built as a release build is (NDEBUG)

   sqsendnd_kernels.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   sqsend_kernels.c with NDEBUG, as KallistiOS's KOS_CFLAGS build it. The aliasing case (t_alias_*) needs it: with the asserts
   on, GCC can keep a fill that NDEBUG lets it delete, and the -O3 NDEBUG build is the one where an under-counted asm fails to
   assemble ("pcrel too far"). Run by sqsendnd_check.c.
*/

#define NDEBUG 1
#include "sqsend_kernels.c"
