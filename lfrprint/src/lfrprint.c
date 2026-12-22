/* lfrprint - command-line print program for Lasergraphics LFR film recorders.
 *
 *   lfrprint scan [--port N]                      list SCSI devices on \\.\SCSI<N>: (default: ports 0-7)
 *   lfrprint identify [--port N --target N]       talk to the recorder, show firmware/model/capabilities
 *   lfrprint lfcinfo FILE.LFC                     show a film calibration table
 *   lfrprint print IMAGE --lfc FILE.LFC [options] expose one frame
 *
 * print options:
 *   --port N --target N --path N --lun N   SCSI address (default port 2, target 4, path 0, lun 0)
 *   --res 2k|4k|8k|16k                     resolution (default: 4k if the LFC has it, else the first record)
 *   --mirror 0|1                           variable 0x07 (default 1, what RasterPlus sends)
 *   --fit | --fill | --stretch             how to map the image onto the frame (default --fit = letterbox)
 *   --rotate auto|0|90|180|270             (default auto: portrait images are turned to fit the frame)
 *   --balance R,G,B                        colour balance 25..400 each, 100 = film default (RasterPlus units)
 *   --gamma G                              gamma 145..7000, 500 = film default (RasterPlus units; value/1000)
 *   --image-gamma G                        extra plain gamma on the image data (default 1.0 = none)
 *   --copies N                             expose the frame N times
 *   --trace FILE                           write all SCSI traffic in scsilog format
 *   --sim PREFIX                           do not touch hardware: simulate, raster to PREFIX-passN.bin
 *   --save-ppm FILE                        save the resampled frame as PPM for checking
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include "lfr_dev.h"
#include "lfr_proto.h"
#include "lfc.h"
#include "image.h"
#include "lut.h"
#include "label.h"
#include "cal.h"
#include "version.h"

static void usage(void) {
    fputs("lfrprint " KFRA_VERSION " (KFRA - Keeping Film Recorders Alive)\n"
          "usage: lfrprint scan [--port N]\n"
          "       lfrprint identify [--port N] [--target N]\n"
          "       lfrprint lfcinfo FILE.LFC\n"
          "       lfrprint print IMAGE --lfc FILE.LFC [--res 2k|4k|8k|16k] [--port N] [--target N]\n"
          "                [--mirror 0|1] [--fit|--fill|--stretch] [--rotate auto|0|90|180|270]\n"
          "                [--balance R,G,B] [--gamma 145..7000] [--image-gamma G] [--copies N] [--label TEXT]\n"
          "                [--trace FILE] [--sim PREFIX] [--save-ppm FILE]\n"
          "       lfrprint cal plan --lfc lfc\\BASE.LFC --name NAME [--stops S] [--center R,G,B] [--stages exp,col,gam] [--res 4k] IMAGE\n"
          "       lfrprint cal print lfc\\CAL_NAME.plan [--port N --target N] [--trace FILE] [--sim PREFIX]\n"
          "       lfrprint cal fit lfc\\CAL_NAME.plan --good 4,13,19 --name \"Display name\" [--out-file FILE.lfc] [--filmini lfc\\film.ini]\n"
          "       lfrprint version\n", stderr);
}

typedef struct {
    int port, path, target, lun, res, mirror, fit, rotate_auto, rotate_deg, copies, balance[3], gamma;
    double image_gamma, stops; int center[3]; const char *lfc, *trace, *sim, *ppm, *image, *label, *name, *good, *out_file, *stages, *filmini;
} opts;

static int parse_res(const char *s) {
    if (!strcmp(s, "2k") || !strcmp(s, "2K") || !strcmp(s, "0")) return 0;
    if (!strcmp(s, "4k") || !strcmp(s, "4K") || !strcmp(s, "1")) return 1;
    if (!strcmp(s, "8k") || !strcmp(s, "8K") || !strcmp(s, "2")) return 2;
    if (!strcmp(s, "16k") || !strcmp(s, "16K") || !strcmp(s, "3")) return 3;
    return -1;
}

static int parse_opts(int argc, char **argv, opts *o) {
    int i;
    memset(o, 0, sizeof *o);
    o->port = 2; o->target = 4; o->res = -1; o->mirror = 1; o->fit = FIT_LETTERBOX; o->rotate_auto = 1; o->copies = 1; o->image_gamma = 1.0; o->balance[0] = o->balance[1] = o->balance[2] = 100; o->gamma = 500; o->center[0] = o->center[1] = o->center[2] = 100;
    for (i = 0; i < argc; i++) {
        const char *a = argv[i], *v = (i + 1 < argc) ? argv[i + 1] : NULL;
#define NEED if (!v) { fprintf(stderr, "%s needs a value\n", a); return -1; } else i++
        if (!strcmp(a, "--port")) { NEED; o->port = atoi(v); }
        else if (!strcmp(a, "--target")) { NEED; o->target = atoi(v); }
        else if (!strcmp(a, "--path")) { NEED; o->path = atoi(v); }
        else if (!strcmp(a, "--lun")) { NEED; o->lun = atoi(v); }
        else if (!strcmp(a, "--res")) { NEED; o->res = parse_res(v); if (o->res < 0) { fprintf(stderr, "bad --res %s\n", v); return -1; } }
        else if (!strcmp(a, "--mirror")) { NEED; o->mirror = atoi(v) ? 1 : 0; }
        else if (!strcmp(a, "--fit")) o->fit = FIT_LETTERBOX;
        else if (!strcmp(a, "--fill")) o->fit = FIT_FILL;
        else if (!strcmp(a, "--stretch")) o->fit = FIT_STRETCH;
        else if (!strcmp(a, "--rotate")) { NEED; if (!strcmp(v, "auto")) o->rotate_auto = 1; else { o->rotate_auto = 0; o->rotate_deg = atoi(v) % 360; if (o->rotate_deg % 90) { fprintf(stderr, "bad --rotate\n"); return -1; } } }
        else if (!strcmp(a, "--image-gamma")) { NEED; o->image_gamma = atof(v); if (o->image_gamma <= 0.1 || o->image_gamma > 10) { fprintf(stderr, "bad --image-gamma\n"); return -1; } }
        else if (!strcmp(a, "--gamma")) { NEED; o->gamma = atoi(v); if (o->gamma < 145 || o->gamma > 7000) { fprintf(stderr, "bad --gamma (145..7000, 500 = film default)\n"); return -1; } }
        else if (!strcmp(a, "--balance")) { NEED; if (sscanf(v, "%d,%d,%d", &o->balance[0], &o->balance[1], &o->balance[2]) != 3 || o->balance[0] < 25 || o->balance[0] > 400 || o->balance[1] < 25 || o->balance[1] > 400 || o->balance[2] < 25 || o->balance[2] > 400) { fprintf(stderr, "bad --balance (R,G,B each 25..400, 100 = film default)\n"); return -1; } }
        else if (!strcmp(a, "--copies")) { NEED; o->copies = atoi(v); if (o->copies < 1) o->copies = 1; }
        else if (!strcmp(a, "--lfc")) { NEED; o->lfc = v; }
        else if (!strcmp(a, "--label")) { NEED; o->label = v; }
        else if (!strcmp(a, "--name")) { NEED; o->name = v; }
        else if (!strcmp(a, "--good")) { NEED; o->good = v; }
        else if (!strcmp(a, "--out-file")) { NEED; o->out_file = v; }
        else if (!strcmp(a, "--stages")) { NEED; o->stages = v; }
        else if (!strcmp(a, "--filmini")) { NEED; o->filmini = v; }
        else if (!strcmp(a, "--stops")) { NEED; o->stops = atof(v); }
        else if (!strcmp(a, "--center")) { NEED; if (sscanf(v, "%d,%d,%d", &o->center[0], &o->center[1], &o->center[2]) != 3) { fprintf(stderr, "bad --center (R,G,B in balance units, 100 = base)\n"); return -1; } }
        else if (!strcmp(a, "--trace")) { NEED; o->trace = v; }
        else if (!strcmp(a, "--sim")) { NEED; o->sim = v; }
        else if (!strcmp(a, "--save-ppm")) { NEED; o->ppm = v; }
        else if (a[0] == '-') { fprintf(stderr, "unknown option %s\n", a); return -1; }
        else if (!o->image) o->image = a;
        else { fprintf(stderr, "unexpected argument %s\n", a); return -1; }
#undef NEED
    }
    return 0;
}

static lfr_dev *open_dev(const opts *o, FILE **tracef) {
    char err[256]; lfr_dev *d;
    *tracef = NULL;
    if (o->sim) d = lfr_open_sim(o->sim, err, sizeof err);
    else d = lfr_open_passthrough(o->port, o->path, o->target, o->lun, err, sizeof err);
    if (!d) { fprintf(stderr, "error: %s\n", err); return NULL; }
    if (o->trace) { *tracef = fopen(o->trace, "w"); if (!*tracef) fprintf(stderr, "warning: cannot write trace %s\n", o->trace); else { fprintf(*tracef, "[       0 ms p0] === lfrprint trace ===\n"); lfr_set_trace(d, *tracef); } }
    return d;
}

static int cmd_scan(const opts *o, int port_given) {
    int port, t, found = 0, first = port_given ? o->port : 0, last = port_given ? o->port : 7;
    for (port = first; port <= last; port++) {
        char err[256]; lfr_dev *d = lfr_open_passthrough(port, o->path, 0, 0, err, sizeof err);
        int ioctl_errs = 0; char first_err[256] = "";
        if (!d) { if (port_given || !strstr(err, "error 2 ")) printf("port %d: %s\n", port, err); continue; }
        lfr_close(d);
        printf("port %d: open OK, probing targets 0-15 ...\n", port);
        for (t = 0; t < 16; t++) {
            char vendor[9], product[17], rev[5];
            d = lfr_open_passthrough(port, o->path, t, 0, err, sizeof err);
            if (!d) { printf("port %d target %d: %s\n", port, t, err); break; }
            if (lfr_std_inquiry(d, vendor, product, rev) == 0) {
                printf("port %d target %2d: %s %s %s%s\n", port, t, vendor, product, rev, strncmp(vendor, "LASERGR", 7) == 0 ? "   <-- film recorder" : "");
                found++;
            } else if (lfr_last_error(d)[0]) {
                ioctl_errs++; if (!first_err[0]) strncpy(first_err, lfr_last_error(d), sizeof first_err - 1);
            }
            lfr_close(d);
        }
        if (ioctl_errs) printf("port %d: %d target(s) failed with: %s\n", port, ioctl_errs, first_err);
    }
    if (!found) printf("no SCSI devices answered. Check: adapter present in Device Manager, logged on as Administrator,\n"
                       "RasterPlus/WinRascol closed, recorder powered on. Try: lfrprint identify --port 2 --target 4\n");
    return 0;
}

static int cmd_identify(const opts *o) {
    FILE *tf; lfr_dev *d = open_dev(o, &tf); lfr_info info; char err[256]; uint32_t v;
    if (!d) return 1;
    if (lfr_open_recorder(d, &info, err, sizeof err) < 0) { fprintf(stderr, "error: %s\n", err); lfr_close(d); return 1; }
    printf("identity:      %s\n", info.identity);
    printf("firmware:      %s\n", info.version);
    printf("model code:    %lu%s\n", (unsigned long)info.model, info.model == 1008 ? " (Personal LFR Plus, LFC prefix J)" : "");
    printf("capabilities:  0x%04lx\n", (unsigned long)info.capabilities);
    printf("RLE/LUT:       %lu\n", (unsigned long)info.rle_capable);
    printf("repetitions:   %lu\n", (unsigned long)info.repetitions);
    printf("supported:     %s (variable 0x27 = %lu)\n", info.fault ? "NO - recorder reports it is unsupported" : "yes", (unsigned long)info.fault);
    if (lfr_get_var32(d, 0x00, &v, err, sizeof err) == 0) printf("status:        %lu (%s)\n", (unsigned long)v, lfr_status_text(v));
    if (lfr_free_space(d, &v, err, sizeof err) == 0) printf("buffer free:   %lu bytes\n", (unsigned long)v);
    if (lfr_release(d, err, sizeof err) < 0) fprintf(stderr, "warning: %s\n", err);
    lfr_close(d); if (tf) fclose(tf);
    return 0;
}

static void print_record(const lfc_record *r) {
    printf("  record @0x%lx: %s %ux%u active (%u,%u)-(%u,%u) model %u mirror %u filmtype %u mode %u balance %u/%u/%u\n",
           r->file_offset, lfc_res_name(r->res), r->width, r->height, r->active[0], r->active[1], r->active[2], r->active[3],
           r->model, r->mirror, r->filmtype, r->mode, r->balance[0], r->balance[1], r->balance[2]);
    printf("    DPM intensity %u/%u/%u repetitions %u/%u/%u back %u, film gamma %.3f\n", r->dpm_int[0], r->dpm_int[1], r->dpm_int[2], r->dpm_rep[0], r->dpm_rep[1], r->dpm_rep[2], r->back, r->offs[1] / 256.0);
    printf("    curves (0,64,128,192,255): R %u %u %u %u %u  G %u %u %u %u %u  B %u %u %u %u %u\n",
           r->curve[0][0], r->curve[0][64], r->curve[0][128], r->curve[0][192], r->curve[0][255],
           r->curve[1][0], r->curve[1][64], r->curve[1][128], r->curve[1][192], r->curve[1][255],
           r->curve[2][0], r->curve[2][64], r->curve[2][128], r->curve[2][192], r->curve[2][255]);
}

static int cmd_lfcinfo(const char *path) {
    lfc_file f; char err[256]; int i;
    if (lfc_load(path, &f, err, sizeof err) < 0) { fprintf(stderr, "error: %s\n", err); return 1; }
    printf("%s\n  %s / %s (header model %u, version %u), %d resolution record(s)\n", path, f.maker, f.desc, f.hdr_model, f.hdr_version, f.nrec);
    for (i = 0; i < f.nrec; i++) print_record(&f.rec[i]);
    return 0;
}

static void progress(void *ctx, int pass, int done, int total, uint32_t bytes) {
    static const char *names[] = { "red", "green", "blue" }; static int last_pct = -1; (void)ctx;
    int pct = total ? done * 100 / total : 100;
    if (pct == last_pct && done != total) return;          /* one line per percent, so logs stay readable */
    last_pct = pct;
    fprintf(stderr, "\r  %-5s pass: %3d%%  %5d/%d lines, %lu KB sent   ", names[pass], pct, done, total, (unsigned long)(bytes / 1024));
    if (done == total) { fputc('\n', stderr); last_pct = -1; }
}

