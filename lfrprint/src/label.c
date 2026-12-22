#include <string.h>
#include "label.h"
#include "font_bitmap.h"

void label_draw(rgb_planes *p, const char *text) {
    int scale = p->w / 1024; int bar, pad, x0, y0, n, i, c, cy, cx, sy, sx;
    if (scale < 1) scale = 1; if (scale > 8) scale = 8;
    pad = 6 * scale; bar = FONT_H * scale + 2 * pad;
    if (bar > p->h / 4) { scale = 1; pad = 6; bar = FONT_H + 12; }
    y0 = p->h - bar; if (y0 < 0) y0 = 0;
    for (c = 0; c < 3; c++) memset(p->plane[c] + (size_t)y0 * p->w, 0, (size_t)(p->h - y0) * p->w);
    n = (int)strlen(text); x0 = pad; 
    for (i = 0; i < n; i++) {
        int ch = (unsigned char)text[i]; const unsigned short *g;
        if (ch < 32 || ch > 126) ch = '?';
        g = FONT_BITS[ch - 32];
        if (x0 + FONT_W * scale > p->w) break;
        for (cy = 0; cy < FONT_H; cy++) {
            unsigned short bits = g[cy]; if (!bits) continue;
            for (cx = 0; cx < FONT_W; cx++) {
                if (!(bits & (1 << (FONT_W - 1 - cx)))) continue;
                for (sy = 0; sy < scale; sy++) {
                    int y = y0 + pad + cy * scale + sy; if (y >= p->h) continue;
                    for (sx = 0; sx < scale; sx++) {
                        int x = x0 + cx * scale + sx; size_t o = (size_t)y * p->w + x;
                        p->plane[0][o] = p->plane[1][o] = p->plane[2][o] = 255;
                    }
                }
            }
        }
        x0 += FONT_W * scale;
    }
}
