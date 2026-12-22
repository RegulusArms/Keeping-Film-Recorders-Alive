#include <string.h>
#include "lut.h"
#include "lut_logtable.h"

/* --- fixed-point helpers, bit-exact with the original driver, etc. --- */
static int32_t sdiv(int32_t a, int32_t b) { return a / b; }   /* C truncating division, same as x86 idiv */

/* table_interp16 (0x1000af80): linear interpolation of a 256-entry table at 16-bit position x */
static int32_t interp16(const uint16_t *tab, int32_t x) {
    int32_t idx, frac, t0, t1;
    if (!tab) return x;
    idx = x >> 8;
    if ((x & 0xff) < idx) idx--;
    frac = x - ((idx << 8) | idx);
    if (frac == 0) return tab[idx];
    t0 = tab[idx]; t1 = tab[idx + 1];
    return sdiv((t1 - t0) * frac + 0x80, 0x101) + t0;
}
/* table_inverse_lookup16 (0x1000aee0): position of value v in a descending table */
static int32_t invlookup16(const uint16_t *tab, int32_t v) {
    int32_t j = 0, bit;
    if (tab[0] <= v) return 0;
    if (!(tab[255] < v)) return 0xffff;
    for (bit = 0x80; bit; bit >>= 1) if (v < tab[j | bit]) j |= bit;
    return (tab[j] * 0x101 - v * 0x101) / (tab[j] - tab[j + 1]) + ((j << 8) | j);
}
/* fixed_pow16 (0x1000aff0): x in 0..0xffff ~ [0,1), p = exponent in 8.8 fixed point */
static uint32_t fixed_pow16(uint32_t x, int32_t p) {
    int n = 0, ip; uint32_t m, acc; int32_t lg, mant;
    if ((x & 0xffff) == 0) return x;
    if (p == 0x100) return x;
    while ((x & 0x8000) == 0) { x = (x << 1) & 0xffffffffu; n++; }
    m = (x & 0x7fff) << 1;
    lg = interp16(LUT_LOG2, (int32_t)m);
    acc = ((uint32_t)(lg + (n << 16)) * (uint32_t)p) >> 8;
    ip = (int)(acc >> 16);
    if (ip >= 16) return 0;
    mant = invlookup16(LUT_LOG2, (int32_t)(acc & 0xffff));
    return (((uint32_t)mant >> 1) + 0x8000u) >> ip;
}
/* gamma_table_build (0x1000b080) */
static void gamma_table(int32_t ratio88, uint16_t gt[256]) {
    int i; int32_t p = 0x10000 / (ratio88 & 0xffff);
    for (i = 0; i < 256; i++) gt[i] = (uint16_t)(fixed_pow16((uint32_t)((i << 8) | i), p) & 0xffff);
}

void lut_build(const lfc_record *rec, int gamma, uint16_t out[3][256]) {
    uint16_t gt[256]; int have_gt = 0, c, i;
    int32_t G = (int32_t)(gamma * 0.001 * 256);        /* __ftol truncation, 8.8 fixed */
    int32_t Gfilm = rec->offs[1];                       /* record word 9: film gamma in 8.8 (0x80 in J35ELIT2) */
    if (G > 0x10 && G < 0x1000) {
        if (Gfilm > 0x9ff) { if (G != 0x80) { gamma_table(G * 2, gt); have_gt = 1; } }
        else if (G != Gfilm) { gamma_table((G << 8) / Gfilm, gt); have_gt = 1; }
    }
    for (c = 0; c < 3; c++)
        for (i = 0; i < 256; i++) {
            int32_t pos = (i << 8) | i;
            if (have_gt) pos = interp16(gt, pos);
            out[c][i] = (uint16_t)(interp16(rec->curve[c], pos) & 0xffff);
        }
}

void lut_dpm_intensity(const lfc_record *rec, const int balance[3], uint32_t out[3]) {
    int c;
    for (c = 0; c < 3; c++) {
        int b = balance ? balance[c] : 100;
        if (b < 25) b = 25;                              /* RasterPlus floors the balance at 25 */
        out[c] = (uint32_t)((rec->dpm_int[c] * b + 50) / 100);   /* no clamp, etc. */
    }
}