static int cmd_print(const opts *o) {
    lfc_file f; const lfc_record *rec; char err[256]; rgb_planes planes; int sw, sh, res, copy;
    FILE *tf; lfr_dev *d; lfr_info info; lfr_job job; uint32_t t0; uint16_t lut[3][256];
    if (!o->image) { fprintf(stderr, "error: no image given\n"); return 1; }
    if (!o->lfc) { fprintf(stderr, "error: --lfc FILE.LFC is required (film calibration table)\n"); return 1; }
    if (lfc_load(o->lfc, &f, err, sizeof err) < 0) { fprintf(stderr, "error: %s\n", err); return 1; }
    res = o->res;
    if (res < 0) res = lfc_find_res(&f, 1) ? 1 : f.rec[0].res;
    rec = lfc_find_res(&f, res);
    if (!rec) { fprintf(stderr, "error: %s has no %s record (it has:", o->lfc, lfc_res_name(res)); { int i; for (i = 0; i < f.nrec; i++) fprintf(stderr, " %s", lfc_res_name(f.rec[i].res)); } fputs(")\n", stderr); return 1; }
    printf("film:     %s (%s)\n", f.desc, o->lfc);
    printf("frame:    %s, %ux%u, model %u\n", lfc_res_name(res), rec->width, rec->height, rec->model);
    if (image_load_to_planes(o->image, rec->width, rec->height, o->fit, o->rotate_auto, o->rotate_deg, o->image_gamma, &planes, &sw, &sh, err, sizeof err) < 0) { fprintf(stderr, "error: %s\n", err); return 1; }
    printf("image:    %s, %dx%d -> %dx%d (%s)\n", o->image, sw, sh, planes.w, planes.h, o->fit == FIT_LETTERBOX ? "fit" : o->fit == FIT_FILL ? "fill" : "stretch");
    if (o->label) label_draw(&planes, o->label);
    if (o->ppm) { if (planes_write_ppm(&planes, o->ppm) == 0) printf("saved:    %s\n", o->ppm); else fprintf(stderr, "warning: cannot write %s\n", o->ppm); }
    d = open_dev(o, &tf);
    if (!d) { planes_free(&planes); return 1; }
    if (lfr_open_recorder(d, &info, err, sizeof err) < 0) { fprintf(stderr, "error: %s\n", err); lfr_close(d); planes_free(&planes); return 1; }
    printf("recorder: %s, model %lu, capabilities 0x%lx\n", info.version, (unsigned long)info.model, (unsigned long)info.capabilities);
    if (info.fault) { fprintf(stderr, "error: the recorder says it is not supported by this driver (variable 0x27 = %lu)\n", (unsigned long)info.fault); lfr_release(d, err, sizeof err); lfr_close(d); planes_free(&planes); return 1; }
    if (info.model != rec->model) fprintf(stderr, "warning: LFC record is for model %u but the recorder reports %lu\n", rec->model, (unsigned long)info.model);
    memset(&job, 0, sizeof job);
    job.width = planes.w; job.height = planes.h; job.plane[0] = planes.plane[0]; job.plane[1] = planes.plane[1]; job.plane[2] = planes.plane[2];
    job.rec = rec; job.res = res; job.mirror = o->mirror; job.exp_time = 0; job.block_target = 16384; job.progress = progress;
    lut_build(rec, o->gamma, lut); job.lut = lut; job.balance[0] = o->balance[0]; job.balance[1] = o->balance[1]; job.balance[2] = o->balance[2];
    printf("quality:  balance %d/%d/%d, gamma %d%s\n", o->balance[0], o->balance[1], o->balance[2], o->gamma, (o->gamma == 500 && o->balance[0] == 100 && o->balance[1] == 100 && o->balance[2] == 100) ? " (film defaults)" : "");
    for (copy = 0; copy < o->copies; copy++) {
        t0 = lfr_now_ms();
        printf("exposing frame %d of %d\n", copy + 1, o->copies);
        if (lfr_expose(d, &job, err, sizeof err) < 0) {
            fprintf(stderr, "\nerror: %s\n", err);
            lfr_release(d, err, sizeof err); lfr_close(d); planes_free(&planes); if (tf) fclose(tf);
            return 1;
        }
        printf("frame done in %lu s\n", (unsigned long)((lfr_now_ms() - t0) / 1000));
    }
    if (lfr_release(d, err, sizeof err) < 0) fprintf(stderr, "warning: %s\n", err);
    lfr_close(d); planes_free(&planes); if (tf) fclose(tf);
    return 0;
}

