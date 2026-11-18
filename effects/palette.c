#include "effects/palette.h"
#include <assert.h>
#include <stdbool.h>
#include <stdlib.h>

// Tints as 8-bit fixed point: 256 leaves a channel alone. Each row sums to
// 3 * 256, which is what keeps the overall brightness steady as the palette
// turns. Rows are red, green, blue -- the order they read in, not the order
// they sit in a packed colour, so the loop below converts.
enum { TINT_ONE = 256, TINT_SHIFT = 8 };

static const int TINTS[PALETTE_STEPS][3] = {
    {320, 256, 192}, // warm
    {205, 307, 256}, // green
    {192, 256, 320}, // cool
    {294, 205, 269}, // magenta
};

typedef struct {
    int step;
    float drifted;     // fraction of the next tint walked on the preset's clock
    float lastSeconds; // so the drift follows the frame's own time
    bool started;
} PaletteState;

static int tint_between(int step, int channel, int mix) {
    int next = (step + 1) % PALETTE_STEPS;
    int from = TINTS[step][channel];
    int to = TINTS[next][channel];
    return from + ((to - from) * mix >> TINT_SHIFT);
}

Color Palette_Map(Color color, int step, float mix) {
    assert(step >= 0 && step < PALETTE_STEPS);
    assert(mix >= 0.0f && mix <= 1.0f);

    int blend = (int)(mix * TINT_ONE);
    Color tinted = 0;
    for (int channel = 0; channel < 3; channel++) {
        // Channel 0 is red, which lives in the top byte of 0x00RRGGBB.
        int shift = 16 - channel * 8;
        unsigned value = (((color >> shift) & 0xFF) *
                          (unsigned)tint_between(step, channel, blend)) >>
                         TINT_SHIFT;
        tinted |= (Color)(value > 255 ? 255 : value) << shift;
    }
    return tinted;
}

int Palette_Advance(int step, const AudioFeatures *audio) {
    assert(step >= 0 && step < PALETTE_STEPS && audio != NULL);
    return audio->beat ? (step + 1) % PALETTE_STEPS : step;
}

// A preset can walk the tints on its own clock as well, so a passage with no
// beats in it still drifts in colour. Measured against the frame's own time
// rather than counted in frames, so it drifts at the same rate in a render as
// on screen; whole steps only, with the fraction carried until it adds up.
static void drift_the_tint(PaletteState *palette, float seconds,
                           float tintsPerSecond) {
    if (!palette->started) {
        palette->lastSeconds = seconds;
        palette->started = true;
    }

    float elapsed = seconds - palette->lastSeconds;
    palette->lastSeconds = seconds;
    if (elapsed <= 0.0f || tintsPerSecond <= 0.0f)
        return;

    palette->drifted += tintsPerSecond * elapsed;
    while (palette->drifted >= 1.0f) {
        palette->step = (palette->step + 1) % PALETTE_STEPS;
        palette->drifted -= 1.0f;
    }
}

static void *palette_create(int width, int height) {
    (void)width, (void)height;
    return calloc(1, sizeof(PaletteState));
}

static void palette_render(void *state, Framebuffer *fb,
                           const FrameContext *frame) {
    PaletteState *palette = state;
    palette->step = Palette_Advance(palette->step, &frame->params.audio);

    drift_the_tint(palette, frame->params.seconds,
                   frame->params.visual.paletteDrift);

    int width = Framebuffer_Width(fb);
    int height = Framebuffer_Height(fb);
    Color *pixels = Framebuffer_PixelsMutable(fb);
    for (int i = 0; i < width * height; i++)
        pixels[i] =
            Palette_Map(pixels[i], palette->step, frame->params.audio.treble);
}

const Plugin *Palette_Plugin(void) {
    static const Plugin plugin = {.name = "palette",
                                  .Create = palette_create,
                                  .Render = palette_render,
                                  .Destroy = free};
    return &plugin;
}
