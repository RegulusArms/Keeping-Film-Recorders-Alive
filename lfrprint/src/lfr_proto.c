#include "lfr_proto.h"
#include "packbits.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#define POLL_MS 125

static int fail(char *err, size_t n, const char *what, lfr_dev *d) {
    snprintf(err, n, "%s: %s", what, lfr_last_error(d)[0] ? lfr_last_error(d) : "SCSI error");
    return -1;
}
static void put32(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }

/* raw write: 0A 00 00 LH LL CC */
static int write_cc(lfr_dev *d, uint8_t cc, const uint8_t *data, uint32_t len, uint8_t *st) {
    uint8_t cdb[6] = { 0x0A, 0, 0, (uint8_t)(len >> 8), (uint8_t)len, cc };
    return lfr_cmd6(d, cdb, len ? LFR_DIR_OUT : LFR_DIR_IN, (void *)data, len, st);
}
/* raw read: 12 00 00 00 LL CC */
static int read_cc(lfr_dev *d, uint8_t cc, uint8_t *buf, uint32_t len, uint8_t *st) {
    uint8_t cdb[6] = { 0x12, 0, 0, (uint8_t)(len >> 8), (uint8_t)len, cc };
    memset(buf, 0, len);
    return lfr_cmd6(d, cdb, LFR_DIR_IN, buf, len, st);
}
static int tur(lfr_dev *d, uint8_t *st) { uint8_t cdb[6] = { 0, 0, 0, 0, 0, 0 }; return lfr_cmd6(d, cdb, LFR_DIR_IN, NULL, 0, st); }

int lfr_wait_ready(lfr_dev *d, int timeout_ms, char *err, size_t errlen) {
    uint32_t t0 = lfr_now_ms(); uint8_t st;
    for (;;) {
        if (tur(d, &st) < 0) return fail(err, errlen, "TEST UNIT READY", d);
        if (st == 0) return 0;
        if (lfr_now_ms() - t0 > (uint32_t)timeout_ms) { snprintf(err, errlen, "recorder busy for more than %d s (TEST UNIT READY keeps answering SCSI status %02x, %s)", timeout_ms / 1000, st, lfr_last_error(d)); return -1; }
        lfr_msleep(POLL_MS);
    }
}

/* Two-step read with the 5-byte reply header 02 80 01 00 LL. */
static int read_reply(lfr_dev *d, uint8_t cc, uint8_t *out, uint32_t cap, uint32_t *outlen, char *err, size_t errlen) {
    uint8_t hdr[5], st, *tmp; uint32_t ll;
    if (read_cc(d, cc, hdr, 5, &st) < 0) return fail(err, errlen, "read header", d);
    if (st) { snprintf(err, errlen, "read header: SCSI status %02x", st); return -1; }
    ll = hdr[4]; *outlen = 0;
    if (ll == 0) return 0;
    tmp = malloc(5 + ll);
    if (read_cc(d, cc, tmp, 5 + ll, &st) < 0) { free(tmp); return fail(err, errlen, "read payload", d); }
    if (st) { free(tmp); snprintf(err, errlen, "read payload: SCSI status %02x", st); return -1; }
    if (ll > cap) ll = (uint8_t)cap;
    memcpy(out, tmp + 5, ll); *outlen = ll; free(tmp);
    return 0;
}

int lfr_identity(lfr_dev *d, char *buf, size_t cap, char *err, size_t errlen) {
    uint32_t n;
    if (read_reply(d, 0x40, (uint8_t *)buf, (uint32_t)cap - 1, &n, err, errlen) < 0) return -1;
    buf[n] = 0;
    if (n < 13 || strncmp(buf, "Lasergraphics", 13) != 0) { snprintf(err, errlen, "device did not identify as Lasergraphics (\"%.*s\")", (int)n, buf); return -1; }
    return 0;
}

