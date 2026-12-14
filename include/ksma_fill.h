/* KOSMOS Maths: fill bytes with a value, at any alignment

   ksma_fill.h
   Copyright (c) 2026 Jilted Valkyrie
   See ../../LICENSE
   Needs: SH4ZAM
*/

/** \file    ksma_fill.h
    \brief   Sets a run of bytes to one value, at any address and any length, with the widest
             store each address allows: single bytes up to a 2-byte boundary, a 16-bit store
             up to 4, a 32-bit store up to 8, then SH4ZAM's shz_memset8 for the whole 8-byte
             middle, and the tail the same way in reverse.

    SH4ZAM fills only 8-byte aligned runs whose length is a multiple of 8 (shz_memset8) or
    single 16-bit values (shz_memset2_16). Clearing a table, a buffer or a struct of any other
    size or address needs a fill that does not stop on a misaligned store. This is it. A 12-byte
    row on a 4-byte boundary is three 32-bit stores.

    Inputs: dst any address, bytes any length including 0, value the byte to write. Nothing is
    written outside dst .. dst + bytes. The routine prints nothing and checks nothing.

    Alignment: none required. Every store is made at an address its width allows.

    Error bound: exact (integer work only).
    Bit-identical to memset(dst, value, bytes): YES (tests: tests/host/fill_test.c).

    Cost: a run that starts on an 8-byte boundary and is a multiple of 8 bytes long is 64-bit
    stores only. Any other start or length adds up to six narrower stores before and after the
    middle. A run under 8 bytes is at most three stores. No console figure.

    To make a clear cheap, align the variable to 8 bytes and pad its size to a multiple of 8
    (__attribute__((aligned(8))) on its type does both). Do that unless its layout is fixed on
    purpose, as a save file's or a network packet's is. KSMA_ZERO_OBJECT chooses by the type at
    compile time and uses shz_memset8 directly when it fits.

    The effect: nothing on screen. A routine for clearing memory without memset.
    Use it for: zeroing a table, a struct or a byte buffer at load time or each frame.
*/

#ifndef KSMA_FILL_H
#define KSMA_FILL_H

#include <stddef.h>
#include <stdint.h>

#include "ksma_cdefs.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KSMA_FILL_WORD_BYTES 8u
#define KSMA_FILL_WORD_MASK (KSMA_FILL_WORD_BYTES - 1u)
#define KSMA_FILL_SPREAD16 0x0101u
#define KSMA_FILL_SPREAD32 0x01010101u
#define KSMA_FILL_SPREAD64 0x0101010101010101ull

/* Stores through these types may alias any object, so the compiler keeps their order. */
typedef uint16_t __attribute__((may_alias)) ksma_fill_u16;
typedef uint32_t __attribute__((may_alias)) ksma_fill_u32;

/** \brief Store `value` as 16 bits at `p` (2-byte aligned) and step `p` on. */
SHZ_FORCE_INLINE uint8_t *ksma_fill_store16(uint8_t *p, uint8_t value) SHZ_NOEXCEPT {
    *(ksma_fill_u16 *)p = (uint16_t)(value * KSMA_FILL_SPREAD16);
    return p + 2;
}

/** \brief Store `value` as 32 bits at `p` (4-byte aligned) and step `p` on. */
SHZ_FORCE_INLINE uint8_t *ksma_fill_store32(uint8_t *p, uint8_t value) SHZ_NOEXCEPT {
    *(ksma_fill_u32 *)p = (uint32_t)value * KSMA_FILL_SPREAD32;
    return p + 4;
}

/** \brief Set `bytes` bytes at `dst` to `value`. See the file comment. Exact. */
SHZ_FORCE_INLINE void ksma_fill_bytes(void *dst, uint8_t value, size_t bytes) SHZ_NOEXCEPT {
    uint8_t *p = (uint8_t *)dst;
    size_t middle;

    if (bytes != 0u && ((uintptr_t)p & 1u) != 0u) {
        *p++ = value;
        bytes--;
    }
    if (bytes >= 2u && ((uintptr_t)p & 2u) != 0u) {
        p = ksma_fill_store16(p, value);
        bytes -= 2u;
    }
    if (bytes >= 4u && ((uintptr_t)p & 4u) != 0u) {
        p = ksma_fill_store32(p, value);
        bytes -= 4u;
    }
    middle = bytes & ~(size_t)KSMA_FILL_WORD_MASK;
    if (middle != 0u) {
        shz_memset8(p, (uint64_t)value * KSMA_FILL_SPREAD64, middle);
        p += middle;
        bytes -= middle;
    }
    if ((bytes & 4u) != 0u)
        p = ksma_fill_store32(p, value);
    if ((bytes & 2u) != 0u)
        p = ksma_fill_store16(p, value);
    if ((bytes & 1u) != 0u)
        *p = value;
}

/** \brief Set `bytes` bytes at `dst` to zero. See ksma_fill_bytes. Exact. */
SHZ_FORCE_INLINE void ksma_zero_bytes(void *dst, size_t bytes) SHZ_NOEXCEPT {
    ksma_fill_bytes(dst, 0u, bytes);
}

/** \brief Zero the object `p` points to. When its type is 8-byte aligned and its size is a
    multiple of 8, the clear is shz_memset8 and nothing else; otherwise it is ksma_zero_bytes.
    The choice is made at compile time. */
#define KSMA_ZERO_OBJECT(p)                                                         \
    ((sizeof(*(p)) % KSMA_FILL_WORD_BYTES == 0u &&                                  \
      _Alignof(__typeof__(*(p))) >= KSMA_FILL_WORD_BYTES)                           \
         ? (void)shz_memset8((p), 0u, sizeof(*(p)))                                 \
         : ksma_zero_bytes((p), sizeof(*(p))))

#ifdef __cplusplus
}
#endif

#endif /* KSMA_FILL_H */
