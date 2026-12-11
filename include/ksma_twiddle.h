/* KOSMOS Maths: a 4-bit texture twiddled in main RAM

   ksma_twiddle.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM
*/

/** \file    ksma_twiddle.h
    \brief   A 4-bit paletted texture put into the PVR's twiddled order in main RAM, byte for
             byte what KallistiOS's pvr_txr_load_ex(src, dst, w, h, PVR_TXRLOAD_4BPP) writes to
             video memory.

    A paletted texture must be twiddled before the PVR can draw it. KallistiOS does that while
    it writes video memory, one 16-bit store at a time, so the copy runs on the CPU. This
    routine writes the same bytes into a RAM buffer instead; the finished buffer then goes to
    video memory in one transfer (a store-queue copy or a PVR DMA, which runs without the CPU).

    The layout, as KallistiOS has it. The source is linear: rows of w texels, two texels a byte,
    the even x in the low nibble. The output is a run of 16-bit words, one for each 2 x 2 block
    of texels: bits 0..3 texel (x, y), 4..7 (x, y + 1), 8..11 (x + 1, y), 12..15 (x + 1, y + 1).
    A rectangle is a row (w > h) or a column (h > w) of twiddled squares of its shorter side;
    inside a square the block's y goes on the even bits of the word index and its x on the odd
    bits.

    Inputs: w and h powers of two, each from 2 to 2048 (KallistiOS's bit spreading covers
    10 bits of a block coordinate). src holds w h / 2 bytes; dst receives w h / 2 bytes, every
    one of them written, so it needs no clearing first. src and dst must not overlap. There is
    no flipped form (KallistiOS's PVR_TXRLOAD_INVERT_Y).

    Alignment: src any address (byte loads); dst on a multiple of 2 (16-bit stores). A buffer
    that goes on to a PVR DMA wants dst on a multiple of 32 and w h / 2 a multiple of 32.

    Error bound: exact (integer work only: shifts, masks, byte loads, 16-bit stores).
    Bit-identical to KallistiOS's PVR_TXRLOAD_4BPP loop: YES, byte for byte on a little-endian
    machine (tests: test/test_ksma_twiddle.c, which runs a copy of that loop into RAM).

    Cost: the divides by the shorter side and the per-texel bit spreading of the KallistiOS loop
    become shifts, and the row's spread y is worked out once a row pair. No console figure.

    The effect: nothing on screen. The same texture, twiddled before the copy, so the copy to
    video memory can run in the background.
    Use it for: a 4-bit font or glyph atlas built at load time, then sent by PVR DMA.
*/

#ifndef KSMA_TWIDDLE_H
#define KSMA_TWIDDLE_H

#include "ksma_cdefs.h"

#ifdef __cplusplus
extern "C" {
#endif

/** \brief The low 16 bits of `v` moved to the even bit positions (bit i to bit 2 i). Exact. */
SHZ_FORCE_INLINE uint32_t ksma_twiddle_spread(uint32_t v) SHZ_NOEXCEPT {
    v &= 0x0000ffffu;
    v = (v | (v << 8)) & 0x00ff00ffu;
    v = (v | (v << 4)) & 0x0f0f0f0fu;
    v = (v | (v << 2)) & 0x33333333u;
    v = (v | (v << 1)) & 0x55555555u;
    return v;
}

/** \brief log2 of a power of two. */
SHZ_FORCE_INLINE uint32_t ksma_twiddle_log2(uint32_t pow2) SHZ_NOEXCEPT {
    uint32_t shift = 0u;

    while ((1u << shift) < pow2)
        shift++;
    return shift;
}

/** \brief One 16-bit output word: the 2 x 2 block whose top-left texel is the low nibble
    (even x) or the high nibble (odd x) pair of `top` and `bottom`, two source bytes on
    consecutive rows at the same column. */
SHZ_FORCE_INLINE uint16_t ksma_twiddle_block4(uint8_t top, uint8_t bottom) SHZ_NOEXCEPT {
    const uint32_t left = (uint32_t)(top & 15u) | ((uint32_t)(bottom & 15u) << 4);
    const uint32_t right = ((uint32_t)(top >> 4) << 8) | ((uint32_t)(bottom >> 4) << 12);

    return (uint16_t)(left | right);
}

/** \brief A w x h 4-bit texture from linear order (`src`) into twiddled order (`dst`),
    byte for byte what pvr_txr_load_ex(src, dst, w, h, PVR_TXRLOAD_4BPP) writes. See the file
    comment for the layout, inputs and alignment. Exact. */
SHZ_INLINE void ksma_twiddle_4bpp(void *dst, const void *src, uint32_t w, uint32_t h)
    SHZ_NOEXCEPT {
    const uint8_t *pixels = (const uint8_t *)src;
    uint16_t *out = (uint16_t *)dst;
    const uint32_t side = w < h ? w : h;
    const uint32_t mask = side - 1u;
    const uint32_t side_shift = ksma_twiddle_log2(side);
    const uint32_t square_shift = 2u * side_shift - 2u;   /* words in one square: side^2 / 4 */
    const uint32_t row_bytes = w >> 1;

    KSMA_ASSERT_ALIGNED(dst, 2);
    for (uint32_t y = 0u; y < h; y += 2u) {
        const uint8_t *top = pixels + y * row_bytes;
        const uint8_t *bottom = top + row_bytes;
        const uint32_t y_bits = ksma_twiddle_spread((y & mask) >> 1);
        const uint32_t y_square = y >> side_shift;

        for (uint32_t x = 0u; x < w; x += 2u) {
            const uint32_t x_bits = ksma_twiddle_spread((x & mask) >> 1) << 1;
            const uint32_t square = (x >> side_shift) + y_square;
            const uint32_t index = (y_bits | x_bits) + (square << square_shift);

            out[index] = ksma_twiddle_block4(top[x >> 1], bottom[x >> 1]);
        }
    }
}

#ifdef __cplusplus
}
#endif

#endif /* KSMA_TWIDDLE_H */
