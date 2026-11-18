#ifndef DRAW_IMAGE_H
#define DRAW_IMAGE_H

#include "draw/framebuffer.h"
#include <stdbool.h>

// A picture we own, in the same packed 0x00RRGGBB colours as the framebuffer,
// so nothing is converted at drawing time. An album cover decoded out of a
// track is one of these.
//
// Not a Framebuffer: that carries a depth buffer per pixel, which a picture
// has no use for and would waste four bytes a pixel on -- several megabytes
// for a cover of any size. It owns its pixels, so like Framebuffer it is
// opaque outside draw/ and reached through the functions below.
typedef struct Image Image;

// A black image of the given size, or NULL if the size is not positive or
// there is no memory for it. Destroying NULL is allowed and does nothing.
Image *Image_Create(int width, int height);
void Image_Destroy(Image *image);

// An image holding a copy of someone else's pixels, row-major, width * height
// of them. Copied rather than taken over, because the pixels a decoder hands
// back are its own allocation on its own terms, and an image that sometimes
// owns its memory and sometimes borrows it is one nobody can free correctly.
Image *Image_FromPixels(const Color *pixels, int width, int height);

int Image_Width(const Image *image);
int Image_Height(const Image *image);

// The pixels, row-major, width * height of them. The mutable form is how a
// decoder fills a freshly created image.
const Color *Image_Pixels(const Image *image);
Color *Image_PixelsMutable(Image *image);

// The colour at a fractional position, blended from the four pixels around
// it, where (0, 0) is the middle of the top-left pixel. Sampling between
// pixels is the whole point: a picture drawn at an arbitrary zoom and
// rotation almost never lands on whole pixels, and taking the nearest one
// instead makes edges crawl and jitter as it moves.
//
// Returns false, and leaves *outColour alone, for a position outside the
// image. Outside is "nothing here", NOT black: in an additive blend black
// and absent look the same, but anywhere else they do not, and a sprite
// whose edges faded to black would wear a dark halo.
bool Image_Sample(const Image *image, float x, float y, Color *outColour);

#endif // DRAW_IMAGE_H
