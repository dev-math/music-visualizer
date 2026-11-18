#include "effects/sprite.h"
#include <assert.h>
#include <math.h>
#include <stddef.h>

// How much of the cover's solidity is always there and how much the beat
// adds. They sum to 1, so the preset's own opacity is the most it can ever
// reach: a knob that said "a third visible" must not become fully solid
// because the music got loud.
static const float HELD = 0.6f;
static const float ON_THE_BEAT = 0.4f;

// How hard the music pulls on the size and the turn, before the preset's
// audioGain scales it.
static const float BASS_SWELL = 0.15f;
static const float MID_TURN = 0.5f;

static float clamped(float value, float lowest, float highest) {
    if (value < lowest)
        return lowest;
    return value > highest ? highest : value;
}

SpritePlacement Sprite_PlacementFor(const FrameParams *params, int coverWidth,
                                    int coverHeight, int frameWidth,
                                    int frameHeight) {
    assert(params != NULL);

    const VisualKnobs *knobs = &params->visual;
    float gain = knobs->audioGain;

    // Solidity never exceeds what the preset asked for, so a beat brightens
    // the cover rather than overwhelming the frame.
    float pulse = clamped(gain * params->audio.beatPulse, 0.0f, 1.0f);
    float opacity =
        clamped(knobs->coverOpacity * (HELD + ON_THE_BEAT * pulse), 0.0f, 1.0f);

    // The height it spans is the knob; the width follows from the cover's own
    // proportions. Frame pixels are square here (512x384 shown at 1024x768),
    // so matching the ratio is all it takes to keep a cover from stretching.
    float spanY =
        knobs->coverSize * (1.0f + gain * BASS_SWELL * params->audio.bass);
    float halfHeight = spanY * (float)frameHeight / 2.0f;
    float ratio =
        coverHeight > 0 ? (float)coverWidth / (float)coverHeight : 1.0f;

    SpritePlacement placement = {
        // The offset runs -1..1 across the frame, as the warp's pivot does.
        .centreX = ((float)frameWidth - 1.0f) * (knobs->coverX + 1.0f) / 2.0f,
        .centreY = ((float)frameHeight - 1.0f) * (1.0f - knobs->coverY) / 2.0f,
        .halfWidth = halfHeight * ratio,
        .halfHeight = halfHeight,
        // Turned by the clock so it drifts on its own, and by the mids so it
        // answers the music. Taken from the frame's time rather than
        // accumulated, so this effect needs no state and a render of the same
        // track comes out the same every time.
        .radians = params->seconds * knobs->coverSpin +
                   gain * MID_TURN * params->audio.mid,
        .weight = (int)(opacity * FRAMEBUFFER_OPAQUE + 0.5f),
        .additive = knobs->coverAdditive,
    };
    return placement;
}

// The colour at `weight` of its brightness, each channel on its own and
// rounded so a full weight gives it back exactly.
static Color dimmed(Color colour, int weight) {
    Color scaled = 0;
    for (int shift = 0; shift <= 16; shift += 8) {
        unsigned channel = (colour >> shift) & 0xFFu;
        unsigned lit = (channel * (unsigned)weight + FRAMEBUFFER_OPAQUE / 2) /
                       FRAMEBUFFER_OPAQUE;
        scaled |= (Color)(lit > 0xFFu ? 0xFFu : lit) << shift;
    }
    return scaled;
}

static int lowest_of(float value, int limit) {
    if (value < 0.0f)
        return 0;
    return value > (float)limit ? limit : (int)value;
}

void Sprite_Apply(Framebuffer *fb, const Image *cover,
                  SpritePlacement placement) {
    assert(fb != NULL);

    if (cover == NULL || placement.weight <= 0 || placement.halfWidth <= 0.0f ||
        placement.halfHeight <= 0.0f)
        return;

    int coverWidth = Image_Width(cover);
    int coverHeight = Image_Height(cover);
    if (coverWidth <= 0 || coverHeight <= 0)
        return;

    // The box the picture can reach once turned. A rotated rectangle fits
    // inside the circle through its corners, so half its diagonal is the
    // furthest any part of it can be from the middle -- true at every angle,
    // which saves working the corners out per frame.
    float reach = sqrtf(placement.halfWidth * placement.halfWidth +
                        placement.halfHeight * placement.halfHeight);
    int left = lowest_of(placement.centreX - reach, Framebuffer_Width(fb) - 1);
    int right = lowest_of(placement.centreX + reach, Framebuffer_Width(fb) - 1);
    int top = lowest_of(placement.centreY - reach, Framebuffer_Height(fb) - 1);
    int bottom =
        lowest_of(placement.centreY + reach, Framebuffer_Height(fb) - 1);

    // Turning the frame's pixels back into the picture's own, which is the
    // opposite of turning the picture: asking "which part of the cover lands
    // here" fills every pixel exactly once, where drawing the cover forwards
    // would leave gaps between its pixels wherever it was enlarged.
    float turn = cosf(-placement.radians);
    float lift = sinf(-placement.radians);

    for (int y = top; y <= bottom; y++) {
        for (int x = left; x <= right; x++) {
            float dx = (float)x - placement.centreX;
            float dy = (float)y - placement.centreY;
            float alongX = dx * turn - dy * lift;
            float alongY = dx * lift + dy * turn;

            if (alongX < -placement.halfWidth || alongX > placement.halfWidth ||
                alongY < -placement.halfHeight || alongY > placement.halfHeight)
                continue;

            float acrossCover = (alongX / placement.halfWidth + 1.0f) / 2.0f *
                                (float)(coverWidth - 1);
            float downCover = (alongY / placement.halfHeight + 1.0f) / 2.0f *
                              (float)(coverHeight - 1);

            Color colour = 0;
            if (!Image_Sample(cover, acrossCover, downCover, &colour))
                continue;

            Pixel at = {x, y};
            if (placement.additive)
                // Scaled by the weight before it is added, or the opacity
                // knob would mean nothing in this mode: adding the cover's
                // full brightness every frame inside the feedback loop
                // saturates the frame to white whatever the preset asked
                // for. The burn-out guard caught this on the motes preset.
                Framebuffer_AddPixel(fb, at, dimmed(colour, placement.weight));
            else
                Framebuffer_BlendPixel(fb, at, colour, placement.weight);
        }
    }
}

static void sprite_render(void *state, Framebuffer *fb,
                          const FrameContext *frame) {
    (void)state;
    assert(fb != NULL && frame != NULL);

    const Image *cover = frame->params.cover;
    if (cover == NULL)
        return;

    Sprite_Apply(fb, cover,
                 Sprite_PlacementFor(&frame->params, Image_Width(cover),
                                     Image_Height(cover), Framebuffer_Width(fb),
                                     Framebuffer_Height(fb)));
}

const Plugin *Sprite_Plugin(void) {
    // Nothing to keep between frames: where the cover goes is worked out
    // from the frame's own time, so there is no state to create or free.
    static const Plugin plugin = {.name = "sprite", .Render = sprite_render};
    return &plugin;
}
