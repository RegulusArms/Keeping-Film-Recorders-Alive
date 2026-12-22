/* cal.h - film calibration runs: a plan of labelled test frames with varied exposure, colour
 * balance and gamma; after development the frames that look right are fed back and a new film
 * table (.LFC) plus film.ini entry is produced, usable like the factory films. */
#ifndef CAL_H
#define CAL_H
#include <stddef.h>
#include "lfc.h"
#define CAL_MAX_FRAMES 64
typedef struct {
    int  n;                 /* frame number, 1-based, as burned into the frame */
    char stage[4];          /* "EXP", "COL", "GAM" */
    int  balance[3], gamma; /* RasterPlus units, relative to the CAL table */
    char label[96];
} cal_frame;
typedef struct {
    char name[48];          /* short name, used in file names and labels */
    char dir[512];          /* folder holding base, cal_lfc, plan (the lfc folder) */
    char base[64];          /* base table file name, e.g. J35superia_ez.lfc */
    char cal_lfc[64];       /* CAL_<name>.lfc: base with the exposure offset applied */
    char plan_file[64];     /* CAL_<name>.plan */
    char image[512];        /* test image exposed in every frame */
    double stops;           /* exposure offset of the CAL table versus the base (+ = more light) */
    int    center[3];       /* colour centre in balance units (100 = base ratio); baked into the CAL table too */
    int  res;               /* resolution code */
    int  nframes;
    cal_frame frame[CAL_MAX_FRAMES];
} cal_plan;
/* stages: bit 0 exposure ladder (9 frames, half stops), bit 1 colour ring (6 frames, +-25% per
 * channel), bit 2 gamma (4 frames). Writes CAL_<name>.lfc and CAL_<name>.plan into dir. */
int cal_plan_create(const char *dir, const char *base_file, const char *name, double stops, const int center[3], int stages,
                    const char *image, int res, cal_plan *out, char *err, size_t errlen);
int cal_plan_load(const char *path, cal_plan *out, char *err, size_t errlen);
typedef struct {
    double factor[3];       /* total DPM intensity factor per channel versus the base table */
    int    gamma;           /* gamma to bake into the curves */
    int    used_exp, used_col, used_gam;
} cal_result;
/* good: frame numbers; computes the result from the picked frames (geometric means). */
int cal_fit(const cal_plan *p, const int *good, int ngood, cal_result *r, char *err, size_t errlen);
/* Writes dir/out_file (base table with the factors applied and the gamma baked in, description =
 * display_name) and appends a film.ini entry for the recorder section matching the table's model. */
int cal_write_film(const cal_plan *p, const cal_result *r, const char *display_name, const char *out_file,
                   const char *filmini_path, char *err, size_t errlen);
/* Low-level: copy an LFC with per-channel DPM factors and an optional gamma baked into the curves. */
int lfc_write_derived(const char *src, const char *dst, const double factor[3], int gamma, const char *desc, char *err, size_t errlen);
#endif