int lfr_mode_msg(lfr_dev *d, uint8_t type, uint32_t value, char *err, size_t errlen) {
    uint8_t msg[5], st;
    if (write_cc(d, 0x80, NULL, 0, &st) < 0) return fail(err, errlen, "mode preamble", d);
    msg[0] = type; put32(msg + 1, value);
    if (write_cc(d, 0x80, msg, 5, &st) < 0) return fail(err, errlen, "mode message", d);
    if (st) { snprintf(err, errlen, "mode message: SCSI status %02x", st); return -1; }
    return 0;
}

int lfr_set_var(lfr_dev *d, uint8_t var, uint32_t value, char *err, size_t errlen) {
    uint8_t msg[5], st; msg[0] = var; put32(msg + 1, value);
    if (write_cc(d, 0x00, msg, 5, &st) < 0) return fail(err, errlen, "set variable", d);
    if (st) { snprintf(err, errlen, "set variable %02x: SCSI status %02x", var, st); return -1; }
    return lfr_wait_ready(d, 60000, err, errlen);
}

int lfr_get_var(lfr_dev *d, uint8_t var, uint8_t *out, uint32_t cap, uint32_t *outlen, char *err, size_t errlen) {
    if (lfr_set_var(d, 0x1F, var, err, errlen) < 0) return -1;
    return read_reply(d, 0x00, out, cap, outlen, err, errlen);
}
int lfr_get_var32(lfr_dev *d, uint8_t var, uint32_t *value, char *err, size_t errlen) {
    uint8_t b[4]; uint32_t n;
    if (lfr_get_var(d, var, b, 4, &n, err, errlen) < 0) return -1;
    if (n != 4) { snprintf(err, errlen, "variable %02x: expected 4 bytes, got %lu", var, (unsigned long)n); return -1; }
    *value = ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) | ((uint32_t)b[2] << 8) | b[3];
    return 0;
}

int lfr_free_space(lfr_dev *d, uint32_t *free_bytes, char *err, size_t errlen) {
    uint8_t b[4]; uint32_t n, v;
    if (read_reply(d, 0x80, b, 4, &n, err, errlen) < 0) return -1;
    if (n != 4) { snprintf(err, errlen, "free space: expected 4 bytes, got %lu", (unsigned long)n); return -1; }
    v = ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) | ((uint32_t)b[2] << 8) | b[3];
    *free_bytes = v & 0x7FFFFFFF;      /* bit 31 is always set in the replies seen */
    return 0;
}

const char *lfr_status_text(uint32_t s) {
    switch (s) {
    /* texts are the ones the original drivers show for each value, etc. */
    case 1: return "ready";
    case 2: return "camera is out of film (load film, then try again)";
    case 3: return "missing or wrong camera back";
    case 0xFFFFFFFFu: return "unable to communicate with the film recorder";
    default: return "device not ready";
    }
}

int lfr_open_recorder(lfr_dev *d, lfr_info *info, char *err, size_t errlen) {
    memset(info, 0, sizeof *info);
    if (lfr_identity(d, info->identity, sizeof info->identity, err, errlen) < 0) return -1;
    memcpy(info->version, info->identity + 20, 5); info->version[5] = 0;
    if (lfr_mode_msg(d, 1, 1, err, errlen) < 0) return -1;                 /* film-recorder mode */
    if (lfr_wait_ready(d, 10000, err, errlen) < 0) return -1;
    if (lfr_get_var32(d, 0x27, &info->fault, err, errlen) < 0) return -1;
    if (lfr_get_var32(d, 0x25, &info->rle_capable, err, errlen) < 0) return -1;
    if (lfr_get_var32(d, 0x22, &info->capabilities, err, errlen) < 0) return -1;
    if (lfr_get_var32(d, 0x24, &info->model, err, errlen) < 0) return -1;
    if (lfr_get_var32(d, 0x23, &info->repetitions, err, errlen) < 0) return -1;
    if (lfr_get_var32(d, 0x24, &info->model, err, errlen) < 0) return -1;  /* read twice, as the originals do */
    return 0;
}

int lfr_release(lfr_dev *d, char *err, size_t errlen) {
    return lfr_mode_msg(d, 2, 0, err, errlen);
}

