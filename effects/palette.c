#include "effects/palette.h"

#include <assert.h>
#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stdlib.h>

// Fixed point for the rotation matrix: the whole pass is integer arithmetic
// on bytes, like the rest of the effects.
enum { ONE = 256, SHIFT = 8 };

// A beat jumps the colour by this much of a full turn, far enough to read as
// a change of palette rather than as drift.
static const float BEAT_TURN = 0.25f;

// -std=c17 does not expose M_PI.
static const float TURN = 6.28318530717958647692f;

typedef struct {
    float lastSeconds;
    bool started;
} PaletteState;

// Rotating about the grey axis in YIQ, which is why a grey comes back
// unchanged and brightness survives. The constants are the RGB-to-YIQ
// rotation multiplied back out into RGB.
typedef struct {
    int m[3][3]; // fixed point, rows and columns in red, green, blue order
} HueRotation;

static HueRotation rotation_of(float radians) {
    float c = cosf(radians);
    float s = sinf(radians);
    float matrix[3][3] = {
        {0.299f + 0.701f * c + 0.168f * s, 0.587f - 0.587f * c + 0.330f * s,
         0.114f - 0.114f * c - 0.497f * s},
        {0.299f - 0.299f * c - 0.328f * s, 0.587f + 0.413f * c + 0.035f * s,
         0.114f - 0.114f * c + 0.292f * s},
        {0.299f - 0.300f * c + 1.250f * s, 0.587f - 0.588f * c - 1.050f * s,
         0.114f + 0.886f * c - 0.203f * s},
    };

    HueRotation fixed;
    for (int row = 0; row < 3; row++)
        for (int column = 0; column < 3; column++)
            fixed.m[row][column] = (int)(matrix[row][column] * ONE + 0.5f);
    return fixed;
}

static inline int clamp_channel(int value) {
    if (value < 0)
        return 0;
    return value > 255 ? 255 : value;
}

// Color is packed 0x00RRGGBB, so red is the top byte: channel 0 shifts by
// 16, not by 0. Getting that backwards once already turned "warm" blue.
static inline int channel_of(Color color, int index) {
    return (int)((color >> (16 - index * 8)) & 0xFFu);
}

static Color turn_colour(Color color, const HueRotation *rotation) {
    int in[3] = {channel_of(color, 0), channel_of(color, 1),
                 channel_of(color, 2)};

    Color turned = 0;
    for (int row = 0; row < 3; row++) {
        int sum = rotation->m[row][0] * in[0] + rotation->m[row][1] * in[1] +
                  rotation->m[row][2] * in[2];
        turned |= (Color)clamp_channel(sum >> SHIFT) << (16 - row * 8);
    }
    return turned;
}

Color Palette_RotateHue(Color color, float radians) {
    HueRotation rotation = rotation_of(radians);
    return turn_colour(color, &rotation);
}

// Rec. 601 brightness, 0..255, with weights that sum to 256 so the shift
// divides exactly. This is the one number a pixel and a palette entry are
// compared on, so it is worth being the same brightness the hue rotation
// above preserves.
static inline int luma_of(Color colour) {
    return (77 * channel_of(colour, 0) + 150 * channel_of(colour, 1) +
            29 * channel_of(colour, 2)) >>
           SHIFT;
}

// Closest in brightness; a tie goes to the entry that is more of the cover,
// since the entries arrive most-of-the-picture first and a strict < keeps
// the earlier one.
static Color nearest_in_brightness(const ImagePalette *palette,
                                   const int *entryLuma, int luma) {
    int nearest = 0;
    int shortest = INT_MAX;
    for (int at = 0; at < palette->count; at++) {
        int distance = abs(entryLuma[at] - luma);
        if (distance < shortest) {
            nearest = at;
            shortest = distance;
        }
    }
    return palette->colours[nearest];
}

// The entry at the brightness the pixel already has. Scaling the target
// rather than blending straight towards it is what makes a pull this strong
// safe inside the feedback loop: the trail can only ever take the cover's
// COLOUR, never its light, so a white cover drains the colour out of a trail
// instead of walking it towards white one frame at a time. Measured: the
// unscaled version washed 8.7% of the lissajous preset out against the 2%
// the burn-out guard allows.
//
// A clipped channel can only come out darker than asked for, which is the
// safe direction, and an entry with no brightness has no hue to scale.
static Color at_brightness(Color colour, int wanted) {
    int own = luma_of(colour);
    if (own == 0)
        return colour;

    int scale = (wanted << SHIFT) / own;
    Color scaled = 0;
    for (int index = 0; index < 3; index++) {
        int channel = (channel_of(colour, index) * scale) >> SHIFT;
        scaled |= (Color)clamp_channel(channel) << (16 - index * 8);
    }
    return scaled;
}

// Every colour the pull can aim at, worked out once and then looked up.
// Which entry a pixel takes and how far that entry is scaled both depend on
// nothing but the pixel's brightness, and there are only 256 of those -- so
// the pass over the frame does a table lookup instead of a search over the
// entries and a divide, for each of 200 000 pixels.
typedef struct {
    Color targetFor[256];
    int count; // 0 for no palette, and then nothing below is read
} TintRamp;

