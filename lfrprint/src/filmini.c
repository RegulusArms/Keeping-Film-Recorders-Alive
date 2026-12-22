#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "filmini.h"
#include "lfc.h"

static char *trim(char *s) { char *e; while (isspace((unsigned char)*s)) s++; e = s + strlen(s); while (e > s && isspace((unsigned char)e[-1])) *--e = 0; return s; }
static void copyfield(char *dst, size_t cap, const char *src) { size_t n = strlen(src); if (n >= cap) n = cap - 1; memcpy(dst, src, n); dst[n] = 0; }

int filmini_load(const char *path, filmini *out, char *err, size_t errlen) {
    FILE *fp = fopen(path, "r"); char line[1024]; filmini_printer *cur = NULL; const char *slash; int i;
    memset(out, 0, sizeof *out);
    if (!fp) { snprintf(err, errlen, "cannot open %s", path); return -1; }
    slash = strrchr(path, '\\'); if (!slash) slash = strrchr(path, '/');
    if (slash) { size_t n = (size_t)(slash - path); if (n >= sizeof out->dir) n = sizeof out->dir - 1; memcpy(out->dir, path, n); out->dir[n] = 0; } else strcpy(out->dir, ".");
    while (fgets(line, sizeof line, fp)) {
        char *s = trim(line);
        if (!*s || *s == ';') continue;
        if (*s == '[') {
            char *e = strchr(s, ']'); if (e) *e = 0;
            if (out->nprinters >= FILMINI_MAX_PRINTERS) { cur = NULL; continue; }
            cur = &out->printer[out->nprinters++]; copyfield(cur->name, sizeof cur->name, trim(s + 1));
            continue;
        }
        if (cur && strncmp(s, "Film", 4) == 0 && isdigit((unsigned char)s[4])) {
            char *eq = strchr(s, '='); char *f[10]; int nf = 0; filmini_film *fm;
            if (!eq || cur->nfilms >= FILMINI_MAX_FILMS) continue;
            s = eq + 1;
            while (nf < 10) { f[nf++] = s; s = strchr(s, ','); if (!s) break; *s++ = 0; }
            if (nf < 3) continue;
            fm = &cur->film[cur->nfilms++]; memset(fm, 0, sizeof *fm);
            copyfield(fm->display, sizeof fm->display, trim(f[0]));
            copyfield(fm->internal, sizeof fm->internal, trim(f[1]));
            copyfield(fm->file, sizeof fm->file, trim(f[2]));
            copyfield(fm->secondary, sizeof fm->secondary, nf > 3 ? trim(f[3]) : fm->file);
            fm->balance[0] = nf > 4 ? atoi(f[4]) : 100; fm->balance[1] = nf > 5 ? atoi(f[5]) : 100; fm->balance[2] = nf > 6 ? atoi(f[6]) : 100;
            fm->gamma = nf > 7 ? atoi(f[7]) : 500; fm->filmtype = nf > 8 ? atoi(f[8]) : 0; fm->can_delete = nf > 9 ? atoi(f[9]) : 0;
            if (fm->balance[0] <= 0) fm->balance[0] = 100; if (fm->balance[1] <= 0) fm->balance[1] = 100; if (fm->balance[2] <= 0) fm->balance[2] = 100;
            if (fm->gamma <= 0) fm->gamma = 500;
        }
    }
    fclose(fp);
    /* learn each section's model code from its tables */
    for (i = 0; i < out->nprinters; i++) {
        int k; filmini_printer *p = &out->printer[i];
        for (k = 0; k < p->nfilms && !p->model; k++) {
            char full[700]; lfc_file lf; char e2[128];
            snprintf(full, sizeof full, "%s/%s", out->dir, p->film[k].file);
            if (lfc_load(full, &lf, e2, sizeof e2) == 0 && lf.nrec > 0) p->model = lf.rec[0].model;
            else {   /* file names in film.ini do not always match the case on disk */
                char *q; for (q = full + strlen(out->dir) + 1; *q; q++) *q = (char)tolower((unsigned char)*q);
                if (lfc_load(full, &lf, e2, sizeof e2) == 0 && lf.nrec > 0) { p->model = lf.rec[0].model; strcpy(p->film[k].file, full + strlen(out->dir) + 1); }
            }
        }
    }
    if (!out->nprinters) { snprintf(err, errlen, "%s has no [printer] sections", path); return -1; }
    return 0;
}

int filmini_find_model(const filmini *f, int model) {
    int i; for (i = 0; i < f->nprinters; i++) if (f->printer[i].model == model) return i;
    return -1;
}
