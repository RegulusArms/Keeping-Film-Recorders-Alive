#include "packbits.h"

size_t packbits_encode(const uint8_t *src, size_t n, uint8_t *dst) {
    size_t i = 0, o = 0;
    while (i < n) {
        /* run of identical bytes? */
        size_t run = 1;
        while (i + run < n && run < 128 && src[i + run] == src[i]) run++;
        if (run >= 2) {
            dst[o++] = (uint8_t)(257 - run);   /* 257-run in 129..255 => repeat next byte run times */
            dst[o++] = src[i];
            i += run;
            continue;
        }
        /* literal: extend until a run of >= 3 starts (or 2 at the very end) or 128 bytes */
        {
            size_t start = i, lit = 0;
            while (i < n && lit < 128) {
                size_t r = 1;
                while (i + r < n && r < 3 && src[i + r] == src[i]) r++;
                if (r >= 3 || (r == 2 && i + 2 == n && lit > 0)) break;
                i++; lit++;
            }
            dst[o++] = (uint8_t)(lit - 1);
            while (start < i) dst[o++] = src[start++];
        }
    }
    return o;
}

size_t packbits_decode(const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    size_t i = 0, o = 0;
    while (i < n) {
        uint8_t h = src[i++];
        if (h < 128) {
            size_t k = (size_t)h + 1;
            if (i + k > n || o + k > cap) return (size_t)-1;
            while (k--) dst[o++] = src[i++];
        } else if (h > 128) {
            size_t k = 257 - h;
            if (i >= n || o + k > cap) return (size_t)-1;
            while (k--) dst[o++] = src[i];
            i++;
        }
    }
    return o;
}
