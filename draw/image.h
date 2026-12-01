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

// How many colours a palette taken from a picture holds. Four is enough for
// a cover's colours to read as that cover's, and few enough that matching a
// pixel against all of them is a handful of comparisons -- which matters
// because the one place that does the matching is a pass over the frame.
enum { IMAGE_PALETTE_SIZE = 4 };

// The colours a picture is mostly made of, most of the picture first. A
// count of 0 means no palette at all (there is no cover), and a picture of
// one flat colour gives exactly one entry: the count is what the picture
// has, not a promise of four.
typedef struct {
    Color colours[IMAGE_PALETTE_SIZE];
    int count;
} ImagePalette;

// The colours `image` is mostly made of. Colours are grouped coarsely before
// being counted, so the near-identical shades of one gradient count as one
// colour instead of spending the whole palette; each entry is then the
// average of its group, not the group itself, so nothing is quantised.
//
// Pure, and deterministic for the same pixels -- which is what lets it be
// taken ONCE per track and carried in the frame's parameters. Sampling a
// cover per frame is already the most expensive thing in the pipeline; doing
// it again for a palette that cannot change until the track does would be
// paying twice for an answer that never moves.
ImagePalette Image_Palette(const Image *image);

#endif // DRAW_IMAGE_H
