/* KOSMOS Maths tests: ksma_fill.h as the SH-4 runs it

   fill_check.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../../../LICENSE
   Needs: SH4ZAM

   fill_check <fill_kernels.elf>
   The ELF is fill_kernels.c built by sh-elf-gcc; tests/sh4run executes it instruction by
   instruction and stops on a misaligned access, which is what hangs a real console. For every
   start offset 0 to 15 past an 8-byte boundary and every length 0 to 40, and for the values 0,
   1, 0xa5 and 0xff:
   - the bytes from the start to the start + length are the value, and every other byte of the
     buffer, including the guards on both sides, is still the marker;
   - ksma_zero_bytes does the same with 0;
   - KSMA_ZERO_OBJECT clears an 8-byte aligned object, a 12-byte object and a 3-byte object,
     each only at the addresses its type allows.
*/

#include <ksma_fill.h>

#include "fill_jobs.h"
#include "sh4_check.h"

#define GUARD_BYTES 16u
#define BUFFER_BYTES 128u
#define MARKER 0x3cu
#define START_OFFSETS 16u
#define MAX_LENGTH 40u

static const uint32_t values[] = { 0x00u, 0x01u, 0xa5u, 0xffu };
#define VALUE_COUNT (sizeof values / sizeof values[0])

/* One run: a buffer of marker bytes, the job filled in, the SH-4 function called. */
static void run(const char *fn, uint32_t offset, uint32_t bytes, uint32_t value, uint32_t want) {
    const uint32_t total = BUFFER_BYTES + 2u * GUARD_BYTES;
    const uint32_t aj = ram(sizeof(job_fill_t), 4, 0);
    const uint32_t ab = ram(total, 8, 0);
    uint8_t *buf = host(ab, total);
    job_fill_t *job = host(aj, sizeof(job_fill_t));
    int exact = 1;

    for (uint32_t i = 0; i < total; i++)
        buf[i] = MARKER;
    job->dst = ab + GUARD_BYTES + offset;
    job->value = value;
    job->bytes = bytes;
    call(fn, aj);
    for (uint32_t i = 0; i < total; i++) {
        const int inside = i >= GUARD_BYTES + offset && i < GUARD_BYTES + offset + bytes;
        const uint8_t expect = inside ? (uint8_t)want : (uint8_t)MARKER;

        if (buf[i] != expect)
            exact = 0;
    }
    T_CHECK(exact, "%s offset %u bytes %u value %u", fn, offset, bytes, value);
    sh4_alloc_reset(S);
}

static void check_fill(void) {
    for (uint32_t offset = 0u; offset < START_OFFSETS; offset++)
        for (uint32_t bytes = 0u; bytes <= MAX_LENGTH; bytes++)
            for (uint32_t v = 0u; v < VALUE_COUNT; v++) {
                run("_t_fill_bytes", offset, bytes, values[v], values[v]);
                if (values[v] == 0u)
                    run("_t_fill_zero", offset, bytes, 0u, 0u);
            }
}

static void check_objects(void) {
    for (uint32_t offset = 0u; offset < START_OFFSETS; offset += 8u)
        run("_t_fill_object_aligned", offset, FILL_OBJECT_ALIGNED_BYTES, 0u, 0u);
    for (uint32_t offset = 0u; offset < START_OFFSETS; offset += 4u)
        run("_t_fill_object_row", offset, FILL_OBJECT_ROW_BYTES, 0u, 0u);
    for (uint32_t offset = 0u; offset < START_OFFSETS; offset++)
        run("_t_fill_object_small", offset, FILL_OBJECT_SMALL_BYTES, 0u, 0u);
}

int main(int argc, char **argv) {
    const int rc = check_open(argc, argv);

    if (rc)
        return rc;
    check_fill();
    check_objects();
    return t_done("fill_check");
}
