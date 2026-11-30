/* SH4ZAM-DCE tests: stand-in for KallistiOS's <dc/sq.h>, for the interpreter checks only

   tests/sh4/dc/sq.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../../LICENSE
   Needs: SH4ZAM

   sq_flush as KallistiOS has it (kernel/arch/dreamcast/include/dc/sq.h:112: one PREF of the address, a memory clobber).
   See tests/sh4/dc/pvr.h.
*/

#ifndef SHZ_DCE_TEST_STUB_DC_SQ_H
#define SHZ_DCE_TEST_STUB_DC_SQ_H

static inline void sq_flush(void *src) {
    __asm__ __volatile__("pref @%0\n" : : "r" (src) : "memory");
}

#endif
