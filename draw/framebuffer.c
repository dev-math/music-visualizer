#include "draw/framebuffer_internal.h"
#include <assert.h>
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const Color BLACK = 0x000000;

Framebuffer *Framebuffer_Create(int width, int height) {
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
    fb->pixels = malloc(sizeof(Color) * pixelsNumber);

    if (fb->pixels == NULL) {
        fprintf(stderr,
                "Memory allocation for pixels array failed, array size = %d\n",
                pixelsNumber);
        free(fb);
        return NULL;
    }

    fb->depth = malloc(sizeof(float) * pixelsNumber);

    if (fb->depth == NULL) {
        fprintf(stderr,
                "Memory allocation for depth array failed, array size = %d\n",
                pixelsNumber);
        free(fb->pixels);
        free(fb);
        return NULL;
    }

    for (int index = 0; index < pixelsNumber; index++) {
        fb->pixels[index] = BLACK;
        fb->depth[index] = INFINITY;
    }

    fb->height = height;
    fb->width = width;

    return fb;
}

void Framebuffer_Destroy(Framebuffer *fb) {
    free(fb->pixels);
    free(fb->depth);
    free(fb);
}

void Framebuffer_PutPixel(Framebuffer *fb, Pixel p, Color color) {
    assert(fb != NULL && fb->pixels != NULL);
    assert(p.x >= 0 && p.y >= 0 && p.x < fb->width && p.y < fb->height);
    fb->pixels[p.y * fb->width + p.x] = color;
}

// Each channel on its own, clamped at full brightness: overlapping light
// adds up and saturates to white instead of wrapping round to dark.
static Color add_saturating(Color under, Color light) {
    Color sum = 0;
    for (int shift = 0; shift <= 16; shift += 8) {
        int channel =
            (int)((under >> shift) & 0xFF) + (int)((light >> shift) & 0xFF);
        sum |= (Color)(channel < 0xFF ? channel : 0xFF) << shift;
    }
    return sum;
}

// Each channel on its own, so a bright red can never bleed into green, and
// rounded so that a full weight returns the colour exactly.
static Color blended(Color under, Color over, int weight) {
    Color mixed = 0;
    for (int shift = 0; shift <= 16; shift += 8) {
        unsigned below = (under >> shift) & 0xFFu;
        unsigned above = (over >> shift) & 0xFFu;
        unsigned channel = (below * (unsigned)(FRAMEBUFFER_OPAQUE - weight) +
                            above * (unsigned)weight + FRAMEBUFFER_OPAQUE / 2) /
                           FRAMEBUFFER_OPAQUE;
        mixed |= (Color)(channel > 0xFFu ? 0xFFu : channel) << shift;
    }
    return mixed;
}

void Framebuffer_BlendPixel(Framebuffer *fb, Pixel p, Color color, int weight) {
    assert(fb != NULL && fb->pixels != NULL);
    assert(p.x >= 0 && p.y >= 0 && p.x < fb->width && p.y < fb->height);
    assert(weight >= 0 && weight <= FRAMEBUFFER_OPAQUE);

    if (weight == 0)
        return;

    int index = p.y * fb->width + p.x;
    fb->pixels[index] = blended(fb->pixels[index], color, weight);
}

void Framebuffer_AddPixel(Framebuffer *fb, Pixel p, Color color) {
    assert(fb != NULL && fb->pixels != NULL);
    assert(p.x >= 0 && p.y >= 0 && p.x < fb->width && p.y < fb->height);

    int index = p.y * fb->width + p.x;
    fb->pixels[index] = add_saturating(fb->pixels[index], color);
}

void Framebuffer_Clear(Framebuffer *fb, Color color) {
    assert(fb != NULL && fb->pixels != NULL && fb->depth != NULL);
    for (int index = 0; index < fb->width * fb->height; index++) {
        fb->pixels[index] = color;
        fb->depth[index] = INFINITY;
    }
}

void Framebuffer_ClearDepth(Framebuffer *fb) {
    assert(fb != NULL && fb->depth != NULL);
    for (int index = 0; index < fb->width * fb->height; index++)
        fb->depth[index] = INFINITY;
}

bool Framebuffer_PutPixelDepth(Framebuffer *fb, Pixel p, float depth,
                               Color color) {
    assert(fb != NULL && fb->pixels != NULL && fb->depth != NULL);
    assert(p.x >= 0 && p.y >= 0 && p.x < fb->width && p.y < fb->height);

    int index = p.y * fb->width + p.x;
    if (depth >= fb->depth[index])
        return false;

    fb->depth[index] = depth;
    fb->pixels[index] = color;
    return true;
}

int Framebuffer_Width(const Framebuffer *fb) {
    assert(fb != NULL);
    return fb->width;
}

int Framebuffer_Height(const Framebuffer *fb) {
    assert(fb != NULL);
    return fb->height;
}

const Color *Framebuffer_Pixels(const Framebuffer *fb) {
    assert(fb != NULL && fb->pixels != NULL);
    return fb->pixels;
}

Color *Framebuffer_PixelsMutable(Framebuffer *fb) {
    assert(fb != NULL && fb->pixels != NULL);
    return fb->pixels;
}

void Framebuffer_CopyFrom(Framebuffer *into, const Framebuffer *from) {
    assert(into != NULL && from != NULL);
    assert(into->width == from->width && into->height == from->height);

    memcpy(into->pixels, from->pixels,
           (size_t)into->width * (size_t)into->height * sizeof *into->pixels);
}
