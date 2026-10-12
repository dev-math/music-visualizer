#ifndef FRAMEBUFFER_H
#define FRAMEBUFFER_H

#include <stdint.h>

extern const uint32_t BLACK;

typedef struct Framebuffer Framebuffer;

struct Framebuffer {
    int width;
    int height;
    uint32_t *pixels;
};

Framebuffer *framebuffer_create(int width, int height);
void framebuffer_destroy(Framebuffer *fb);
void framebuffer_put_pixel(Framebuffer *fb, int x, int y, uint32_t color);

#endif
