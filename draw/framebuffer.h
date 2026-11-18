#ifndef DRAW_FRAMEBUFFER_H
#define DRAW_FRAMEBUFFER_H

#include "math/vector.h"
#include <stdbool.h>
#include <stdint.h>

// A pixel color packed as 0x00RRGGBB: red in bits 16-23, green 8-15, blue 0-7.
typedef uint32_t Color;

extern const Color BLACK;

// A position on the framebuffer, in whole pixels: (0, 0) is the top-left.
typedef Vector2 Pixel;

// An opaque handle: the colour and depth arrays it owns are laid out in
// draw/framebuffer_internal.h and reachable only from inside the draw
// module. Everyone else goes through the functions below.
typedef struct Framebuffer Framebuffer;

Framebuffer *Framebuffer_Create(int width, int height);
void Framebuffer_Destroy(Framebuffer *fb);
void Framebuffer_PutPixel(Framebuffer *fb, Pixel p, Color color);

// Adds color into the pixel that is already there, each channel on its own
// and clamped at full brightness. This is Milkdrop's additive drawing: two
// overlapping sparks make one brighter spark instead of the later one simply
// replacing the earlier. The depth buffer is neither read nor written --
// light adds up whatever is in front of it -- so a solid surface drawn
// afterwards still covers it. Out-of-bounds p is a caller bug and asserts.
void Framebuffer_AddPixel(Framebuffer *fb, Pixel p, Color color);

// Resets every pixel to color and every depth to INFINITY: call it once per
// frame before drawing.
void Framebuffer_Clear(Framebuffer *fb, Color color);

// Resets the depths to INFINITY and leaves the colours alone, so the next
// frame can be drawn over the last one. That is what feedback effects need:
// the image carries over, the z-buffer must not.
void Framebuffer_ClearDepth(Framebuffer *fb);

// Writes the pixel only if depth is nearer than what is already there, and
// records the new depth. Returns whether the pixel was written. Out-of-bounds
// p is a caller bug and asserts, as in Framebuffer_PutPixel.
bool Framebuffer_PutPixelDepth(Framebuffer *fb, Pixel p, float depth,
                               Color color);

int Framebuffer_Width(const Framebuffer *fb);
int Framebuffer_Height(const Framebuffer *fb);

// The frame as width * height packed colors, row-major, top row first: what
// a window or an image writer copies out. Valid until the next draw.
const Color *Framebuffer_Pixels(const Framebuffer *fb);

// The same span, writable: for code that rewrites the whole image, such as a
// blur or a feedback warp, without having to see the framebuffer's layout.
Color *Framebuffer_PixelsMutable(Framebuffer *fb);

#endif
