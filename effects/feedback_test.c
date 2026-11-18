#include "effects/feedback.h"
#include "tests/check.h"
#include <math.h>
#include <stddef.h>

enum { WIDTH = 32, HEIGHT = 16 };
static const Color RED = 0xFF0000;
static const Color WHITE = 0xFFFFFF;

static const FeedbackWarp IDENTITY = {
    .zoom = 1.0f, .radians = 0.0f, .decay = 1.0f};

static Color pixel_at(const Framebuffer *fb, int x, int y) {
    return Framebuffer_Pixels(fb)[y * Framebuffer_Width(fb) + x];
}

static void paint(Framebuffer *fb, Color color) {
    Color *pixels = Framebuffer_PixelsMutable(fb);
    for (int i = 0; i < Framebuffer_Width(fb) * Framebuffer_Height(fb); i++)
        pixels[i] = color;
}

// Nothing to zoom, turn or dim: the frame has to come through untouched, or
// every trail would drift even in silence.
static int should_reproduce_the_frame_unwarped(void) {
    Framebuffer *previous = Framebuffer_Create(WIDTH, HEIGHT);
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(previous != NULL && fb != NULL);

    // A pattern with a different value in every pixel, so a shift of even one
    // pixel in either direction shows up.
    Color *source = Framebuffer_PixelsMutable(previous);
    for (int i = 0; i < WIDTH * HEIGHT; i++)
        source[i] = (Color)(i * 7 + 3) & 0xFFFFFF;

    Feedback_Apply(fb, previous, IDENTITY);

    for (int i = 0; i < WIDTH * HEIGHT; i++)
        CHECK_AND_FAIL(Framebuffer_Pixels(fb)[i] == source[i]);

    Framebuffer_Destroy(fb);
    Framebuffer_Destroy(previous);
    return CHECK_RESULT();
}

typedef struct {
    const char *name;
    Color colour;
    float decay;
    Color expected;
} DecayCase;

// Each channel is dimmed on its own: a bright red must not leak into green.
static int should_dim_each_channel(const DecayCase *tc) {
    Framebuffer *previous = Framebuffer_Create(WIDTH, HEIGHT);
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(previous != NULL && fb != NULL);
    paint(previous, tc->colour);

    FeedbackWarp warp = {.zoom = 1.0f, .radians = 0.0f, .decay = tc->decay};
    Feedback_Apply(fb, previous, warp);

    CHECK(pixel_at(fb, WIDTH / 2, HEIGHT / 2) == tc->expected);

    Framebuffer_Destroy(fb);
    Framebuffer_Destroy(previous);
    return CHECK_RESULT();
}