static int send_lut(lfr_dev *d, const uint16_t *curve, char *err, size_t errlen) {
    uint8_t msg[1 + 2 + 512], st; int i;
    msg[0] = 0x28; msg[1] = 0; msg[2] = 1;
    for (i = 0; i < 256; i++) { msg[3 + 2 * i] = (uint8_t)(curve[i] >> 8); msg[4 + 2 * i] = (uint8_t)curve[i]; }
    if (write_cc(d, 0x00, msg, sizeof msg, &st) < 0) return fail(err, errlen, "LUT upload", d);
    if (st) { snprintf(err, errlen, "LUT upload: SCSI status %02x", st); return -1; }
    return lfr_wait_ready(d, 60000, err, errlen);
}

/* Send one colour plane as a RasterFormat-1 stream in blocks of ~block_target bytes with
 * free-space flow control. */
static int send_plane(lfr_dev *d, const lfr_job *job, int pass, char *err, size_t errlen) {
    int w = job->width, h = job->height, y = 0;
    size_t cap = (size_t)job->block_target + (size_t)w + w / 128 + 8;
    uint8_t *block = malloc(cap), *enc = malloc((size_t)w + w / 128 + 2), st;
    uint32_t sent = 0, waited;
    if (!block || !enc) { free(block); free(enc); snprintf(err, errlen, "out of memory"); return -1; }
    while (y < h) {
        size_t blen = 0;
        while (y < h && blen < (size_t)job->block_target) {
            size_t n = packbits_encode(job->plane[pass] + (size_t)y * w, (size_t)w, enc);
            if (n > 32767) { free(block); free(enc); snprintf(err, errlen, "line too long after encoding (%lu)", (unsigned long)n); return -1; }
            block[blen++] = (uint8_t)(n >> 8); block[blen++] = (uint8_t)n;
            memcpy(block + blen, enc, n); blen += n; y++;
        }
        if (job->cancel && *job->cancel) { free(block); free(enc); snprintf(err, errlen, "cancelled"); return -2; }
        /* flow control: wait until the recorder has room for the whole block */
        waited = 0;
        for (;;) {
            uint32_t fr;
            if (lfr_free_space(d, &fr, err, errlen) < 0) { free(block); free(enc); return -1; }
            if (fr >= blen) break;
            if (waited > 600000) { free(block); free(enc); snprintf(err, errlen, "recorder buffer did not drain for 10 minutes"); return -1; }
            lfr_msleep(POLL_MS); waited += POLL_MS;
        }
        {
            uint8_t cdb[6] = { 0x0A, 0, 0, (uint8_t)(blen >> 8), (uint8_t)blen, 0x40 };
            if (lfr_cmd6(d, cdb, LFR_DIR_OUT, block, (uint32_t)blen, &st) < 0) { free(block); free(enc); return fail(err, errlen, "raster block", d); }
            if (st) { free(block); free(enc); snprintf(err, errlen, "raster block: SCSI status %02x", st); return -1; }
        }
        sent += (uint32_t)blen;
        if (lfr_wait_ready(d, 60000, err, errlen) < 0) { free(block); free(enc); return -1; }
        if (job->progress) job->progress(job->progress_ctx, pass, y, h, sent);
    }
    free(block); free(enc);
    return 0;
}

