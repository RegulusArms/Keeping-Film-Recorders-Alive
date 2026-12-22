#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define strdup _strdup
#endif
#include <math.h>
#include <time.h>
#include <ctype.h>
#include "cal.h"
#include "lut.h"
#include "filmini.h"

static void joinpath(char *out, size_t cap, const char *dir, const char *file) { snprintf(out, cap, "%s%s%s", dir, (dir[0] && dir[strlen(dir) - 1] != '\\' && dir[strlen(dir) - 1] != '/') ? "/" : "", file); }
static void sanitize(char *s) { char *p; for (p = s; *p; p++) if (!isalnum((unsigned char)*p) && *p != '-' && *p != '_') *p = '_'; }

static unsigned char *read_file(const char *path, long *len) {
    FILE *f = fopen(path, "rb"); unsigned char *b; if (!f) return NULL;
    fseek(f, 0, SEEK_END); *len = ftell(f); fseek(f, 0, SEEK_SET);
    b = malloc((size_t)*len + 1); if (b && fread(b, 1, (size_t)*len, f) != (size_t)*len) { free(b); b = NULL; }
    fclose(f); return b;
}
static void put16(unsigned char *p, unsigned v) { p[0] = (unsigned char)(v >> 8); p[1] = (unsigned char)v; }

int lfc_write_derived(const char *src, const char *dst, const double factor[3], int gamma, const char *desc, char *err, size_t errlen) {
    lfc_file lf; unsigned char *b; long len; int i, c, k; FILE *f;
    if (lfc_load(src, &lf, err, errlen) < 0) return -1;
    b = read_file(src, &len); if (!b) { snprintf(err, errlen, "cannot read %s", src); return -1; }
    for (i = 0; i < lf.nrec; i++) {
        const lfc_record *r = &lf.rec[i]; unsigned char *rec = b + r->file_offset; uint16_t lut[3][256];
        for (c = 0; c < 3; c++) {
            double v = r->dpm_int[c] * factor[c] + 0.5; if (v > 65535) v = 65535; if (v < 1) v = 1;
            put16(rec + 2 * (0x312 + c), (unsigned)v);
        }
        if (gamma != 500) {
            lut_build(r, gamma, lut);
            for (c = 0; c < 3; c++) for (k = 0; k < 256; k++) put16(rec + 2 * (0x12 + c * 256 + k), lut[c][k]);
        }
    }
    if (desc && *desc) { memset(b + 0x4E, 0, 92); strncpy((char *)b + 0x4E, desc, 91); }
    f = fopen(dst, "wb"); if (!f) { free(b); snprintf(err, errlen, "cannot write %s", dst); return -1; }
    fwrite(b, 1, (size_t)len, f); fclose(f); free(b);
    return 0;
}

static void add_frame(cal_plan *p, const char *stage, int r, int g, int bl, int gamma) {
    cal_frame *f; if (p->nframes >= CAL_MAX_FRAMES) return;
    f = &p->frame[p->nframes++]; f->n = p->nframes; strcpy(f->stage, stage); f->balance[0] = r; f->balance[1] = g; f->balance[2] = bl; f->gamma = gamma;
    { char nm[48]; strcpy(nm, p->name); snprintf(f->label, sizeof f->label, "#%02d %s bal %d/%d/%d gamma %d  %s", f->n, stage, r, g, bl, gamma, nm); }
}
static int clamp_bal(double v) { int b = (int)(v + 0.5); return b < 25 ? 25 : b > 400 ? 400 : b; }

