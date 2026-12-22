#include "lfr_dev.h"
#include <stdlib.h>
#include <string.h>
#include <stddef.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <time.h>
#include <unistd.h>
#endif

#define IOCTL_SCSI_PASS_THROUGH 0x4D004
#define MAX_XFER 65536

/* SCSI_PASS_THROUGH exactly as the 32-bit Windows headers lay it out: 44 bytes, the
 * ULONG fields aligned to 4 (3 bytes of padding after DataIn). Must not be packed. */
typedef struct {
    uint16_t Length; uint8_t ScsiStatus, PathId, TargetId, Lun, CdbLength, SenseInfoLength, DataIn;
    uint8_t pad_[3];
    uint32_t DataTransferLength, TimeOutValue, DataBufferOffset, SenseInfoOffset; uint8_t Cdb[16];
} SPT;
typedef struct { SPT spt; uint8_t sense[32]; uint8_t data[MAX_XFER]; } SPT_BUF;
typedef char spt_size_check[sizeof(SPT) == 44 ? 1 : -1];
typedef char spt_data_check[offsetof(SPT_BUF, data) == 76 ? 1 : -1];

/* ---- simulator state ---- */
typedef struct {
    int mode;                 /* 0 none, 1 film recorder, 2 server */
    uint8_t selvar;
    uint32_t buf_total, buf_used;
    int pass; FILE *raster; char prefix[260];
    uint8_t lut[3][514]; int lut_count;
    uint32_t vars[256], wvars[256];
} sim_state;

struct lfr_dev {
    int is_sim;
    FILE *trace;
    uint32_t t0;
    char err[256];
#ifdef _WIN32
    HANDLE h; int path, target, lun;
    SPT_BUF *sb;
#endif
    sim_state sim;
};

void lfr_msleep(int ms) {
#ifdef _WIN32
    Sleep(ms);
#else
    usleep(ms * 1000);
#endif
}
uint32_t lfr_now_ms(void) {
#ifdef _WIN32
    return GetTickCount();
#else
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
#endif
}
const char *lfr_last_error(const lfr_dev *d) { return d->err; }

const char *lfr_win_error_text(unsigned long code) {
    switch (code) {
    case 2: return "no such device (this SCSI port number does not exist)";
    case 5: return "access denied (log on as an Administrator)";
    case 6: return "invalid handle";
    case 21: return "device not ready";
    case 50: return "request not supported by this driver";
    case 87: return "invalid parameter (pass-through header rejected by the port driver)";
    case 121: return "timeout";
    case 1117: return "I/O device error";
    case 1167: return "device not connected";
    default: return "";
    }
}
int lfr_is_sim(const lfr_dev *d) { return d->is_sim; }
void lfr_set_trace(lfr_dev *d, FILE *trace) { d->trace = trace; }

