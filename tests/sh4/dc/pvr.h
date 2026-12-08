/* KOSMOS Maths tests: stand-in for KallistiOS's <dc/pvr.h>, for the interpreter checks only

   tests/sh4/dc/pvr.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../../LICENSE
   Needs: SH4ZAM

   The few names ksma_sqsend.h takes from KallistiOS, with KallistiOS's values (kernel/arch/dreamcast/include/dc/pvr.h:
   pvr_vertex_t 419-437, PVR_CMD_VERTEX / _EOL 582-583, pvr_dr_addr 1003; dc/pvr/pvr_header.h: pvr_poly_hdr_t 312-365, as
   eight plain words: its unions of bit fields are not needed here), written here so that tests/sh4/sqsend_kernels.c
   builds with no KallistiOS on the include path. Nothing of KallistiOS is copied. A real build uses KallistiOS's header;
   the console test programs compile the same senders against it.
*/

#ifndef KSMA_TEST_STUB_DC_PVR_H
#define KSMA_TEST_STUB_DC_PVR_H

#include <stdint.h>

#define PVR_CMD_VERTEX     0xe0000000
#define PVR_CMD_VERTEX_EOL 0xf0000000

typedef struct pvr_vertex {
    uint32_t flags;
    float    x, y, z;
    float    u, v;
    uint32_t argb;
    uint32_t oargb;
} __attribute__((aligned(32))) pvr_vertex_t;

typedef struct pvr_poly_hdr {
    uint32_t cmd, mode1, mode2, mode3;
    uint32_t d1, d2, d3, d4;
} __attribute__((aligned(32))) pvr_poly_hdr_t;

extern uint32_t pvr_dr_addr;

#endif