static int plan_save(const cal_plan *p, char *err, size_t errlen) {
    char path[700]; FILE *f; int i; time_t t = time(NULL); char ts[32];
    joinpath(path, sizeof path, p->dir, p->plan_file);
    f = fopen(path, "w"); if (!f) { snprintf(err, errlen, "cannot write %s", path); return -1; }
    strftime(ts, sizeof ts, "%Y-%m-%d %H:%M", localtime(&t));
    fprintf(f, "# lfrprint calibration plan - every frame is exposed with the CAL table below; the label is burned into the frame\n");
    fprintf(f, "name=%s\nbase=%s\ncal_lfc=%s\nstops=%.3f\ncenter=%d,%d,%d\nres=%d\nimage=%s\ncreated=%s\n", p->name, p->base, p->cal_lfc, p->stops, p->center[0], p->center[1], p->center[2], p->res, p->image, ts);
    for (i = 0; i < p->nframes; i++) fprintf(f, "frame=%d|%s|%d|%d|%d|%d|%s\n", p->frame[i].n, p->frame[i].stage, p->frame[i].balance[0], p->frame[i].balance[1], p->frame[i].balance[2], p->frame[i].gamma, p->frame[i].label);
    fclose(f); return 0;
}

int cal_plan_create(const char *dir, const char *base_file, const char *name, double stops, const int center[3], int stages, const char *image, int res, cal_plan *out, char *err, size_t errlen) {
    char src[700], dst[700], desc[96]; double fct[3]; int k, c;
    memset(out, 0, sizeof *out);
    strncpy(out->name, name, sizeof out->name - 1); sanitize(out->name);
    strncpy(out->dir, dir, sizeof out->dir - 1); strncpy(out->base, base_file, sizeof out->base - 1);
    strncpy(out->image, image, sizeof out->image - 1); out->stops = stops; out->res = res;
    snprintf(out->cal_lfc, sizeof out->cal_lfc, "CAL_%s.lfc", out->name); snprintf(out->plan_file, sizeof out->plan_file, "CAL_%s.plan", out->name);
    joinpath(src, sizeof src, dir, base_file); joinpath(dst, sizeof dst, dir, out->cal_lfc);
    for (c = 0; c < 3; c++) { out->center[c] = (center && center[c] > 0) ? center[c] : 100; fct[c] = pow(2.0, stops) * out->center[c] / 100.0; }
    snprintf(desc, sizeof desc, "CAL %s: %s %+.2f stops, centre %d/%d/%d", out->name, base_file, stops, out->center[0], out->center[1], out->center[2]);
    if (lfc_write_derived(src, dst, fct, 500, desc, err, errlen) < 0) return -1;
    { lfc_file lf; if (lfc_load(dst, &lf, err, errlen) < 0) return -1; if (!lfc_find_res(&lf, res)) { snprintf(err, errlen, "%s has no %s record", base_file, lfc_res_name(res)); return -1; } }
    if (stages & 1) for (k = -4; k <= 4; k++) { int b = clamp_bal(100.0 * pow(2.0, k / 2.0)); add_frame(out, "EXP", b, b, b, 500); }
    if (stages & 2) {
        add_frame(out, "COL", 125, 100, 100, 500); add_frame(out, "COL", 80, 100, 100, 500);
        add_frame(out, "COL", 100, 125, 100, 500); add_frame(out, "COL", 100, 80, 100, 500);
        add_frame(out, "COL", 100, 100, 125, 500); add_frame(out, "COL", 100, 100, 80, 500);
    }
    if (stages & 4) { add_frame(out, "GAM", 100, 100, 100, 350); add_frame(out, "GAM", 100, 100, 100, 420); add_frame(out, "GAM", 100, 100, 100, 600); add_frame(out, "GAM", 100, 100, 100, 720); }
    if (!out->nframes) { snprintf(err, errlen, "no stages selected"); return -1; }
    return plan_save(out, err, errlen);
}

