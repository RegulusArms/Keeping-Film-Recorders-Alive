/* luttest - print the LUT the way RasterPlus would compute it, for cross-checking, etc. */
#include <stdio.h>
#include <stdlib.h>
#include "lut.h"
int main(int argc, char **argv) {
    lfc_file f; char err[256]; const lfc_record *r; uint16_t lut[3][256]; int g, i, c; uint32_t dpm[3]; int bal[3] = { 120, 120, 120 };
    if (argc < 3 || lfc_load(argv[1], &f, err, sizeof err) < 0) { fprintf(stderr, "usage: luttest FILE.LFC res gamma...\n"); return 1; }
    r = lfc_find_res(&f, atoi(argv[2])); if (!r) return 1;
    for (g = 3; g < argc; g++) {
        lut_build(r, atoi(argv[g]), lut);
        for (c = 0; c < 3; c++) { printf("gamma %s ch %d:", argv[g], c); for (i = 0; i < 256; i++) printf(" %u", lut[c][i]); printf("\n"); }
    }
    lut_dpm_intensity(r, bal, dpm); printf("dpm bal120: %lu %lu %lu\n", (unsigned long)dpm[0], (unsigned long)dpm[1], (unsigned long)dpm[2]);
    return 0;
}
