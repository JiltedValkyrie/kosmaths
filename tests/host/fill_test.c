/* KOSMOS Maths tests: ksma_fill.h on the host

   fill_test.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM (through ksma_cdefs.h)

   Built and run by tests/run_checks.py (host), as every host test.

   What is checked, in a buffer that starts as a marker everywhere, for every start offset 0
   to 15 and every length 0 to 40, and for lengths up to 4096 at odd offsets, with the values
   0, 1, 0xa5 and 0xff:
   - ksma_fill_bytes sets exactly the bytes from the start to the start + length, to the value;
   - every byte before and after is still the marker (nothing is written outside the run);
   - ksma_zero_bytes is the fill of 0;
   - KSMA_ZERO_OBJECT clears an 8-byte aligned object, a 12-byte object and a 3-byte object
     exactly, at every start offset its type allows.
*/

#include <ksma_fill.h>

#include "ksma_test.h"

#define BUFFER_BYTES 8192u
#define GUARD_BYTES 16u
#define MARKER 0x3cu
#define SMALL_LENGTHS 41u
#define START_OFFSETS 16u

static uint8_t buffer[BUFFER_BYTES + 2u * GUARD_BYTES] __attribute__((aligned(8)));

static const uint8_t values[] = { 0x00u, 0x01u, 0xa5u, 0xffu };
#define VALUE_COUNT (sizeof values / sizeof values[0])

static void reset(void) {
    for (uint32_t i = 0u; i < sizeof buffer; i++)
        buffer[i] = MARKER;
}

/* 1 when the run holds `value` and everything else still holds the marker. */
static int run_is_exact(uint32_t start, uint32_t length, uint8_t value) {
    for (uint32_t i = 0u; i < sizeof buffer; i++) {
        const int inside = i >= start && i < start + length;
        const uint8_t want = inside ? value : (uint8_t)MARKER;

        if (buffer[i] != want)
            return 0;
    }
    return 1;
}

static void check_run(uint32_t offset, uint32_t length, uint8_t value, int use_zero) {
    const uint32_t start = GUARD_BYTES + offset;

    reset();
    if (use_zero)
        ksma_zero_bytes(buffer + start, length);
    else
        ksma_fill_bytes(buffer + start, value, length);
    T_CHECK(run_is_exact(start, length, value),
            "offset %u length %u value %u zero %d", offset, length, (unsigned)value, use_zero);
}

static void check_small(void) {
    for (uint32_t offset = 0u; offset < START_OFFSETS; offset++)
        for (uint32_t length = 0u; length < SMALL_LENGTHS; length++)
            for (uint32_t v = 0u; v < VALUE_COUNT; v++)
                check_run(offset, length, values[v], 0);
}

static void check_large(void) {
    static const uint32_t lengths[] = { 63u, 64u, 65u, 255u, 256u, 1000u, 4095u, 4096u };

    for (uint32_t offset = 1u; offset < START_OFFSETS; offset += 2u)
        for (uint32_t i = 0u; i < sizeof lengths / sizeof lengths[0]; i++)
            for (uint32_t v = 0u; v < VALUE_COUNT; v++)
                check_run(offset, lengths[i], values[v], 0);
}

static void check_zero(void) {
    for (uint32_t offset = 0u; offset < START_OFFSETS; offset++)
        for (uint32_t length = 0u; length < SMALL_LENGTHS; length++)
            check_run(offset, length, 0u, 1);
}

typedef struct aligned_object {
    uint32_t a[4];
} __attribute__((aligned(8))) aligned_object_t;

typedef struct row12 {
    uint32_t a[3];
} row12_t;

typedef struct row3 {
    uint8_t a[3];
} row3_t;

/* Clear one object with KSMA_ZERO_OBJECT at `offset` and check it and its guards. */
#define CHECK_OBJECT(type, offset)                                              do {                                                                            const uint32_t start = GUARD_BYTES + (offset);                              type *object = (type *)(buffer + start);                                    reset();                                                                    KSMA_ZERO_OBJECT(object);                                                   T_CHECK(run_is_exact(start, sizeof(type), 0u), #type " offset %u", (unsigned)(offset));     } while (0)

static void check_objects(void) {
    for (uint32_t offset = 0u; offset < START_OFFSETS; offset += 8u)
        CHECK_OBJECT(aligned_object_t, offset);
    for (uint32_t offset = 0u; offset < START_OFFSETS; offset += 4u)
        CHECK_OBJECT(row12_t, offset);
    for (uint32_t offset = 0u; offset < START_OFFSETS; offset++)
        CHECK_OBJECT(row3_t, offset);
}

int main(void) {
    check_objects();
    check_small();
    check_large();
    check_zero();
    return t_done("fill_test");
}