int cal_plan_load(const char *path, cal_plan *out, char *err, size_t errlen) {
    FILE *f = fopen(path, "r"); char line[1024]; const char *slash;
    memset(out, 0, sizeof *out); out->center[0] = out->center[1] = out->center[2] = 100;
    if (!f) { snprintf(err, errlen, "cannot open %s", path); return -1; }
    slash = strrchr(path, '\\'); { const char *s2 = strrchr(path, '/'); if (s2 > slash) slash = s2; }
    if (slash) { size_t n = (size_t)(slash - path); if (n >= sizeof out->dir) n = sizeof out->dir - 1; memcpy(out->dir, path, n); out->dir[n] = 0; strncpy(out->plan_file, slash + 1, sizeof out->plan_file - 1); } else { strcpy(out->dir, "."); strncpy(out->plan_file, path, sizeof out->plan_file - 1); }
    while (fgets(line, sizeof line, f)) {
        char *v; line[strcspn(line, "\r\n")] = 0;
        if (line[0] == '#' || !(v = strchr(line, '='))) continue; *v++ = 0;
        if (!strcmp(line, "name")) strncpy(out->name, v, sizeof out->name - 1);
        else if (!strcmp(line, "base")) strncpy(out->base, v, sizeof out->base - 1);
        else if (!strcmp(line, "cal_lfc")) strncpy(out->cal_lfc, v, sizeof out->cal_lfc - 1);
        else if (!strcmp(line, "stops")) out->stops = atof(v);
        else if (!strcmp(line, "center")) sscanf(v, "%d,%d,%d", &out->center[0], &out->center[1], &out->center[2]);
        else if (!strcmp(line, "res")) out->res = atoi(v);
        else if (!strcmp(line, "image")) strncpy(out->image, v, sizeof out->image - 1);
        else if (!strcmp(line, "frame") && out->nframes < CAL_MAX_FRAMES) {
            cal_frame *fr = &out->frame[out->nframes]; char *fld[7]; int nf = 0; char *s = v;
            while (nf < 7) { fld[nf++] = s; s = strchr(s, '|'); if (!s) break; *s++ = 0; }
            if (nf < 6) continue;
            fr->n = atoi(fld[0]); strncpy(fr->stage, fld[1], 3); fr->balance[0] = atoi(fld[2]); fr->balance[1] = atoi(fld[3]); fr->balance[2] = atoi(fld[4]); fr->gamma = atoi(fld[5]);
            if (nf > 6) strncpy(fr->label, fld[6], sizeof fr->label - 1); else snprintf(fr->label, sizeof fr->label, "#%02d", fr->n);
            out->nframes++;
        }
    }
    fclose(f);
    if (!out->nframes || !out->cal_lfc[0]) { snprintf(err, errlen, "%s is not a calibration plan", path); return -1; }
    return 0;
}

int cal_fit(const cal_plan *p, const int *good, int ngood, cal_result *r, char *err, size_t errlen) {
    double lnE = 0, lnR[3] = { 0, 0, 0 }, gsum = 0; int nE = 0, nC = 0, nG = 0, i, k, c;
    memset(r, 0, sizeof *r);
    for (i = 0; i < ngood; i++) {
        const cal_frame *f = NULL; double gm, lb[3];
        for (k = 0; k < p->nframes; k++) if (p->frame[k].n == good[i]) f = &p->frame[k];
        if (!f) { snprintf(err, errlen, "frame %d is not in the plan (1..%d)", good[i], p->nframes); return -1; }
        for (c = 0; c < 3; c++) lb[c] = log(f->balance[c] / 100.0);
        gm = (lb[0] + lb[1] + lb[2]) / 3;
        if (!strcmp(f->stage, "EXP")) { lnE += gm; nE++; }
        else if (!strcmp(f->stage, "COL")) { for (c = 0; c < 3; c++) lnR[c] += lb[c] - gm; nC++; }
        else if (!strcmp(f->stage, "GAM")) { gsum += f->gamma; nG++; }
    }
    if (!ngood) { snprintf(err, errlen, "no frames given"); return -1; }
    lnE = nE ? lnE / nE : 0;
    for (c = 0; c < 3; c++) r->factor[c] = pow(2.0, p->stops) * (p->center[c] > 0 ? p->center[c] : 100) / 100.0 * exp(lnE) * exp(nC ? lnR[c] / nC : 0);
    r->gamma = nG ? (int)(gsum / nG + 0.5) : 500;
    r->used_exp = nE; r->used_col = nC; r->used_gam = nG;
    return 0;
}

