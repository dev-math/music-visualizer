#ifndef DRAW_PPM_H
#define DRAW_PPM_H

#include "draw/framebuffer.h"
#include <stdio.h>

// Writes fb to out as a binary PPM (P6): the header
// "P6\n<width> <height>\n255\n", then 3 bytes (R, G, B) per pixel, top row
// first, left to right. Returns 0 on success, -1 if writing to out fails.
// out is buffered, so also check fclose: late errors (disk full) surface there.
//
//   FILE *file = fopen("frame.ppm", "wb");
//   if (file == NULL || PPM_Write(fb, file) != 0 || fclose(file) != 0)
//       perror("frame.ppm");
int PPM_Write(const Framebuffer *fb, FILE *out);

#endif