/* ---------- calibration ---------- */
static void dirname_of(const char *path, char *out, size_t cap) {
    const char *s = strrchr(path, '\\'), *s2 = strrchr(path, '/'); size_t n;
    if (s2 > s) s = s2;
    if (!s) { strncpy(out, ".", cap); return; }
    n = (size_t)(s - path); if (n >= cap) n = cap - 1; memcpy(out, path, n); out[n] = 0;
}
static int cmd_cal_plan(const opts *o) {
    cal_plan p; char err[256], dir[512]; const char *base; int stages = 7, i, res;
    if (!o->lfc || !o->name) { fprintf(stderr, "error: cal plan needs --lfc BASE.LFC and --name NAME\n"); return 2; }
    if (!o->image) { fprintf(stderr, "error: cal plan needs the test image (testimages\\30_evaluation_chart.png)\n"); return 2; }
    if (o->stages) { stages = 0; if (strstr(o->stages, "exp")) stages |= 1; if (strstr(o->stages, "col")) stages |= 2; if (strstr(o->stages, "gam")) stages |= 4; }
    dirname_of(o->lfc, dir, sizeof dir); base = strrchr(o->lfc, '\\'); { const char *b2 = strrchr(o->lfc, '/'); if (b2 > base) base = b2; } base = base ? base + 1 : o->lfc;
    res = o->res < 0 ? 1 : o->res;
    if (cal_plan_create(dir, base, o->name, o->stops, o->center, stages, o->image, res, &p, err, sizeof err) < 0) { fprintf(stderr, "error: %s\n", err); return 1; }
    printf("plan:     %s\\%s  (%d frames)\n", p.dir, p.plan_file, p.nframes);
    printf("table:    %s\\%s = %s %+.2f stops, colour centre %d/%d/%d\n", p.dir, p.cal_lfc, p.base, p.stops, p.center[0], p.center[1], p.center[2]);
    printf("image:    %s, %s\n", p.image, lfc_res_name(p.res));
    for (i = 0; i < p.nframes; i++) printf("  %s\n", p.frame[i].label);
    printf("Expose with: lfrprint cal print %s\\%s --port P --target T   (or the GUI's Calibration window)\n", p.dir, p.plan_file);
    return 0;
}
static int cmd_cal_print(const opts *o) {
    cal_plan p; char err[256], lfcpath[700]; lfc_file lf; const lfc_record *rec; rgb_planes planes, work; int sw, sh, i, c; FILE *tf; lfr_dev *d; lfr_info info; lfr_job job; uint16_t lut[3][256];
    if (!o->image) { fprintf(stderr, "error: cal print needs the plan file\n"); return 2; }
    if (cal_plan_load(o->image, &p, err, sizeof err) < 0) { fprintf(stderr, "error: %s\n", err); return 1; }
    snprintf(lfcpath, sizeof lfcpath, "%s/%s", p.dir, p.cal_lfc);
    if (lfc_load(lfcpath, &lf, err, sizeof err) < 0) { fprintf(stderr, "error: %s\n", err); return 1; }
    rec = lfc_find_res(&lf, p.res); if (!rec) { fprintf(stderr, "error: %s has no %s record\n", p.cal_lfc, lfc_res_name(p.res)); return 1; }
    if (image_load_to_planes(p.image, rec->width, rec->height, FIT_LETTERBOX, 1, 0, 1.0, &planes, &sw, &sh, err, sizeof err) < 0) { fprintf(stderr, "error: %s\n", err); return 1; }
    printf("plan %s: %d frames, %s, %s %+.2f stops\n", p.name, p.nframes, lfc_res_name(p.res), p.base, p.stops);
    d = open_dev(o, &tf); if (!d) { planes_free(&planes); return 1; }
    if (lfr_open_recorder(d, &info, err, sizeof err) < 0) { fprintf(stderr, "error: %s\n", err); lfr_close(d); planes_free(&planes); return 1; }
    if (info.fault) { fprintf(stderr, "error: the recorder says it is not supported (variable 0x27 = %lu)\n", (unsigned long)info.fault); lfr_release(d, err, sizeof err); lfr_close(d); planes_free(&planes); return 1; }
    work.w = planes.w; work.h = planes.h; for (c = 0; c < 3; c++) work.plane[c] = malloc((size_t)planes.w * planes.h);
    for (i = 0; i < p.nframes; i++) {
        const cal_frame *f = &p.frame[i]; uint32_t t0 = lfr_now_ms();
        for (c = 0; c < 3; c++) memcpy(work.plane[c], planes.plane[c], (size_t)planes.w * planes.h);
        label_draw(&work, f->label);
        memset(&job, 0, sizeof job);
        job.width = work.w; job.height = work.h; for (c = 0; c < 3; c++) { job.plane[c] = work.plane[c]; job.balance[c] = f->balance[c]; }
        job.rec = rec; job.res = p.res; job.mirror = o->mirror; job.block_target = 16384; job.progress = progress;
        lut_build(rec, f->gamma, lut); job.lut = lut;
        printf("frame %d of %d: %s\n", i + 1, p.nframes, f->label);
        if (lfr_expose(d, &job, err, sizeof err) < 0) { fprintf(stderr, "\nerror: %s\n", err); lfr_release(d, err, sizeof err); lfr_close(d); planes_free(&planes); planes_free(&work); if (tf) fclose(tf); return 1; }
        printf("  done in %lu s\n", (unsigned long)((lfr_now_ms() - t0) / 1000));
    }
    if (lfr_release(d, err, sizeof err) < 0) fprintf(stderr, "warning: %s\n", err);
    lfr_close(d); planes_free(&planes); planes_free(&work); if (tf) fclose(tf);
    printf("all %d frames exposed. After development: lfrprint cal fit %s\\%s --good N,N,... --name \"Film name\"\n", p.nframes, p.dir, p.plan_file);
    return 0;
}
static int cmd_cal_fit(const opts *o) {
    cal_plan p; cal_result r; char err[256], ini[700], outfile[64], tmp[256]; int good[64], n = 0; const char *s;
    if (!o->image || !o->good || !o->name) { fprintf(stderr, "error: cal fit needs the plan file, --good N,N,... and --name \"Display name\"\n"); return 2; }
    if (cal_plan_load(o->image, &p, err, sizeof err) < 0) { fprintf(stderr, "error: %s\n", err); return 1; }
    for (s = o->good; *s && n < 64; ) { char *e; long v = strtol(s, &e, 10); if (e == s) { s++; continue; } good[n++] = (int)v; s = e; }
    if (cal_fit(&p, good, n, &r, err, sizeof err) < 0) { fprintf(stderr, "error: %s\n", err); return 1; }
    if (o->out_file) strncpy(outfile, o->out_file, sizeof outfile - 1), outfile[sizeof outfile - 1] = 0;
    else { strncpy(tmp, o->name, sizeof tmp - 1); tmp[sizeof tmp - 1] = 0; { char *q; for (q = tmp; *q; q++) if (!isalnum((unsigned char)*q)) *q = '_'; } snprintf(outfile, sizeof outfile, "J35cal_%.40s.lfc", tmp); }
    if (o->filmini) strncpy(ini, o->filmini, sizeof ini - 1), ini[sizeof ini - 1] = 0; else snprintf(ini, sizeof ini, "%s/film.ini", p.dir);
    printf("picked frames: %d (exposure %d, colour %d, gamma %d)\n", n, r.used_exp, r.used_col, r.used_gam);
    printf("result:   DPM intensity x %.3f / %.3f / %.3f versus %s (%+.2f / %+.2f / %+.2f stops), gamma %d baked in\n", r.factor[0], r.factor[1], r.factor[2], p.base, log(r.factor[0]) / log(2), log(r.factor[1]) / log(2), log(r.factor[2]) / log(2), r.gamma);
    if (cal_write_film(&p, &r, o->name, outfile, ini, err, sizeof err) < 0) { fprintf(stderr, "error: %s\n", err); return 1; }
    printf("written:  %s\\%s\n", p.dir, outfile);
    printf("%s: \"%s\" added (previous copy saved with .bak). It appears in the Film list next time the program starts.\n", ini, o->name);
    return 0;
}

