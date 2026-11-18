#include "effects/palette.h"

#include <assert.h>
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

static void palette_render(void *state, Framebuffer *fb,
                           const FrameContext *frame) {
    PaletteState *palette = state;
    float elapsed = elapsed_since_last_frame(palette, frame->params.seconds);
    float radians = Palette_TurnFor(&frame->params.audio,
                                    frame->params.visual.paletteDrift, elapsed);
    if (radians == 0.0f)
        return; // nothing asked for, so nothing read and nothing written

    HueRotation rotation = rotation_of(radians);
    int width = Framebuffer_Width(fb);
    int height = Framebuffer_Height(fb);
    Color *pixels = Framebuffer_PixelsMutable(fb);
    for (int i = 0; i < width * height; i++)
        pixels[i] = turn_colour(pixels[i], &rotation);
}

const Plugin *Palette_Plugin(void) {
    static const Plugin plugin = {.name = "palette",
                                  .Create = palette_create,
                                  .Render = palette_render,
                                  .Destroy = free};
    return &plugin;
}
