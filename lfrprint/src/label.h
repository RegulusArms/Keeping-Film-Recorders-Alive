/* label.h - burn a line of text into the bottom of a frame so it can be read on the film. */
#ifndef LABEL_H
#define LABEL_H
#include "image.h"
/* Draws white text on a black bar along the bottom of the planes. Scale is chosen from the width
 * (about 1 mm high characters on 35 mm film). Text longer than the frame is cut. */
void label_draw(rgb_planes *p, const char *text);
#endif
