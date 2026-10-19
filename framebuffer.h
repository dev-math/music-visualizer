#ifndef FRAMEBUFFER_H
#define FRAMEBUFFER_H

#include <stdint.h>

// A pixel color packed as 0x00RRGGBB: red in bits 16-23, green 8-15, blue 0-7.
typedef uint32_t Color;

extern const Color BLACK;

typedef struct Framebuffer Framebuffer;

struct Framebuffer {
    int width;
    int height;
    Color *pixels;
};

Framebuffer *Framebuffer_Create(int width, int height);
void Framebuffer_Destroy(Framebuffer *fb);
void Framebuffer_PutPixel(Framebuffer *fb, int x, int y, Color color);

#endif
