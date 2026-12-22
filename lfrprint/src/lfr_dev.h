/* lfr_dev.h - transport to a Lasergraphics LFR: Windows SCSI pass-through, or a built-in
 * simulator for offline testing. Both can write a trace in the scsilog text format so that
 * tools/decode_scsilog.py can decode what the program sent. */
#ifndef LFR_DEV_H
#define LFR_DEV_H
#include <stdint.h>
#include <stdio.h>

typedef struct lfr_dev lfr_dev;

enum { LFR_DIR_NONE = 2, LFR_DIR_IN = 1, LFR_DIR_OUT = 0 };   /* same numbering as SCSI_PASS_THROUGH.DataIn */

/* Open \\.\SCSI<port>: and address path/target/lun. Windows only. */
lfr_dev *lfr_open_passthrough(int port, int path, int target, int lun, char *err, size_t errlen);
/* Simulated recorder. raster_prefix (may be NULL): raster of pass N is written to <prefix>-passN.bin */
lfr_dev *lfr_open_sim(const char *raster_prefix, char *err, size_t errlen);
void lfr_close(lfr_dev *d);
void lfr_set_trace(lfr_dev *d, FILE *trace);
int  lfr_is_sim(const lfr_dev *d);

/* One 6-byte CDB. Returns 0 if the transport executed it (scsi_status then holds the SCSI
 * status byte: 0 good, 2 check condition = busy/error), -1 on transport failure (err text). */
int lfr_cmd6(lfr_dev *d, const uint8_t cdb[6], int dir, void *buf, uint32_t len, uint8_t *scsi_status);
const char *lfr_last_error(const lfr_dev *d);
const char *lfr_win_error_text(unsigned long code);

/* Standard SCSI INQUIRY (36 bytes) for bus scanning; returns 0 and fills vendor/product/rev. */
int lfr_std_inquiry(lfr_dev *d, char vendor[9], char product[17], char rev[5]);

/* portable helpers */
void     lfr_msleep(int ms);
uint32_t lfr_now_ms(void);

#endif
