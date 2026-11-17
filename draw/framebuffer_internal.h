#ifndef DRAW_FRAMEBUFFER_INTERNAL_H
#define DRAW_FRAMEBUFFER_INTERNAL_H

#include "draw/framebuffer.h"

// The framebuffer's layout, for the draw module alone (framebuffer.c, the
// rasteriser, the PPM writer and their tests). Nothing outside draw/ may
// include this header: other modules use the accessors in framebuffer.h, so
// the representation can change without touching them, while the per-pixel
// loops in here keep reaching the arrays directly.
struct Framebuffer {
    int width;
    int height;
    Color *pixels;
    // Depth of the nearest surface drawn at each pixel, same row-major
    // layout as pixels. Smaller is nearer; INFINITY means nothing drawn yet.
    float *depth;
};

#endif
