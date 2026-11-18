#include "effects/feedback.h"
#include <assert.h>
#include <math.h>
#include <stddef.h>

// How hard the music pulls on the motion, before the preset's audioGain
// scales it. The resting motion itself is the preset's business now.
static const float BASS_ZOOM = 0.05f;
static const float BEAT_ZOOM = 0.04f;
static const float MID_SPIN = 0.02f;
static const float BEAT_SPIN = 0.015f;

// Channel weights are 0..256 fixed-point: the whole sampler is integer
// arithmetic on bytes, which is several times faster than unpacking each
// channel into a float and back. 256 rather than 255 so the shift below is
// exact.
enum { WEIGHT_ONE = 256, WEIGHT_SHIFT = 8 };

// Blends two channels; rounds to nearest so half way between two pixels is
// their average rather than the darker of the two.
static inline unsigned mix(unsigned a, unsigned b, int weight) {
    return (a * (unsigned)(WEIGHT_ONE - weight) + b * (unsigned)weight +
            WEIGHT_ONE / 2) >>
           WEIGHT_SHIFT;
}

// One channel of the bilinear tap, each channel on its own so a bright red
// can never bleed into green.
static inline Color mix_channels(Color a, Color b, int weight) {
    Color mixed = 0;
    for (int shift = 0; shift <= 16; shift += 8) {
        unsigned value = mix((a >> shift) & 0xFF, (b >> shift) & 0xFF, weight);
        mixed |= (Color)value << shift;
    }
    return mixed;
}

// Truncates rather than rounds: a trail that rounded up would never reach
// black and the screen would slowly fill with haze.
static inline Color dim(Color color, int decay) {
    Color dimmed = 0;
    for (int shift = 0; shift <= 16; shift += 8) {
        unsigned value =
            (((color >> shift) & 0xFF) * (unsigned)decay) >> WEIGHT_SHIFT;
        dimmed |= (Color)value << shift;
    }
    return dimmed;
}

// The four pixels around (x, y), blended by distance. Kept separate from the
// loop below because it is the piece worth reading on its own; everything
// here is inlined into that loop.
static inline Color sample_at(const Color *pixels, int width, int height,
                              float x, float y) {
    int left = (int)x, top = (int)y; // x, y are >= 0, so this is floor
    int right = left + 1 < width ? left + 1 : left;
    int bottom = top + 1 < height ? top + 1 : top;
    // Rounded, not truncated: a source point that lands a hair below a whole
    // pixel (as one does after a cosf of half a turn) must read as that
    // pixel, not as 255/256 of it.
    int weightX = (int)((x - (float)left) * WEIGHT_ONE + 0.5f);
    int weightY = (int)((y - (float)top) * WEIGHT_ONE + 0.5f);

    const Color *topRow = &pixels[top * width];
    const Color *bottomRow = &pixels[bottom * width];
    return mix_channels(
        mix_channels(topRow[left], topRow[right], weightX),
        mix_channels(bottomRow[left], bottomRow[right], weightX), weightY);
}

Color Feedback_Sample(const Framebuffer *fb, float x, float y) {
    assert(fb != NULL);
    int width = Framebuffer_Width(fb);
    int height = Framebuffer_Height(fb);
    if (x < 0.0f || y < 0.0f || x > (float)(width - 1) ||
        y > (float)(height - 1))
        return BLACK;
    return sample_at(Framebuffer_Pixels(fb), width, height, x, y);
}

void Feedback_Apply(Framebuffer *fb, const Framebuffer *previous,
                    FeedbackWarp warp) {
    assert(fb != NULL && previous != NULL && fb != previous);
    int width = Framebuffer_Width(fb);
    int height = Framebuffer_Height(fb);
    assert(width == Framebuffer_Width(previous) &&
           height == Framebuffer_Height(previous));
    assert(warp.zoom > 0.0f);

    // The inverse of the warp: for each pixel of the new frame, work out
    // where it came from in the old one. Going forwards would leave holes
    // wherever the zoom spread two source pixels apart.
    float halfWidth = (float)(width - 1) / 2.0f;
    float halfHeight = (float)(height - 1) / 2.0f;
    float pivotX = halfWidth * (1.0f + warp.pivotX);
    float pivotY = halfHeight * (1.0f + warp.pivotY);
    float turn = cosf(-warp.radians) / warp.zoom;
    float lift = sinf(-warp.radians) / warp.zoom;
    int decay = (int)(warp.decay * WEIGHT_ONE);

    // Moving the image right means reading from further left, so the drift
    // is subtracted from the source point.
    float panX = -warp.driftX * (float)width;
    float panY = -warp.driftY * (float)height;

    const Color *source = Framebuffer_Pixels(previous);
    Color *pixels = Framebuffer_PixelsMutable(fb);
    float maxX = (float)(width - 1), maxY = (float)(height - 1);

    for (int y = 0; y < height; y++) {
        float offsetY = (float)y - pivotY;
        // Stepping x by one moves the source point by a constant, so the
        // rotation costs two additions per pixel instead of two products.
        float sourceX = pivotX - pivotX * turn - offsetY * lift + panX;
        float sourceY = pivotY - pivotX * lift + offsetY * turn + panY;

        for (int x = 0; x < width; x++) {
            Color sampled =
                (sourceX < 0.0f || sourceY < 0.0f || sourceX > maxX ||
                 sourceY > maxY)
                    ? BLACK
                    : sample_at(source, width, height, sourceX, sourceY);
            pixels[y * width + x] = dim(sampled, decay);
            sourceX += turn;
            sourceY += lift;
        }
    }
}

FeedbackWarp Feedback_WarpFor(const VisualKnobs *knobs,
                              const AudioFeatures *audio) {
    assert(knobs != NULL && audio != NULL);

    // The pulse, not the one-frame flag: a kick that lasts a single frame is
    // not a kick anyone can see. It eases back on its own, so the extra zoom
    // and spin fade out with it.
    float beat = audio->beatPulse;
    float gain = knobs->audioGain;
    return (FeedbackWarp){
        .zoom = 1.0f + knobs->zoomRate +
                gain * (BASS_ZOOM * audio->bass + BEAT_ZOOM * beat),
        .radians =
            knobs->spin + gain * (MID_SPIN * audio->mid + BEAT_SPIN * beat),
        .decay = 1.0f - knobs->fade,
        .pivotX = knobs->pivotX,
        .pivotY = knobs->pivotY,
        .driftX = knobs->driftX,
        .driftY = knobs->driftY,
    };
}

static void feedback_render(void *state, Framebuffer *fb,
                            const FrameContext *frame) {
    (void)state;
    assert(frame->previous != NULL);
    Feedback_Apply(
        fb, frame->previous,
        Feedback_WarpFor(&frame->params.visual, &frame->params.audio));
}

const Plugin *Feedback_Plugin(void) {
    static const Plugin plugin = {.name = "feedback",
                                  .Render = feedback_render};
    return &plugin;
}
