#include "effects/blur.h"
#include <assert.h>
#include <stdlib.h>

// Weights 1-2-1 over 4. The weights summing to a power of two is what keeps
// a flat area exactly as it was: anything else would darken or brighten the
// whole frame a little on every blurred frame, and the feedback loop would
// multiply that drift.
enum { CENTRE_WEIGHT = 2, TOTAL_WEIGHT = 4, WEIGHT_SHIFT = 2 };

static inline Color weigh(Color before, Color centre, Color after) {
    Color blurred = 0;
    for (int shift = 0; shift <= 16; shift += 8) {
        unsigned sum = ((before >> shift) & 0xFF) +
                       CENTRE_WEIGHT * ((centre >> shift) & 0xFF) +
                       ((after >> shift) & 0xFF);
        blurred |= (Color)((sum + TOTAL_WEIGHT / 2) >> WEIGHT_SHIFT) << shift;
    }
    return blurred;
}

// Both passes clamp at the border, reusing the edge pixel instead of reading
// black past it: sampling outside would draw a dark frame around the image
// that the feedback loop would then pull inward.
static void blur_across(const Color *source, Color *target, int width,
                        int height) {
    for (int y = 0; y < height; y++) {
        const Color *row = &source[y * width];
        Color *out = &target[y * width];
        for (int x = 0; x < width; x++) {
            int left = x > 0 ? x - 1 : 0;
            int right = x + 1 < width ? x + 1 : width - 1;
            out[x] = weigh(row[left], row[x], row[right]);
        }
    }
}

static void blur_down(const Color *source, Color *target, int width,
                      int height) {
    for (int y = 0; y < height; y++) {
        int above = (y > 0 ? y - 1 : 0) * width;
        int below = (y + 1 < height ? y + 1 : height - 1) * width;
        const Color *row = &source[y * width];
        Color *out = &target[y * width];
        for (int x = 0; x < width; x++)
            out[x] = weigh(source[above + x], row[x], source[below + x]);
    }
}

void Blur_Apply(Framebuffer *fb, Color *scratch) {
    assert(fb != NULL && scratch != NULL);
    int width = Framebuffer_Width(fb);
    int height = Framebuffer_Height(fb);
    Color *pixels = Framebuffer_PixelsMutable(fb);

    blur_across(pixels, scratch, width, height);
    blur_down(scratch, pixels, width, height);
}

static void *blur_create(int width, int height) {
    assert(width > 0 && height > 0);
    return malloc((size_t)width * (size_t)height * sizeof(Color));
}

// A preset that wants a sharp picture pays nothing for the blur: skipping
// the pass saves two reads and a write per pixel, which at this frame size
// is most of a millisecond.
static void blur_render(void *state, Framebuffer *fb,
                        const FrameContext *frame) {
    for (int pass = 0; pass < frame->params.visual.blurPasses; pass++)
        Blur_Apply(fb, state);
}

const Plugin *Blur_Plugin(void) {
    static const Plugin plugin = {.name = "blur",
                                  .Create = blur_create,
                                  .Render = blur_render,
                                  .Destroy = free};
    return &plugin;
}