int cal_write_film(const cal_plan *p, const cal_result *r, const char *display_name, const char *out_file, const char *filmini_path, char *err, size_t errlen) {
    char src[700], dst[700], desc[96], internal[48], bak[700], line[1024], newline[400]; lfc_file lf; filmini fi; int sec, i;
    FILE *in, *out; char **lines = NULL; int nlines = 0, cap = 0, hdr = -1, numfilms_line = -1, last_film_line = -1, in_sec = 0;
    joinpath(src, sizeof src, p->dir, p->base); joinpath(dst, sizeof dst, p->dir, out_file);
    snprintf(desc, sizeof desc, "%s", display_name);
    if (lfc_write_derived(src, dst, r->factor, r->gamma, desc, err, errlen) < 0) return -1;
    if (lfc_load(dst, &lf, err, errlen) < 0) return -1;
    /* film.ini entry */
    if (filmini_load(filmini_path, &fi, err, errlen) < 0) return -1;
    sec = filmini_find_model(&fi, lf.rec[0].model);
    if (sec < 0) { snprintf(err, errlen, "film.ini has no section for model %u", lf.rec[0].model); return -1; }
    for (i = 0; i < fi.printer[sec].nfilms; i++) if (!strcmp(fi.printer[sec].film[i].display, display_name)) { snprintf(err, errlen, "film.ini already has a film called \"%s\"", display_name); return -1; }
    strncpy(internal, display_name, sizeof internal - 1); internal[sizeof internal - 1] = 0; sanitize(internal);
    in = fopen(filmini_path, "r"); if (!in) { snprintf(err, errlen, "cannot read %s", filmini_path); return -1; }
    while (fgets(line, sizeof line, in)) {
        if (nlines == cap) { cap = cap ? cap * 2 : 256; lines = realloc(lines, sizeof(char *) * cap); }
        lines[nlines] = strdup(line);
        if (line[0] == '[') { char sect[128]; const char *e = strchr(line, ']'); size_t n = e ? (size_t)(e - line - 1) : 0; if (n >= sizeof sect) n = sizeof sect - 1; memcpy(sect, line + 1, n); sect[n] = 0; in_sec = !strcmp(sect, fi.printer[sec].name); if (in_sec) hdr = nlines; }
        else if (in_sec && !strncmp(line, "NumFilms=", 9)) numfilms_line = nlines;
        else if (in_sec && !strncmp(line, "Film", 4) && isdigit((unsigned char)line[4])) last_film_line = nlines;
        nlines++;
    }
    fclose(in);
    if (hdr < 0 || numfilms_line < 0) { snprintf(err, errlen, "cannot find section [%s] in film.ini", fi.printer[sec].name); return -1; }
    snprintf(bak, sizeof bak, "%s.bak", filmini_path); remove(bak); rename(filmini_path, bak);
    out = fopen(filmini_path, "w"); if (!out) { rename(bak, filmini_path); snprintf(err, errlen, "cannot write %s", filmini_path); return -1; }
    snprintf(newline, sizeof newline, "Film%d=%s,%s,%s,%s,100,100,100,500,0,1\n", fi.printer[sec].nfilms, display_name, internal, out_file, out_file);
    for (i = 0; i < nlines; i++) {
        if (i == numfilms_line) fprintf(out, "NumFilms=%d\n", fi.printer[sec].nfilms + 1);
        else { fputs(lines[i], out); if (lines[i][0] && lines[i][strlen(lines[i]) - 1] != '\n') fputc('\n', out); }
        if (i == (last_film_line >= 0 ? last_film_line : numfilms_line)) fputs(newline, out);
        free(lines[i]);
    }
    free(lines); fclose(out);
    return 0;
}
