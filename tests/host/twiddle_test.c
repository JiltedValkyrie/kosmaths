/* KOSMOS Maths tests: ksma_twiddle.h on the host

   twiddle_test.c
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM (through ksma_cdefs.h)

   Built and run by tests/run_checks.py (host), as every host test.

   What is checked, for w x h in 256 x 128, 256 x 64, 128 x 256, 16 x 16, 256 x 8, each with
   random texels, all-zero texels and all-15 texels:
   - ksma_twiddle_4bpp writes the same bytes as a copy of KallistiOS's PVR_TXRLOAD_4BPP loop
     (kernel/arch/dreamcast/hardware/pvr/pvr_texture.c, pvr_txr_load_ex, not inverted) run
     into a RAM array instead of video memory;
   - nothing is written past the w h / 2 bytes of the texture;
   - every output word is written (a destination filled with a marker first holds none of it
     afterwards, unless the texels put that value there in both).
*/

#include <stdlib.h>

#include <ksma_twiddle.h>

#include "ksma_test.h"

#define GUARD_BYTES 64u
#define MARKER 0x5au
#define MAX_BYTES (256u * 256u / 2u)

/* KallistiOS's bit spreading and loop, copied as they are (names prefixed so they do not
   clash), writing into `dst` in RAM. */
#define KOS_TWIDTAB(x) ( (x&1)|((x&2)<<1)|((x&4)<<2)|((x&8)<<3)|((x&16)<<4)| \
                         ((x&32)<<5)|((x&64)<<6)|((x&128)<<7)|((x&256)<<8)|((x&512)<<9) )
#define KOS_TWIDOUT(x, y) ( KOS_TWIDTAB((y)) | (KOS_TWIDTAB((x)) << 1) )
#define KOS_MIN(a, b) ( (a)<(b)? (a):(b) )

static void kos_txr_load_4bpp(const void *src, void *dst, uint32_t w, uint32_t h) {
    uint32_t x, y, yout, min, mask;
    const uint32_t invert = 0;

    min = KOS_MIN(w, h);
    mask = min - 1;

    uint8_t * pixels;
    uint16_t * vtex;
    pixels = (uint8_t *) src;
    vtex = (uint16_t *)dst;

    for(y = 0; y < h; y += 2) {
        if(!invert)
            yout = y;
        else
            yout = ((h - 1) - y);

        for(x = 0; x < w; x += 2) {
            vtex[KOS_TWIDOUT((x & mask) / 2, (yout & mask) / 2) +
                 (x / min + yout / min)*min * min / 4] =
                     (pixels[(x + y * w) >> 1] & 15) |
                     ((pixels[(x + (y + 1) * w) >> 1] & 15) << 4) |
                     ((pixels[(x + y * w) >> 1] >> 4) << 8) |
                     ((pixels[(x + (y + 1) * w) >> 1] >> 4) << 12);
        }
    }
}

enum {
    FILL_RANDOM = 0,
    FILL_ZERO = 1,
    FILL_FULL = 2,
    FILL_KINDS = 3
};

static void fill_source(uint8_t *src, uint32_t bytes, int kind) {
    for (uint32_t i = 0; i < bytes; i++) {
        if (kind == FILL_ZERO)
            src[i] = 0u;
        else if (kind == FILL_FULL)
            src[i] = 0xffu;
        else
            src[i] = (uint8_t)(t_rand() >> 24);
    }
}

static void check_size(uint32_t w, uint32_t h) {
    static uint8_t src[MAX_BYTES];
    static uint8_t want[MAX_BYTES + GUARD_BYTES] __attribute__((aligned(32)));
    static uint8_t got[MAX_BYTES + GUARD_BYTES] __attribute__((aligned(32)));
    const uint32_t bytes = w * h / 2u;

    for (int kind = 0; kind < FILL_KINDS; kind++) {
        fill_source(src, bytes, kind);
        memset(want, MARKER, sizeof want);
        memset(got, MARKER, sizeof got);
        kos_txr_load_4bpp(src, want, w, h);
        ksma_twiddle_4bpp(got, src, w, h);
        T_CHECK(!memcmp(want, got, bytes), "%u x %u fill %d: bytes differ from KallistiOS's",
                (unsigned)w, (unsigned)h, kind);
        uint32_t past = 0u;
        for (uint32_t i = bytes; i < bytes + GUARD_BYTES; i++)
            past |= (uint32_t)(got[i] != MARKER);
        T_CHECK(!past, "%u x %u fill %d: written past the texture", (unsigned)w, (unsigned)h,
                kind);
        if (kind == FILL_ZERO) {
            uint32_t unwritten = 0u;
            for (uint32_t i = 0; i < bytes; i++)
                unwritten |= (uint32_t)(got[i] != 0u);
            T_CHECK(!unwritten, "%u x %u: a byte of the texture was not written", (unsigned)w,
                    (unsigned)h);
        }
    }
}

int main(void) {
    static const uint32_t sizes[][2] = {
        { 256u, 128u },
        { 256u, 64u },
        { 128u, 256u },
        { 16u, 16u },
        { 256u, 8u },
    };
    const size_t count = sizeof(sizes) / sizeof(sizes[0]);

    for (size_t i = 0; i < count; i++)
        check_size(sizes[i][0], sizes[i][1]);
    return t_done("twiddle_test");
}
