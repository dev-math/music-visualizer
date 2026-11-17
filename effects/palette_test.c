#include "effects/palette.h"
#include "effects/registry.h"
#include "tests/check.h"
#include <stdlib.h>

enum { WIDTH = 8, HEIGHT = 4 };
static const Color GREY = 0x808080;

static unsigned channel(Color color, int shift) {
    return (color >> shift) & 0xFF;
}

static unsigned brightness(Color color) {
    return channel(color, 0) + channel(color, 8) + channel(color, 16);
}

// Black has nothing to tint. If it drifted, the feedback loop would fill the
// screen with colour even when nothing was drawn.
static int should_leave_black_alone(void) {
    for (int step = 0; step < PALETTE_STEPS; step++) {
        CHECK_AND_FAIL(Palette_Map(BLACK, step, 0.0f) == BLACK);
        CHECK_AND_FAIL(Palette_Map(BLACK, step, 0.5f) == BLACK);
        CHECK_AND_FAIL(Palette_Map(BLACK, step, 1.0f) == BLACK);
    }
    return CHECK_RESULT();
}

// Every tint has to keep a grey's overall brightness, or the palette would
// dim the frame a little on each pass and the trails would die out.
static int should_keep_grey_as_bright(void) {
    unsigned original = brightness(GREY);
    for (int step = 0; step < PALETTE_STEPS; step++) {
        for (int tenth = 0; tenth <= 10; tenth++) {
            Color tinted = Palette_Map(GREY, step, (float)tenth / 10.0f);
            unsigned after = brightness(tinted);
            // Within a few units: the only loss is rounding per channel.
            CHECK_AND_FAIL(after + 4 > original && after < original + 4);
        }
    }
    return CHECK_RESULT();
}

// A tint has to actually change the colour, or the whole effect is a no-op.
static int should_shift_the_colour(void) {
    Color warm = Palette_Map(GREY, 0, 0.0f);
    Color cool = Palette_Map(GREY, 2, 0.0f);

    CHECK(warm != GREY);
    CHECK(cool != GREY);
    CHECK(channel(warm, 16) > channel(warm, 0)); // warm: more red than blue
    CHECK(channel(cool, 0) > channel(cool, 16)); // cool: more blue than red
    return CHECK_RESULT();
}

// The same inputs must always give the same output: the mapping holds no
// state of its own, so a frame can be reproduced from its parameters.
static int should_be_a_pure_function(void) {
    CHECK(Palette_Map(0x336699, 1, 0.25f) == Palette_Map(0x336699, 1, 0.25f));
    CHECK(Palette_Map(0x336699, 1, 0.25f) != Palette_Map(0x336699, 2, 0.25f));
    return CHECK_RESULT();
}

// A full mix lands exactly on the next step, so sliding between tints has no
// seam where it wraps.
static int should_reach_the_next_step_at_a_full_mix(void) {
    for (int step = 0; step < PALETTE_STEPS; step++) {
        int next = (step + 1) % PALETTE_STEPS;
        CHECK_AND_FAIL(Palette_Map(GREY, step, 1.0f) ==
                       Palette_Map(GREY, next, 0.0f));
    }
    return CHECK_RESULT();
}

static int should_advance_only_on_a_beat(void) {
    AudioFeatures quiet = {0};
    AudioFeatures hit = {.beat = true};

    CHECK(Palette_Advance(0, &quiet) == 0);
    CHECK(Palette_Advance(2, &quiet) == 2);
    CHECK(Palette_Advance(0, &hit) == 1);
    CHECK(Palette_Advance(PALETTE_STEPS - 1, &hit) == 0); // wraps
    return CHECK_RESULT();
}

static int should_abort_on_a_step_out_of_range(void) {
    AudioFeatures quiet = {0};
    CHECK_ABORTS(Palette_Map(GREY, PALETTE_STEPS, 0.0f));
    CHECK_ABORTS(Palette_Map(GREY, -1, 0.0f));
    CHECK_ABORTS(Palette_Map(GREY, 0, 1.5f));
    CHECK_ABORTS(Palette_Advance(PALETTE_STEPS, &quiet));
    return CHECK_RESULT();
}

static int should_run_as_a_plugin(void) {
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(fb != NULL);
    Color *pixels = Framebuffer_PixelsMutable(fb);
    for (int i = 0; i < WIDTH * HEIGHT; i++)
        pixels[i] = GREY;

    const Plugin *const plugins[] = {Palette_Plugin()};
    PluginChain *chain = PluginChain_Create(plugins, 1, WIDTH, HEIGHT);
    CHECK_AND_FAIL(chain != NULL);

    FrameContext frame = {.params = {.audio = {.beat = true}},
                          .previous = NULL};
    PluginChain_Render(chain, fb, &frame);
    CHECK(Framebuffer_Pixels(fb)[0] != GREY);

    PluginChain_Destroy(chain);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// The chain the app actually runs: it must build, name its members and pass
// a frame through without the core ever knowing what is in it.
static int should_build_the_default_chain(void) {
    int count = 0;
    const Plugin *const *plugins = Effects_Default(&count);
    CHECK_AND_FAIL(plugins != NULL);
    CHECK_AND_FAIL(count == 3);

    for (int i = 0; i < count; i++) {
        CHECK_AND_FAIL(plugins[i] != NULL);
        CHECK_AND_FAIL(plugins[i]->name != NULL);
        CHECK_AND_FAIL(plugins[i]->Render != NULL);
    }

    Framebuffer *previous = Framebuffer_Create(WIDTH, HEIGHT);
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(previous != NULL && fb != NULL);
    Framebuffer_Clear(previous, GREY);

    PluginChain *chain = PluginChain_Create(plugins, count, WIDTH, HEIGHT);
    CHECK_AND_FAIL(chain != NULL);
    FrameContext frame = {.params = {.seconds = 1.0f}, .previous = previous};
    PluginChain_Render(chain, fb, &frame);
    CHECK(Framebuffer_Pixels(fb)[0] != BLACK); // the grey came through warped

    PluginChain_Destroy(chain);
    Framebuffer_Destroy(fb);
    Framebuffer_Destroy(previous);
    return CHECK_RESULT();
}

int main(void) {
    CHECK_RUN(should_leave_black_alone);
    CHECK_RUN(should_keep_grey_as_bright);
    CHECK_RUN(should_shift_the_colour);
    CHECK_RUN(should_be_a_pure_function);
    CHECK_RUN(should_reach_the_next_step_at_a_full_mix);
    CHECK_RUN(should_advance_only_on_a_beat);
    CHECK_RUN(should_abort_on_a_step_out_of_range);
    CHECK_RUN(should_run_as_a_plugin);
    CHECK_RUN(should_build_the_default_chain);
    return CHECK_RESULT();
}
