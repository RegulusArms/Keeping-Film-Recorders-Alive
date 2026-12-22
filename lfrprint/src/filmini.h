/* filmini.h - reader for RasterPlus' film.ini (which .LFC tables belong to which recorder). */
#ifndef FILMINI_H
#define FILMINI_H
#define FILMINI_MAX_PRINTERS 16
#define FILMINI_MAX_FILMS 64
typedef struct {
    char display[64];      /* "35mm Kodak Elite II 100" */
    char internal[48];     /* "J35_Elite_II_100" */
    char file[64];         /* "J35ELIT2.LFC" */
    char secondary[64];
    int  balance[3];       /* 25..400, nominal 100 */
    int  gamma;            /* 145..7000, nominal 500 (= 0.5) */
    int  filmtype, can_delete;
} filmini_film;
typedef struct {
    char name[64];         /* "Lasergraphics Personal LFR Plus" */
    int  nfilms;
    filmini_film film[FILMINI_MAX_FILMS];
    int  model;            /* recorder model code found in the first readable LFC of the section, 0 if unknown */
} filmini_printer;
typedef struct {
    char dir[512];         /* directory of film.ini; LFC files live next to it */
    int  nprinters;
    filmini_printer printer[FILMINI_MAX_PRINTERS];
} filmini;
int filmini_load(const char *path, filmini *out, char *err, size_t errlen);
/* index of the printer section whose LFC model matches, or -1 */
int filmini_find_model(const filmini *f, int model);
#endif
