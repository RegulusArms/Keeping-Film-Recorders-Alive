#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#include "../third_party/stb_image.h"
#include "image.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

/* separable triangle-filter resample of one interleaved RGB image region */
typedef struct { int n; int *idx; float *wt; } taps;
static taps make_taps(int in_len, double in_start, double in_end, int out_len) {
    taps t; double scale = (in_end - in_start) / out_len;          /* source pixels per output pixel */
    double support = scale > 1.0 ? scale : 1.0;                    /* widen the filter when shrinking */
    int maxn = (int)(2 * support) + 3, o, k;
    t.n = maxn; t.idx = malloc(sizeof(int) * (size_t)maxn * out_len); t.wt = malloc(sizeof(float) * (size_t)maxn * out_len);
    for (o = 0; o < out_len; o++) {
        double c = in_start + (o + 0.5) * scale, sum = 0;
        int lo = (int)floor(c - support), hi = (int)ceil(c + support);
        for (k = 0; k < maxn; k++) {
            int s = lo + k; double w = 0;
            if (s <= hi) { double x = fabs((s + 0.5 - c) / support); w = x < 1.0 ? 1.0 - x : 0.0; }
            if (s < 0) s = 0;
            if (s >= in_len) s = in_len - 1;
            t.idx[o * maxn + k] = s; t.wt[o * maxn + k] = (float)w; sum += w;
        }
        for (k = 0; k < maxn; k++) t.wt[o * maxn + k] = sum > 0 ? (float)(t.wt[o * maxn + k] / sum) : 0;
    }
    return t;
}

static void resample(const uint8_t *src, int sw, int sh, double sx0, double sy0, double sx1, double sy1,
                     uint8_t *dst, int dw, int dh, int dx0, int dy0, int dx1, int dy1, const uint8_t *lut) {
    int ow = dx1 - dx0, oh = dy1 - dy0, x, y, c, k;
    taps tx = make_taps(sw, sx0, sx1, ow), ty = make_taps(sh, sy0, sy1, oh);
    float *row = malloc(sizeof(float) * 3 * (size_t)ow);   /* horizontal pass result for one source row, cached per needed row */
    float *acc = malloc(sizeof(float) * 3 * (size_t)ow);
    int cached_row = -1;
    for (y = 0; y < oh; y++) {
        memset(acc, 0, sizeof(float) * 3 * (size_t)ow);
        for (k = 0; k < ty.n; k++) {
            int sy = ty.idx[y * ty.n + k]; float wy = ty.wt[y * ty.n + k];
            if (wy == 0) continue;
            if (sy != cached_row) {
                const uint8_t *sp = src + (size_t)sy * sw * 3;
                for (x = 0; x < ow; x++) {
                    float r = 0, g = 0, b = 0; int j;
                    for (j = 0; j < tx.n; j++) { int sx = tx.idx[x * tx.n + j]; float wx = tx.wt[x * tx.n + j]; r += wx * sp[sx * 3]; g += wx * sp[sx * 3 + 1]; b += wx * sp[sx * 3 + 2]; }
                    row[x * 3] = r; row[x * 3 + 1] = g; row[x * 3 + 2] = b;
                }
                cached_row = sy;
            }
            for (x = 0; x < ow * 3; x++) acc[x] += wy * row[x];
        }
        for (x = 0; x < ow; x++) for (c = 0; c < 3; c++) {
            int v = (int)(acc[x * 3 + c] + 0.5f); if (v < 0) v = 0; if (v > 255) v = 255;
            dst[((size_t)(dy0 + y) * dw + dx0 + x) * 3 + c] = lut[v];
        }
    }
    free(row); free(acc); free(tx.idx); free(tx.wt); free(ty.idx); free(ty.wt);
}