/* ---- trace in scsilog format ---- */
static void tr_hex(lfr_dev *d, const char *title, const uint8_t *p, uint32_t n) {
    uint32_t i, j; if (!d->trace) return;
    fprintf(d->trace, "  %s (%lu bytes):\n", title, (unsigned long)n);
    for (i = 0; i < n; i += 16) {
        fprintf(d->trace, "    %06lx ", (unsigned long)i);
        for (j = 0; j < 16; j++) { if (i + j < n) fprintf(d->trace, "%02x ", p[i + j]); else fputs("   ", d->trace); }
        fputs(" ", d->trace);
        for (j = 0; j < 16 && i + j < n; j++) { uint8_t c = p[i + j]; fputc((c >= 32 && c < 127) ? c : '.', d->trace); }
        fputc('\n', d->trace);
    }
}
static void tr_cmd(lfr_dev *d, const uint8_t cdb[6], int dir, const void *buf, uint32_t len, int after, int ok, uint8_t st, int target) {
    if (!d->trace) return;
    if (!after) {
        fprintf(d->trace, "[%8lu ms p0] DeviceIoControl h=lfrprint code=0x4d004 in=44 out=%lu\n", (unsigned long)(lfr_now_ms() - d->t0), (unsigned long)(44 + len));
        fprintf(d->trace, "  SPT before: Length=44 ScsiStatus=00 Path=0 Target=%d Lun=0 CdbLen=6 SenseLen=0 DataIn=%d XferLen=%lu Timeout=1000\n", target, len ? dir : 1, (unsigned long)len);
        fprintf(d->trace, "  CDB: %02x %02x %02x %02x %02x %02x \n", cdb[0], cdb[1], cdb[2], cdb[3], cdb[4], cdb[5]);
        if (dir == LFR_DIR_OUT && len) tr_hex(d, "DATA OUT", buf, len);
    } else {
        if (ok && !d->err[0]) fprintf(d->trace, "[%8lu ms p0]   -> OK returned=%lu\n", (unsigned long)(lfr_now_ms() - d->t0), (unsigned long)(44 + len));
        else fprintf(d->trace, "[%8lu ms p0]   -> %s returned=0 (%s)\n", (unsigned long)(lfr_now_ms() - d->t0), ok ? "OK" : "FAIL", d->err);
        fprintf(d->trace, "  SPT after: Length=44 ScsiStatus=%02x Path=0 Target=%d Lun=0 CdbLen=6 SenseLen=0 DataIn=%d XferLen=%lu Timeout=1000\n", st, target, len ? dir : 1, (unsigned long)len);
        fprintf(d->trace, "  CDB: %02x %02x %02x %02x %02x %02x \n", cdb[0], cdb[1], cdb[2], cdb[3], cdb[4], cdb[5]);
        if (dir == LFR_DIR_IN && len) tr_hex(d, "DATA IN", buf, len);
        fflush(d->trace);
    }
}

