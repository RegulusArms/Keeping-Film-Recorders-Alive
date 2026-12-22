/* image.h - load an image file (PNG/JPEG/BMP/TGA/GIF/PNM via stb_image) and resample it to the
 * recorder's frame as three 8-bit planes. */
#ifndef IMAGE_H
#define IMAGE_H
#include <stdint.h>
#include <stddef.h>
enum { FIT_LETTERBOX = 0, FIT_FILL = 1, FIT_STRETCH = 2 };
typedef struct { int w, h; uint8_t *plane[3]; } rgb_planes;
/* rotate: 0 auto (match orientation), else 0/90/180/270 forced via rotate_deg. */
int image_load_to_planes(const char *path, int out_w, int out_h, int fit, int rotate_auto, int rotate_deg,
                         double gamma, rgb_planes *out, int *src_w, int *src_h, char *err, size_t errlen);
void planes_free(rgb_planes *p);
int planes_write_ppm(const rgb_planes *p, const char *path);   /* for checking */
#endif