int main(int argc, char **argv) {
    opts o;
    if (argc < 2) { usage(); return 2; }
    if (!strcmp(argv[1], "version") || !strcmp(argv[1], "--version")) { printf("lfrprint %s\n", KFRA_VERSION); return 0; }
    if (!strcmp(argv[1], "lfcinfo")) { if (argc < 3) { usage(); return 2; } return cmd_lfcinfo(argv[2]); }
    if (!strcmp(argv[1], "cal")) {
        if (argc < 3 || parse_opts(argc - 3, argv + 3, &o) < 0) { usage(); return 2; }
        if (!strcmp(argv[2], "plan")) return cmd_cal_plan(&o);
        if (!strcmp(argv[2], "print")) return cmd_cal_print(&o);
        if (!strcmp(argv[2], "fit")) return cmd_cal_fit(&o);
        usage(); return 2;
    }
    if (parse_opts(argc - 2, argv + 2, &o) < 0) { usage(); return 2; }
    if (!strcmp(argv[1], "scan")) { int i, given = 0; for (i = 2; i < argc; i++) if (!strcmp(argv[i], "--port")) given = 1; return cmd_scan(&o, given); }
    if (!strcmp(argv[1], "identify")) return cmd_identify(&o);
    if (!strcmp(argv[1], "print")) return cmd_print(&o);

    usage(); return 2;
}
