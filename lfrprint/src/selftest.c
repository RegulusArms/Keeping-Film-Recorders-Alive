/* selftest - PackBits round trip on random and pathological data */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "packbits.h"
int main(void) {
    static uint8_t src[16384], enc[16384 + 16384 / 128 + 2], dec[16384]; int t, fails = 0; srand(1);
    for (t = 0; t < 2000; t++) {
        size_t n = 1 + (size_t)rand() % 16384, i, e, dl; int mode = t % 4;
        for (i = 0; i < n; i++) src[i] = mode == 0 ? (uint8_t)rand() : mode == 1 ? (uint8_t)(i / 37) : mode == 2 ? (uint8_t)((rand() & 1) ? 7 : rand()) : (uint8_t)(rand() % 3);
        e = packbits_encode(src, n, enc);
        if (e > n + n / 128 + 1) { printf("FAIL t=%d expansion %lu > bound\n", t, (unsigned long)e); fails++; }
        dl = packbits_decode(enc, e, dec, sizeof dec);
        if (dl != n || memcmp(src, dec, n) != 0) { printf("FAIL t=%d n=%lu dl=%lu\n", t, (unsigned long)n, (unsigned long)dl); fails++; }
    }
    printf("packbits selftest: %s (%d failures)\n", fails ? "FAIL" : "OK", fails);
    return fails != 0;
}