static TintRamp ramp_of(const ImagePalette *palette) {
    assert(palette != NULL);
    assert(palette->count >= 0 && palette->count <= IMAGE_PALETTE_SIZE);

    TintRamp ramp = {.count = palette->count};
    int entryLuma[IMAGE_PALETTE_SIZE] = {0};
    for (int at = 0; at < palette->count; at++)
        entryLuma[at] = luma_of(palette->colours[at]);

    for (int luma = 0; luma < 256; luma++) {
        Color entry = nearest_in_brightness(palette, entryLuma, luma);
        ramp.targetFor[luma] = at_brightness(entry, luma);
    }
    return ramp;
}

// Rounded, not truncated: at a weight of nothing a colour has to come back
// as itself, and a tint that lost half a bit a frame would walk the whole
// frame darker for free (the bilinear weight bug, again).
static inline Color pull_towards(Color colour, Color target, int weight) {
    Color pulled = 0;
    for (int index = 0; index < 3; index++) {
        int from = channel_of(colour, index);
        int to = channel_of(target, index);
        int mixed = (from * (ONE - weight) + to * weight + ONE / 2) >> SHIFT;
        pulled |= (Color)clamp_channel(mixed) << (16 - index * 8);
    }
    return pulled;
}

static inline Color tint_colour(Color colour, const TintRamp *ramp,
                                int weight) {
    return pull_towards(colour, ramp->targetFor[luma_of(colour)], weight);
}

Color Palette_TintToward(Color colour, const ImagePalette *palette,
                         int weight) {
    TintRamp ramp = ramp_of(palette);
    if (ramp.count == 0 || weight <= 0)
        return colour;

    return tint_colour(colour, &ramp, weight);
}

float Palette_TurnFor(const AudioFeatures *audio, float driftPerSecond,
                      float elapsedSeconds) {
    assert(audio != NULL);

    float drift =
        elapsedSeconds > 0.0f ? driftPerSecond * elapsedSeconds : 0.0f;
    // The edge here, deliberately, where the feedback warp takes the pulse:
    // this is an INCREMENT added to a hue that keeps whatever it is given, so
    // a signal that stayed up for a dozen frames would turn the hue a dozen
    // times over and the colour would simply spin.
    float jump = audio->beat ? BEAT_TURN : 0.0f;
    return (drift + jump) * TURN;
}

static void *palette_create(int width, int height) {
    (void)width, (void)height;
    return calloc(1, sizeof(PaletteState));
}

// Measured against the frame's own clock rather than counted in frames, so
// the colour drifts at the same rate in a render as it does on screen.
static float elapsed_since_last_frame(PaletteState *palette, float seconds) {
    if (!palette->started) {
        palette->lastSeconds = seconds;
        palette->started = true;
    }
    float elapsed = seconds - palette->lastSeconds;
    palette->lastSeconds = seconds;
    return elapsed;
}

// Everything this frame does to a colour, worked out before the pass over
// the frame rather than per pixel: how far to turn the hue, and how far to
// pull towards the track's own colours.
typedef struct {
    HueRotation rotation;
    bool turning;
    TintRamp ramp;
    int pull;
} FramePaint;

// Nothing to pull when the track has no cover, and nothing yet on the first
// frame of a run, where no time has passed to pull over.
static int pull_for(const ImagePalette *palette, float elapsedSeconds) {
    if (palette->count == 0 || elapsedSeconds <= 0.0f)
        return 0;

    float part = PALETTE_COVER_PULL * elapsedSeconds;
    return part >= 1.0f ? ONE : (int)(part * ONE + 0.5f);
}

static FramePaint paint_for(const FrameParams *params, float elapsed) {
    float radians =
        Palette_TurnFor(&params->audio, params->visual.paletteDrift, elapsed);

    FramePaint paint = {.turning = radians != 0.0f,
                        .ramp = ramp_of(&params->palette),
                        .pull = pull_for(&params->palette, elapsed)};
    if (paint.turning)
        paint.rotation = rotation_of(radians);
    return paint;
}

// The preset's turn first and the track's colours after it, so the pull
// lands on the colour the frame is actually going to be: the other order
// would turn the cover's own colours away again every frame.
static inline Color paint_colour(Color colour, const FramePaint *paint) {
    if (paint->turning)
        colour = turn_colour(colour, &paint->rotation);
    if (paint->pull > 0)
        colour = tint_colour(colour, &paint->ramp, paint->pull);
    return colour;
}

static void paint_frame(Framebuffer *fb, const FramePaint *paint) {
    int pixelCount = Framebuffer_Width(fb) * Framebuffer_Height(fb);
    Color *pixels = Framebuffer_PixelsMutable(fb);
    for (int at = 0; at < pixelCount; at++)
        pixels[at] = paint_colour(pixels[at], paint);
}

static void palette_render(void *state, Framebuffer *fb,
                           const FrameContext *frame) {
    PaletteState *palette = state;
    float elapsed = elapsed_since_last_frame(palette, frame->params.seconds);

    FramePaint paint = paint_for(&frame->params, elapsed);
    if (!paint.turning && paint.pull == 0)
        return; // nothing asked for, so nothing read and nothing written

    paint_frame(fb, &paint);
}

const Plugin *Palette_Plugin(void) {
    static const Plugin plugin = {.name = "palette",
                                  .Create = palette_create,
                                  .Render = palette_render,
                                  .Destroy = free};
    return &plugin;
}