// Half a pixel between two colours is their average: that is what makes a
// zoomed trail smooth instead of a staircase.
static int should_blend_between_two_pixels(void) {
    Framebuffer *fb = Framebuffer_Create(4, 1);
    CHECK_AND_FAIL(fb != NULL);
    Color *pixels = Framebuffer_PixelsMutable(fb);
    pixels[0] = 0x000000;
    pixels[1] = 0xFF0000;
    pixels[2] = 0x00FF00;
    pixels[3] = 0x000000;

    CHECK(Feedback_Sample(fb, 0.0f, 0.0f) == 0x000000);
    CHECK(Feedback_Sample(fb, 1.0f, 0.0f) == 0xFF0000);
    CHECK(Feedback_Sample(fb, 0.5f, 0.0f) == 0x800000);
    CHECK(Feedback_Sample(fb, 1.5f, 0.0f) == 0x808000);
    CHECK(Feedback_Sample(fb, 1.25f, 0.0f) == 0xBF4000);

    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// Past the border there is nothing to sample, so it reads black. Wrapping
// would drag the far edge of the frame into view.
static int should_read_black_outside_the_frame(void) {
    Framebuffer *fb = Framebuffer_Create(4, 4);
    CHECK_AND_FAIL(fb != NULL);
    paint(fb, WHITE);

    CHECK(Feedback_Sample(fb, -0.01f, 0.0f) == BLACK);
    CHECK(Feedback_Sample(fb, 0.0f, -1.0f) == BLACK);
    CHECK(Feedback_Sample(fb, 3.01f, 0.0f) == BLACK);
    CHECK(Feedback_Sample(fb, 0.0f, 4.0f) == BLACK);
    CHECK(Feedback_Sample(fb, 100.0f, 100.0f) == BLACK);
    // The last row and column are still inside.
    CHECK(Feedback_Sample(fb, 3.0f, 3.0f) == WHITE);

    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// Zooming in pulls the frame outward, so a shrunken source leaves the border
// black rather than repeating the edge.
static int should_fade_at_the_border_when_zooming(void) {
    Framebuffer *previous = Framebuffer_Create(16, 16);
    Framebuffer *fb = Framebuffer_Create(16, 16);
    CHECK_AND_FAIL(previous != NULL && fb != NULL);
    paint(previous, WHITE);

    FeedbackWarp wide = {.zoom = 4.0f, .radians = 0.0f, .decay = 1.0f};
    Feedback_Apply(fb, previous, wide);

    CHECK(pixel_at(fb, 8, 8) == WHITE); // the middle still came from inside
    CHECK(pixel_at(fb, 0, 0) == WHITE); // 4x zoom keeps the corners covered

    FeedbackWarp narrow = {.zoom = 0.2f, .radians = 0.0f, .decay = 1.0f};
    Feedback_Apply(fb, previous, narrow);
    CHECK(pixel_at(fb, 8, 8) == WHITE);
    CHECK(pixel_at(fb, 0, 0) == BLACK); // shrunk: the corner reaches outside

    Framebuffer_Destroy(fb);
    Framebuffer_Destroy(previous);
    return CHECK_RESULT();
}

// Half a turn puts a mark on the opposite side of the centre.
static int should_turn_the_frame(void) {
    static const float HALF_TURN = 3.14159265358979323846f;
    Framebuffer *previous = Framebuffer_Create(9, 9);
    Framebuffer *fb = Framebuffer_Create(9, 9);
    CHECK_AND_FAIL(previous != NULL && fb != NULL);
    paint(previous, BLACK);
    Framebuffer_PutPixel(previous, (Pixel){6, 4}, RED);

    FeedbackWarp turned = {.zoom = 1.0f, .radians = HALF_TURN, .decay = 1.0f};
    Feedback_Apply(fb, previous, turned);

    // Centre is (4, 4); (6, 4) maps to (2, 4).
    CHECK(pixel_at(fb, 2, 4) == RED);
    CHECK(pixel_at(fb, 6, 4) == BLACK);

    Framebuffer_Destroy(fb);
    Framebuffer_Destroy(previous);
    return CHECK_RESULT();
}

// The preset sets the resting motion and the music moves it from there.
static int should_be_driven_by_the_music(void) {
    AudioFeatures silent = {0};
    AudioFeatures loud = {
        .bass = 1.0f, .mid = 1.0f, .beat = true, .beatPulse = 1.0f};
    VisualKnobs drifting = {
        .zoomRate = 0.015f, .fade = 0.06f, .audioGain = 1.0f};

    FeedbackWarp quiet = Feedback_WarpFor(&drifting, &silent);
    FeedbackWarp driven = Feedback_WarpFor(&drifting, &loud);

    CHECK(quiet.zoom > 1.0f); // the preset's own drift, with no music
    CHECK(quiet.radians == 0.0f);
    CHECK(quiet.decay > 0.0f && quiet.decay < 1.0f);

    CHECK(driven.zoom > quiet.zoom);
    CHECK(driven.radians > quiet.radians);
    return CHECK_RESULT();
}

// The kick has to outlive the window the beat was detected in. `beat` is
// true for one window -- one 33 ms frame -- so a warp driven by the flag
// jumped for a single frame and was gone before anyone saw it. Driven by the
// pulse, a frame where the beat has already passed still carries most of the
// kick.
static int should_keep_kicking_after_the_beat_window(void) {
    VisualKnobs driven = {.audioGain = 1.0f};
    AudioFeatures onTheBeat = {.beat = true, .beatPulse = 1.0f};
    AudioFeatures justAfter = {.beat = false, .beatPulse = 0.7f};
    AudioFeatures wellAfter = {.beat = false, .beatPulse = 0.0f};

    FeedbackWarp kick = Feedback_WarpFor(&driven, &onTheBeat);
    FeedbackWarp easing = Feedback_WarpFor(&driven, &justAfter);
    FeedbackWarp settled = Feedback_WarpFor(&driven, &wellAfter);

    CHECK(kick.zoom > easing.zoom);
    CHECK(easing.zoom > settled.zoom);
    CHECK(kick.radians > easing.radians);
    CHECK(easing.radians > settled.radians);

    // And the flag on its own does nothing, so the one-frame flicker is
    // gone rather than merely joined by the pulse.
    AudioFeatures flagOnly = {.beat = true, .beatPulse = 0.0f};
    FeedbackWarp ignored = Feedback_WarpFor(&driven, &flagOnly);
    CHECK(ignored.zoom == settled.zoom);
    CHECK(ignored.radians == settled.radians);
    return CHECK_RESULT();
}

// A preset that asks for nothing gets nothing: no zoom, no turn, no fade.
// Zero has to mean "leave the frame alone", or every scene would need to
// remember to neutralise the chain.
static int should_leave_the_frame_alone_without_knobs(void) {
    VisualKnobs none = {0};
    AudioFeatures loud = {
        .bass = 1.0f, .mid = 1.0f, .beat = true, .beatPulse = 1.0f};

    FeedbackWarp warp = Feedback_WarpFor(&none, &loud);
    CHECK(warp.zoom == 1.0f);
    CHECK(warp.radians == 0.0f);
    CHECK(warp.decay == 1.0f);
    return CHECK_RESULT();
}

// audioGain is what makes a calm preset stay calm through a loud passage.
static int should_scale_the_music_by_the_presets_gain(void) {
    AudioFeatures loud = {
        .bass = 1.0f, .mid = 1.0f, .beat = true, .beatPulse = 1.0f};
    VisualKnobs calm = {.audioGain = 0.25f};
    VisualKnobs frantic = {.audioGain = 2.0f};

    FeedbackWarp gentle = Feedback_WarpFor(&calm, &loud);
    FeedbackWarp wild = Feedback_WarpFor(&frantic, &loud);

    CHECK(gentle.zoom > 1.0f && gentle.zoom < wild.zoom);
    CHECK(gentle.radians > 0.0f && gentle.radians < wild.radians);
    return CHECK_RESULT();
}

// The pivot is what lets a preset spin about a corner instead of the middle.
static int should_pivot_where_the_preset_asked(void) {
    enum { SIDE = 16 };
    Framebuffer *previous = Framebuffer_Create(SIDE, SIDE);
    Framebuffer *fb = Framebuffer_Create(SIDE, SIDE);
    CHECK_AND_FAIL(previous != NULL && fb != NULL);

    // One bright pixel in the top-left corner, and a zoom that pivots there:
    // the corner is the one point a zoom about it cannot move.
    Framebuffer_Clear(previous, BLACK);
    Framebuffer_PutPixel(previous, (Pixel){0, 0}, WHITE);

    FeedbackWarp corner = {
        .zoom = 2.0f, .decay = 1.0f, .pivotX = -1.0f, .pivotY = -1.0f};
    Feedback_Apply(fb, previous, corner);
    CHECK(Framebuffer_Pixels(fb)[0] == WHITE);

    // About the middle instead, that corner pixel is pulled away from it.
    FeedbackWarp middle = {.zoom = 2.0f, .decay = 1.0f};
    Feedback_Apply(fb, previous, middle);
    CHECK(Framebuffer_Pixels(fb)[0] != WHITE);

    Framebuffer_Destroy(previous);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// Drift pans the whole image: a frame full of colour, moved right, has to
// leave the left edge empty.
static int should_pan_the_frame_by_the_drift(void) {
    enum { SIDE = 16 };
    Framebuffer *previous = Framebuffer_Create(SIDE, SIDE);
    Framebuffer *fb = Framebuffer_Create(SIDE, SIDE);
    CHECK_AND_FAIL(previous != NULL && fb != NULL);

    Framebuffer_Clear(previous, WHITE);
    FeedbackWarp rightwards = {
        .zoom = 1.0f, .decay = 1.0f, .driftX = 4.0f / SIDE};
    Feedback_Apply(fb, previous, rightwards);

    const Color *pixels = Framebuffer_Pixels(fb);
    CHECK(pixels[0] == BLACK);        // nothing has moved in yet
    CHECK(pixels[SIDE / 2] == WHITE); // the middle is still covered

    Framebuffer_Destroy(previous);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

static int should_abort_on_mismatched_frames(void) {
    Framebuffer *fb = Framebuffer_Create(8, 8);
    Framebuffer *other = Framebuffer_Create(8, 4);
    CHECK_AND_FAIL(fb != NULL && other != NULL);

    CHECK_ABORTS(Feedback_Apply(fb, other, IDENTITY));
    CHECK_ABORTS(Feedback_Apply(fb, fb, IDENTITY)); // in place would self-read
    FeedbackWarp collapsed = {.zoom = 0.0f, .radians = 0.0f, .decay = 1.0f};
    CHECK_ABORTS(Feedback_Apply(fb, other, collapsed));

    Framebuffer_Destroy(other);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// The descriptor the core will run: it keeps no state, so Create and Destroy
// stay empty and only Render has to be there.
static int should_describe_itself_as_a_plugin(void) {
    const Plugin *plugin = Feedback_Plugin();
    CHECK_AND_FAIL(plugin != NULL);
    CHECK(plugin->name != NULL);
    CHECK(plugin->Render != NULL);
    CHECK(plugin->Create == NULL);
    CHECK(plugin->Destroy == NULL);
    return CHECK_RESULT();
}

// Through the chain, the way the pipeline will call it.
static int should_run_through_a_chain(void) {
    Framebuffer *previous = Framebuffer_Create(WIDTH, HEIGHT);
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(previous != NULL && fb != NULL);
    paint(previous, WHITE);
    paint(fb, BLACK);

    const Plugin *const plugins[] = {Feedback_Plugin()};
    PluginChain *chain = PluginChain_Create(plugins, 1, WIDTH, HEIGHT);
    CHECK_AND_FAIL(chain != NULL);

    // The chain does what the preset asks of it, so the preset has to ask
    // for something: the fade is what makes this frame darker than the last.
    FrameContext frame = {
        .params = {.seconds = 1.0f,
                   .visual = {.zoomRate = 0.015f, .fade = 0.06f}},
        .previous = previous};
    PluginChain_Render(chain, fb, &frame);

    // Dimmed, so no longer white, but the middle is still lit.
    Color middle = pixel_at(fb, WIDTH / 2, HEIGHT / 2);
    CHECK(middle != BLACK);
    CHECK(middle != WHITE);

    PluginChain_Destroy(chain);
    Framebuffer_Destroy(fb);
    Framebuffer_Destroy(previous);
    return CHECK_RESULT();
}

int main(void) {
    static const DecayCase decays[] = {
        {"nothing survives", 0xFF8040, 0.0f, 0x000000},
        {"half of each channel", 0x804020, 0.5f, 0x402010},
        {"red does not leak into green", 0xFF0000, 0.5f, 0x7F0000},
        {"everything survives", 0x123456, 1.0f, 0x123456},
    };

    CHECK_RUN(should_reproduce_the_frame_unwarped);
    CHECK_EACH_CASE(decays, should_dim_each_channel);
    CHECK_RUN(should_blend_between_two_pixels);
    CHECK_RUN(should_read_black_outside_the_frame);
    CHECK_RUN(should_fade_at_the_border_when_zooming);
    CHECK_RUN(should_turn_the_frame);
    CHECK_RUN(should_be_driven_by_the_music);
    CHECK_RUN(should_abort_on_mismatched_frames);
    CHECK_RUN(should_describe_itself_as_a_plugin);
    CHECK_RUN(should_run_through_a_chain);
    CHECK_RUN(should_keep_kicking_after_the_beat_window);
    CHECK_RUN(should_leave_the_frame_alone_without_knobs);
    CHECK_RUN(should_scale_the_music_by_the_presets_gain);
    CHECK_RUN(should_pivot_where_the_preset_asked);
    CHECK_RUN(should_pan_the_frame_by_the_drift);

    return CHECK_RESULT();
}
