#include "lfc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint16_t be16(const uint8_t *p) { return (uint16_t)((p[0] << 8) | p[1]); }

const char *lfc_res_name(int res) {
    static const char *n[] = { "2K", "4K", "8K", "16K" };
    return (res >= 0 && res < 4) ? n[res] : "?";
}

static int looks_like_record(const uint8_t *p, size_t avail) {
    if (avail < 0x319 * 2) return 0;
    uint16_t size = be16(p), ver = be16(p + 2), w = be16(p + 4), h = be16(p + 6), model = be16(p + 20);
    return size >= 0x64E && ver == 1 && w >= 1 && w <= 0x4000 && h >= 1 && h <= 0x4000 && model >= 1000 && model <= 1020;
}

static void parse_record(const uint8_t *p, long off, lfc_record *r) {
    int i, c;
    memset(r, 0, sizeof *r);
    r->file_offset = off;
    r->size_words = be16(p); r->version = be16(p + 2);
    r->width = be16(p + 4); r->height = be16(p + 6);
    for (i = 0; i < 4; i++) r->active[i] = be16(p + 8 + 2 * i);
    r->offs[0] = be16(p + 16); r->offs[1] = be16(p + 18);
    r->model = be16(p + 20); r->res = be16(p + 22); r->mirror = be16(p + 24);
    r->filmtype = be16(p + 26); r->mode = be16(p + 28);
    for (i = 0; i < 3; i++) r->balance[i] = be16(p + 30 + 2 * i);
    for (c = 0; c < 3; c++) for (i = 0; i < 256; i++) r->curve[c][i] = be16(p + 2 * (0x12 + 256 * c + i));
    for (i = 0; i < 3; i++) { r->dpm_int[i] = be16(p + 2 * (0x312 + i)); r->dpm_rep[i] = be16(p + 2 * (0x315 + i)); }
    r->back = be16(p + 2 * 0x318);
}

int lfc_load(const char *path, lfc_file *out, char *err, size_t errlen) {
    FILE *f = fopen(path, "rb");
    uint8_t *buf; long len, o;
    memset(out, 0, sizeof *out);
    if (!f) { snprintf(err, errlen, "cannot open %s", path); return -1; }
    fseek(f, 0, SEEK_END); len = ftell(f); fseek(f, 0, SEEK_SET);
    if (len < 0xAA || len > 1 << 20) { fclose(f); snprintf(err, errlen, "%s: not an LFC file (size %ld)", path, len); return -1; }
    buf = malloc((size_t)len);
    if (!buf || fread(buf, 1, (size_t)len, f) != (size_t)len) { fclose(f); free(buf); snprintf(err, errlen, "%s: read error", path); return -1; }
    fclose(f);
    if (memcmp(buf, "Lasergraphics Film Calibration Table", 36) != 0) { free(buf); snprintf(err, errlen, "%s: missing LFC signature", path); return -1; }
    memcpy(out->title, buf, 36); out->title[36] = 0;
    out->hdr_version = be16(buf + 0x28); out->hdr_model = be16(buf + 0x2C);
    memcpy(out->maker, buf + 0x2E, 32); out->maker[32] = 0;
    memcpy(out->desc, buf + 0x4E, 92); out->desc[92] = 0;
    /* The directory between 0xAA and the first record is not fully understood; records are
     * located by scanning for their signature instead (size>=0x64E, version 1, model code). */
    for (o = 0x40; o + 2 <= len && out->nrec < LFC_MAX_RECORDS; o += 2) {
        if (looks_like_record(buf + o, (size_t)(len - o))) {
            parse_record(buf + o, o, &out->rec[out->nrec++]);
            o += 0x319 * 2 - 2;  /* skip past this record's fixed part */
        }
    }
    free(buf);
    if (out->nrec == 0) { snprintf(err, errlen, "%s: no calibration records found (empty table?)", path); return -1; }
    return 0;
}

const lfc_record *lfc_find_res(const lfc_file *f, int res) {
    int i;
    for (i = 0; i < f->nrec; i++) if (f->rec[i].res == res) return &f->rec[i];
    return NULL;
}
