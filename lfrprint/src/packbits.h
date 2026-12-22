/* packbits.h - PackBits encoder and LFR raster-line stream builder (RasterFormat 1).
 * Line = int16 big-endian n, then n PackBits bytes (n > 0). Verified byte-exact against a
 * RasterPlus exposure, etc. */
#ifndef PACKBITS_H
#define PACKBITS_H
#include <stdint.h>
#include <stddef.h>
/* dst must hold at least n + n/128 + 1 bytes. Returns encoded length. */
size_t packbits_encode(const uint8_t *src, size_t n, uint8_t *dst);
/* Decoder (for self-tests). Returns bytes written, or (size_t)-1 if output overflows cap. */
size_t packbits_decode(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
#endif
