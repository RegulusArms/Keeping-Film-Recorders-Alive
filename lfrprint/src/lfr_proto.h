/* lfr_proto.h - Lasergraphics LFR film-recorder-mode protocol on top of lfr_dev.
 * Message formats and the job sequence are the ones the original drivers use, etc. */
#ifndef LFR_PROTO_H
#define LFR_PROTO_H
#include "lfr_dev.h"
#include "lfc.h"

typedef struct {
    char     identity[128];     /* "Lasergraphics LFR   05.19 ..." */
    char     version[8];        /* "05.19" */
    uint32_t fault, rle_capable, capabilities, model, repetitions;
} lfr_info;

typedef struct {
    int      width, height;     /* raster size, must match the LFC record */
    const uint8_t *plane[3];    /* R, G, B planes, height rows of width bytes */
    const lfc_record *rec;      /* calibration record for this resolution */
    int      res;               /* 0..3 */
    int      mirror;            /* value for variable 0x07 */
    uint32_t exp_time;          /* variable 0x21, 0 as sent by RasterPlus */
    int      block_target;      /* bytes per raster block, 16384 as RasterPlus */
    void   (*progress)(void *ctx, int pass, int lines_done, int lines_total, uint32_t bytes_sent);
    void    *progress_ctx;
    const uint16_t (*lut)[256]; /* optional: 3x256 LUT to send instead of rec->curve (gamma applied, see lut.h) */
    int      balance[3];        /* colour balance 25..400 per channel, 0 = 100 = nominal; scales DPM intensity 0x50..0x52 */
    volatile int *cancel;       /* optional: set non-zero to abort between raster blocks */
} lfr_job;

/* All return 0 on success, -1 on error with a message in lfr_last_error()/errbuf. */
int lfr_identity(lfr_dev *d, char *buf, size_t cap, char *err, size_t errlen);
int lfr_mode_msg(lfr_dev *d, uint8_t type, uint32_t value, char *err, size_t errlen);
int lfr_set_var(lfr_dev *d, uint8_t var, uint32_t value, char *err, size_t errlen);
int lfr_get_var(lfr_dev *d, uint8_t var, uint8_t *out, uint32_t cap, uint32_t *outlen, char *err, size_t errlen);
int lfr_get_var32(lfr_dev *d, uint8_t var, uint32_t *value, char *err, size_t errlen);
int lfr_wait_ready(lfr_dev *d, int timeout_ms, char *err, size_t errlen);
int lfr_free_space(lfr_dev *d, uint32_t *free_bytes, char *err, size_t errlen);

/* Enter film-recorder mode and read the standard variables (steps 1-8 of section 12). */
int lfr_open_recorder(lfr_dev *d, lfr_info *info, char *err, size_t errlen);
/* Leave mode (step 25). */
int lfr_release(lfr_dev *d, char *err, size_t errlen);
/* Steps 9-24: expose one frame. lfr_open_recorder must have been called first. */
int lfr_expose(lfr_dev *d, const lfr_job *job, char *err, size_t errlen);

const char *lfr_status_text(uint32_t status);
#endif