int lfr_expose(lfr_dev *d, const lfr_job *job, char *err, size_t errlen) {
    const lfc_record *r = job->rec; uint32_t status, e1, n, dpm[3]; uint8_t tmp[16]; char ident[64]; int pass;
    (void)n;
    if (r->width != job->width || r->height != job->height) { snprintf(err, errlen, "raster %dx%d does not match LFC record %ux%u", job->width, job->height, r->width, r->height); return -1; }
    if (lfr_set_var(d, 0x00, 0, err, errlen) < 0) return -1;                       /* begin block */
    if (lfr_set_var(d, 0x03, (uint32_t)job->res, err, errlen) < 0) return -1;      /* resolution */
    if (lfr_set_var(d, 0x07, (uint32_t)job->mirror, err, errlen) < 0) return -1;   /* mirror */
    {   /* DPM intensity = record word * balance/100, rounded, as RasterPlus, etc. */
        int c; for (c = 0; c < 3; c++) { int b = job->balance[c] > 0 ? job->balance[c] : 100; if (b < 25) b = 25; dpm[c] = (uint32_t)((r->dpm_int[c] * b + 50) / 100); }
    }
    if (lfr_set_var(d, 0x50, dpm[0], err, errlen) < 0) return -1;
    if (lfr_set_var(d, 0x53, r->dpm_rep[0], err, errlen) < 0) return -1;
    if (lfr_set_var(d, 0x51, dpm[1], err, errlen) < 0) return -1;
    if (lfr_set_var(d, 0x54, r->dpm_rep[1], err, errlen) < 0) return -1;
    if (lfr_set_var(d, 0x52, dpm[2], err, errlen) < 0) return -1;
    if (lfr_set_var(d, 0x55, r->dpm_rep[2], err, errlen) < 0) return -1;
    if (lfr_set_var(d, 0x56, r->back, err, errlen) < 0) return -1;
    if (lfr_set_var(d, 0x20, 1, err, errlen) < 0) return -1;                       /* RasterFormat 1 = RLE */
    if (lfr_set_var(d, 0x21, job->exp_time, err, errlen) < 0) return -1;
    if (lfr_get_var32(d, 0x00, &status, err, errlen) < 0) return -1;               /* recorder status (polls while busy) */
    if (status != 1) { snprintf(err, errlen, "recorder status %lu: %s", (unsigned long)status, lfr_status_text(status)); return -1; }
    if (lfr_set_var(d, 0x05, 0, err, errlen) < 0) return -1;                       /* accept */
    {   /* short identity read exactly as RasterPlus does it: 5-byte header, then 18 bytes */
        uint8_t st;
        if (read_cc(d, 0x40, (uint8_t *)ident, 5, &st) < 0 || st) return fail(err, errlen, "identity header", d);
        if (read_cc(d, 0x40, (uint8_t *)ident, 18, &st) < 0 || st) return fail(err, errlen, "identity", d);
    }
    if (lfr_set_var(d, 0xFF, 0, err, errlen) < 0) return -1;
    for (pass = 0; pass < 3; pass++) {
        if (send_lut(d, job->lut ? job->lut[pass] : r->curve[pass], err, errlen) < 0) return -1;
        if (lfr_set_var(d, 0x08, (uint32_t)pass, err, errlen) < 0) return -1;
        if (lfr_set_var(d, 0xFF, 0, err, errlen) < 0) return -1;
        {
            int rc = send_plane(d, job, pass, err, errlen);
            if (rc == -2) {
                /* cancelled: end the pass and the frame so the recorder is left idle (the frame is wasted) */
                char e2[128];
                lfr_set_var(d, 0x09, 0, e2, sizeof e2);
                lfr_set_var(d, 0x06, 0, e2, sizeof e2);
                lfr_wait_ready(d, 180000, e2, sizeof e2);
                snprintf(err, errlen, "cancelled during the %s pass; frame advanced", pass == 0 ? "red" : pass == 1 ? "green" : "blue");
                return -2;
            }
            if (rc < 0) return -1;
        }
        if (lfr_set_var(d, 0x09, 0, err, errlen) < 0) return -1;                   /* end of pass */
    }
    if (lfr_set_var(d, 0x06, 0, err, errlen) < 0) return -1;                       /* frame done: advance film */
    if (lfr_wait_ready(d, 180000, err, errlen) < 0) return -1;
    if (lfr_get_var32(d, 0x01, &e1, err, errlen) < 0) return -1;
    if (lfr_get_var(d, 0x02, tmp, sizeof tmp, &n, err, errlen) < 0) return -1;
    if (e1 != 0) { snprintf(err, errlen, "device not ready: recorder reported error word 0x%lx after the frame (the original drivers show only \"Device not ready\" for this)", (unsigned long)e1); return -1; }
    return 0;
}