/* ---- Windows pass-through ---- */
lfr_dev *lfr_open_passthrough(int port, int path, int target, int lun, char *err, size_t errlen) {
#ifdef _WIN32
    char name[32]; lfr_dev *d = calloc(1, sizeof *d);
    if (!d) { snprintf(err, errlen, "out of memory"); return NULL; }
    d->sb = calloc(1, sizeof *d->sb);
    snprintf(name, sizeof name, "\\\\.\\SCSI%d:", port);
    d->h = CreateFileA(name, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (d->h == INVALID_HANDLE_VALUE) { { unsigned long e = GetLastError(); snprintf(err, errlen, "cannot open %s (error %lu %s)", name, e, lfr_win_error_text(e)); } free(d->sb); free(d); return NULL; }
    d->path = path; d->target = target; d->lun = lun; d->t0 = GetTickCount();
    return d;
#else
    (void)port; (void)path; (void)target; (void)lun;
    snprintf(err, errlen, "SCSI pass-through is only available on Windows; use --sim here");
    return NULL;
#endif
}

/* ---- simulator ---- */
static const char SIM_IDENTITY[] = "Lasergraphics LFR   05.19 simulator";   /* etc. */

lfr_dev *lfr_open_sim(const char *raster_prefix, char *err, size_t errlen) {
    lfr_dev *d = calloc(1, sizeof *d);
    if (!d) { snprintf(err, errlen, "out of memory"); return NULL; }
    d->is_sim = 1; d->t0 = lfr_now_ms();
    d->sim.buf_total = 442724; d->sim.pass = -1;
    if (raster_prefix) strncpy(d->sim.prefix, raster_prefix, sizeof d->sim.prefix - 1);
    d->sim.vars[0x27] = 0; d->sim.vars[0x25] = 1; d->sim.vars[0x22] = 0xC78; d->sim.vars[0x24] = 1008;
    d->sim.vars[0x23] = 1; d->sim.vars[0x00] = 1; d->sim.vars[0x01] = 0; d->sim.vars[0x5F] = 442724;
    return d;
}

static void sim_put_hdr(uint8_t *buf, uint32_t len, uint32_t payload_len) {
    static const uint8_t h[4] = { 0x02, 0x80, 0x01, 0x00 }; uint32_t i;
    for (i = 0; i < 4 && i < len; i++) buf[i] = h[i];
    if (len >= 5) buf[4] = (uint8_t)payload_len;
}
static int sim_cmd(lfr_dev *d, const uint8_t cdb[6], int dir, uint8_t *buf, uint32_t len, uint8_t *st) {
    sim_state *s = &d->sim; uint32_t l = ((uint32_t)cdb[3] << 8) | cdb[4]; uint8_t cc = cdb[5];
    *st = 0;
    if (cdb[0] == 0x00) {                               /* TEST UNIT READY: busy right after a pass end */
        if (s->vars[0xF0]) { s->vars[0xF0]--; *st = 2; }
        return 0;
    }
    if (cdb[0] == 0x12) {                               /* INQUIRY variants */
        uint8_t tmp[0x200]; uint32_t plen = 0; memset(tmp, 0, sizeof tmp);
        if (len == 36 && cc == 0) { memcpy(tmp, "\x03\x00\x02\x02\x1f\x00\x00\x00LASERGR LFR             0519", 36); memcpy(buf, tmp, len); return 0; }
        if (cc == 0x40) { plen = (uint32_t)strlen(SIM_IDENTITY); memcpy(tmp + 5, SIM_IDENTITY, plen); }
        else if (cc == 0x80) { uint32_t fr = s->buf_total - s->buf_used; uint32_t v = 0x80000000u | fr; plen = 4; tmp[5] = v >> 24; tmp[6] = v >> 16; tmp[7] = v >> 8; tmp[8] = v;
                               s->buf_used = s->buf_used > 120000 ? s->buf_used - 120000 : 0; }   /* drain */
        else { uint8_t v = s->selvar;
               if (v == 0x02 || v == 0x5D) plen = 0; else { uint32_t x = s->vars[v]; plen = 4; tmp[5] = x >> 24; tmp[6] = x >> 16; tmp[7] = x >> 8; tmp[8] = x; } }
        sim_put_hdr(tmp, 5, plen);
        memcpy(buf, tmp, len > sizeof tmp ? sizeof tmp : len);
        return 0;
    }
    if (cdb[0] == 0x0A) {
        if (cc == 0x80) { if (l == 5) { s->mode = (buf[0] == 1) ? (int)buf[4] : 0; } return 0; }
        if (cc == 0x40) {                               /* raster block */
            if (s->buf_used + l > s->buf_total) { *st = 2; snprintf(d->err, sizeof d->err, "sim: raster overflow (%lu used + %lu)", (unsigned long)s->buf_used, (unsigned long)l); return -1; }
            s->buf_used += l;
            if (s->raster) fwrite(buf, 1, l, s->raster);
            return 0;
        }
        if (cc == 0x00 && l >= 5) {
            uint8_t var = buf[0]; uint32_t v = ((uint32_t)buf[1] << 24) | ((uint32_t)buf[2] << 16) | ((uint32_t)buf[3] << 8) | buf[4];
            if (var == 0x1F) s->selvar = (uint8_t)v;
            else if (var == 0x28) { if (s->lut_count < 3) memcpy(s->lut[s->lut_count], buf + 1, l - 1 > 514 ? 514 : l - 1); s->lut_count++; }
            else if (var == 0x08) {                     /* colour pass: open raster dump */
                if (s->raster) fclose(s->raster);
                s->raster = NULL; s->pass = (int)v; s->buf_used = 0;
                if (s->prefix[0]) { char fn[300]; snprintf(fn, sizeof fn, "%s-pass%d.bin", s->prefix, s->pass); s->raster = fopen(fn, "wb"); }
            }
            else if (var == 0x09) { if (s->raster) fclose(s->raster); s->raster = NULL; s->vars[0xF0] = 2; }
            else if (var == 0x06) { s->vars[0xF0] = 8; }
            else s->wvars[var] = v;
            return 0;
        }
        return 0;
    }
    *st = 2; return 0;
}

int lfr_cmd6(lfr_dev *d, const uint8_t cdb[6], int dir, void *buf, uint32_t len, uint8_t *scsi_status) {
    int rc; uint8_t st = 0; d->err[0] = 0;
    int target =
#ifdef _WIN32
        d->is_sim ? 4 : d->target;
#else
        4;
#endif
    if (len > MAX_XFER) { snprintf(d->err, sizeof d->err, "transfer too large (%lu)", (unsigned long)len); return -1; }
    tr_cmd(d, cdb, dir, buf, len, 0, 1, 0, target);
    if (d->is_sim) {
        rc = sim_cmd(d, cdb, dir, buf, len, &st);
    } else {
#ifdef _WIN32
        SPT_BUF *sb = d->sb; DWORD ret = 0; BOOL ok;
        memset(&sb->spt, 0, sizeof sb->spt);
        sb->spt.Length = sizeof(SPT); sb->spt.PathId = (uint8_t)d->path; sb->spt.TargetId = (uint8_t)d->target; sb->spt.Lun = (uint8_t)d->lun;
        /* WinRascol sends every zero-length command (TEST UNIT READY, the mode-message preamble)
         * with DataIn=1 and never uses "unspecified"; do exactly the same. */
        sb->spt.CdbLength = 6; sb->spt.SenseInfoLength = 0; sb->spt.DataIn = len ? (uint8_t)dir : 1;
        sb->spt.DataTransferLength = len; sb->spt.TimeOutValue = 1000;
        sb->spt.DataBufferOffset = (uint32_t)offsetof(SPT_BUF, data); sb->spt.SenseInfoOffset = (uint32_t)offsetof(SPT_BUF, sense);
        memcpy(sb->spt.Cdb, cdb, 6);
        if (dir == LFR_DIR_OUT && len) memcpy(sb->data, buf, len);
        ok = DeviceIoControl(d->h, IOCTL_SCSI_PASS_THROUGH, sb, sizeof(SPT) + 32 + (dir == LFR_DIR_OUT ? len : 0), sb, sizeof(SPT) + 32 + (dir == LFR_DIR_IN ? len : 0), &ret, NULL);
        if (!ok) {
            unsigned long e = GetLastError();
            if (e == 1117) {
                /* scsiport completes a command the device answered with CHECK CONDITION as
                 * STATUS_IO_DEVICE_ERROR. That is the recorder's normal "busy" answer to
                 * TEST UNIT READY, so report it as SCSI status 02 and let the caller poll. */
                st = sb->spt.ScsiStatus ? sb->spt.ScsiStatus : 2; rc = 0;
                snprintf(d->err, sizeof d->err, "CHECK CONDITION (error 1117)");
            } else { snprintf(d->err, sizeof d->err, "DeviceIoControl failed (error %lu %s)", e, lfr_win_error_text(e)); rc = -1; }
        }
        else { rc = 0; st = sb->spt.ScsiStatus; if (dir == LFR_DIR_IN && len) memcpy(buf, sb->data, len); }
#else
        rc = -1; snprintf(d->err, sizeof d->err, "no hardware transport on this platform");
#endif
    }
    tr_cmd(d, cdb, dir, buf, len, 1, rc == 0, st, target);
    if (scsi_status) *scsi_status = st;
    return rc;
}

int lfr_std_inquiry(lfr_dev *d, char vendor[9], char product[17], char rev[5]) {
    uint8_t cdb[6] = { 0x12, 0, 0, 0, 36, 0 }, buf[36], st;
    memset(buf, 0, sizeof buf);
    if (lfr_cmd6(d, cdb, LFR_DIR_IN, buf, 36, &st) < 0 || st != 0) return -1;
    memcpy(vendor, buf + 8, 8); vendor[8] = 0; memcpy(product, buf + 16, 16); product[16] = 0; memcpy(rev, buf + 32, 4); rev[4] = 0;
    return (buf[0] & 0x1F) == 0x1F ? -1 : 0;   /* peripheral qualifier/type 0x1F = no device */
}

void lfr_close(lfr_dev *d) {
    if (!d) return;
    if (d->is_sim) { if (d->sim.raster) fclose(d->sim.raster); }
#ifdef _WIN32
    else { if (d->h && d->h != INVALID_HANDLE_VALUE) CloseHandle(d->h); free(d->sb); }
#endif
    free(d);
}
