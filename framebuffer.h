#ifndef FRAMEBUFFER_H
#define FRAMEBUFFER_H

#include <stdbool.h>
#include <stdint.h>

// A pixel color packed as 0x00RRGGBB: red in bits 16-23, green 8-15, blue 0-7.
typedef uint32_t Color;

extern const Color BLACK;

typedef struct {
    int x, y;
} Vector2;

// A position on the framebuffer, in whole pixels: (0, 0) is the top-left.
typedef Vector2 Pixel;

typedef struct Framebuffer Framebuffer;

struct Framebuffer {
    int width;
    int height;
    Color *pixels;
    // Depth of the nearest surface drawn at each pixel, same row-major
    // layout as pixels. Smaller is nearer; INFINITY means nothing drawn yet.
    float *depth;
};

Framebuffer *Framebuffer_Create(int width, int height);
void Framebuffer_Destroy(Framebuffer *fb);
void Framebuffer_PutPixel(Framebuffer *fb, Pixel p, Color color);

// Resets every pixel to color and every depth to INFINITY: call it once per
// frame before drawing.
void Framebuffer_Clear(Framebuffer *fb, Color color);

// Writes the pixel only if depth is nearer than what is already there, and
// records the new depth. Returns whether the pixel was written. Out-of-bounds
// p is a caller bug and asserts, as in Framebuffer_PutPixel.
bool Framebuffer_PutPixelDepth(Framebuffer *fb, Pixel p, float depth,
                               Color color);

#endif
