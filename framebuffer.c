#include "framebuffer.h"
#include <assert.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

const uint32_t BLACK = 0x000000;

Framebuffer *framebuffer_create(int width, int height) {
    Framebuffer *fb = malloc(sizeof(Framebuffer));
    if (fb == NULL) {
        fprintf(stderr,
                "Error allocating memory for framebuffer, received width %d "
                "and height %d\n",
                width, height);
        return NULL;
    }

    if (width <= 0 || height <= 0) {
        fprintf(stderr,
                "Width and height should be non-negative natural numbers - "
                "received %d x %d\n",
                width, height);
        free(fb);
        return NULL;
    }

    // Divide instead of multiplying: width * height itself would overflow.
    if (width >= INT32_MAX || height >= INT32_MAX || width > INT_MAX / height) {
        fprintf(stderr, "Resolution not supported, pick something smaller\n");
        free(fb);
        return NULL;
    }

    int pixelsNumber = width * height;
    fb->pixels = malloc(sizeof(uint32_t) * pixelsNumber);

    if (fb->pixels == NULL) {
        fprintf(stderr,
                "Memory allocation for pixels array failed, array size = %d\n",
                pixelsNumber);
        free(fb);
        return NULL;
    }

    for (int index = 0; index < pixelsNumber; index++) {
        fb->pixels[index] = BLACK;
    }

    fb->height = height;
    fb->width = width;

    return fb;
}

void framebuffer_destroy(Framebuffer *fb) {
    free(fb->pixels);
    free(fb);
}

void framebuffer_put_pixel(Framebuffer *fb, int x, int y, uint32_t color) {
    assert(fb != NULL && fb->pixels != NULL);
    assert(x >= 0 && y >= 0 && x < fb->width && y < fb->height);
    fb->pixels[x * fb->height + y] = color;
}