static uint8_t *rotate_rgb(const uint8_t *src, int w, int h, int deg, int *nw, int *nh) {
    int x, y; uint8_t *d;
    if (deg == 0) { d = malloc((size_t)w * h * 3); memcpy(d, src, (size_t)w * h * 3); *nw = w; *nh = h; return d; }
    if (deg == 180) { *nw = w; *nh = h; } else { *nw = h; *nh = w; }
    d = malloc((size_t)w * h * 3);
    for (y = 0; y < h; y++) for (x = 0; x < w; x++) {
        int nx, ny;
        if (deg == 90) { nx = h - 1 - y; ny = x; } else if (deg == 180) { nx = w - 1 - x; ny = h - 1 - y; } else { nx = y; ny = w - 1 - x; }
        memcpy(d + ((size_t)ny * *nw + nx) * 3, src + ((size_t)y * w + x) * 3, 3);
    }
    return d;
}

int image_load_to_planes(const char *path, int out_w, int out_h, int fit, int rotate_auto, int rotate_deg,
                         double gamma, rgb_planes *out, int *src_w, int *src_h, char *err, size_t errlen) {
    int w, h, n, rw, rh, i, c; uint8_t *px, *rot, *rgb, lut[256];
    double sx0, sy0, sx1, sy1; int dx0, dy0, dx1, dy1;
    px = stbi_load(path, &w, &h, &n, 3);
    if (!px) { snprintf(err, errlen, "cannot load %s: %s", path, stbi_failure_reason()); return -1; }
    *src_w = w; *src_h = h;
    if (rotate_auto) rotate_deg = ((w < h) != (out_w < out_h)) ? 90 : 0;
    rot = rotate_rgb(px, w, h, rotate_deg, &rw, &rh); stbi_image_free(px);
    rgb = calloc((size_t)out_w * out_h * 3, 1);
    for (i = 0; i < 256; i++) lut[i] = gamma == 1.0 ? (uint8_t)i : (uint8_t)(255.0 * pow(i / 255.0, 1.0 / gamma) + 0.5);
    sx0 = 0; sy0 = 0; sx1 = rw; sy1 = rh; dx0 = 0; dy0 = 0; dx1 = out_w; dy1 = out_h;
    {
        double sa = (double)rw / rh, da = (double)out_w / out_h;
        if (fit == FIT_LETTERBOX) {
            if (sa > da) { int hh = (int)(out_w / sa + 0.5); dy0 = (out_h - hh) / 2; dy1 = dy0 + hh; }
            else         { int ww = (int)(out_h * sa + 0.5); dx0 = (out_w - ww) / 2; dx1 = dx0 + ww; }
        } else if (fit == FIT_FILL) {
            if (sa > da) { double ww = rh * da; sx0 = (rw - ww) / 2; sx1 = sx0 + ww; }
            else         { double hh = rw / da; sy0 = (rh - hh) / 2; sy1 = sy0 + hh; }
        }
    }
    resample(rot, rw, rh, sx0, sy0, sx1, sy1, rgb, out_w, out_h, dx0, dy0, dx1, dy1, lut);
    free(rot);
    out->w = out_w; out->h = out_h;
    for (c = 0; c < 3; c++) {
        size_t k, N = (size_t)out_w * out_h; out->plane[c] = malloc(N);
        for (k = 0; k < N; k++) out->plane[c][k] = rgb[k * 3 + c];
    }
    free(rgb);
    return 0;
}

void planes_free(rgb_planes *p) { int c; for (c = 0; c < 3; c++) { free(p->plane[c]); p->plane[c] = NULL; } }

int planes_write_ppm(const rgb_planes *p, const char *path) {
    FILE *f = fopen(path, "wb"); size_t k, N = (size_t)p->w * p->h; int c;
    if (!f) return -1;
    fprintf(f, "P6\n%d %d\n255\n", p->w, p->h);
    for (k = 0; k < N; k++) for (c = 0; c < 3; c++) fputc(p->plane[c][k], f);
    fclose(f); return 0;
}
