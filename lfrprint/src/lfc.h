/* lfc.h - Lasergraphics Film Calibration Table (.LFC) reader.
 * An LFC file is a text header followed by one record per resolution (2K, 4K, ...).
 * Record layout verified against live traffic, etc.:
 * the 256-entry curves of the record matching the chosen resolution are sent
 * unchanged as the per-pass LUT, and the DPM intensity/repetition words go to variables 0x50..0x56. */
#ifndef LFC_H
#define LFC_H
#include <stdint.h>
#include <stddef.h>

#define LFC_MAX_RECORDS 8

typedef struct {
    long     file_offset;      /* byte offset of the record in the file */
    uint16_t size_words;       /* word 0 */
    uint16_t version;          /* word 1, always 1 */
    uint16_t width, height;    /* words 2, 3 */
    uint16_t active[4];        /* words 4..7: xmin, ymin, xmax, ymax */
    uint16_t offs[2];          /* words 8, 9 */
    uint16_t model;            /* word 10: recorder model code 1000..1020 */
    uint16_t res;              /* word 11: 0 = 2K, 1 = 4K, 2 = 8K, 3 = 16K */
    uint16_t mirror;           /* word 12 */
    uint16_t filmtype;         /* word 13 */
    uint16_t mode;             /* word 14 */
    uint16_t balance[3];       /* words 15..17 */
    uint16_t curve[3][256];    /* words 0x12.. : R, G, B transfer curves (sent as LUT) */
    uint16_t dpm_int[3];       /* words 0x312..0x314 -> variables 0x50, 0x51, 0x52 */
    uint16_t dpm_rep[3];       /* words 0x315..0x317 -> variables 0x53, 0x54, 0x55 */
    uint16_t back;             /* word 0x318 -> variable 0x56 */
} lfc_record;

typedef struct {
    char     title[40];        /* "Lasergraphics Film Calibration Table" */
    uint16_t hdr_version;      /* offset 0x28 */
    uint16_t hdr_model;        /* offset 0x2C */
    char     maker[33];        /* offset 0x2E */
    char     desc[93];         /* offset 0x4E, e.g. "35mm Kodak Elite II 100, v3." */
    int      nrec;
    lfc_record rec[LFC_MAX_RECORDS];
} lfc_file;

/* Returns 0 on success, -1 on error (message in err). */
int lfc_load(const char *path, lfc_file *out, char *err, size_t errlen);
/* Record for resolution code 0..3, or NULL. */
const lfc_record *lfc_find_res(const lfc_file *f, int res);
const char *lfc_res_name(int res);

#endif
