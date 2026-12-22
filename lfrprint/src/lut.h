/* lut.h - the per-pass 16-bit LUT and the DPM intensity words, computed exactly as RasterPlus 6
 * does, etc. */
#ifndef LUT_H
#define LUT_H
#include <stdint.h>
#include "lfc.h"
/* gamma: RasterPlus units 145..7000 (value/1000; 500 nominal). With 500 and a film gamma word of
 * 0x80 the output is the record curve verbatim (verified on hardware). Pure function, no I/O. */
void lut_build(const lfc_record *rec, int gamma, uint16_t out[3][256]);
/* balance: 25..400 per channel, 100 nominal. Returns the values for variables 0x50/0x51/0x52. */
void lut_dpm_intensity(const lfc_record *rec, const int balance[3], uint32_t out[3]);
#endif
