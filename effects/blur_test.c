#include "effects/blur.h"
#include "tests/check.h"
#include <stdlib.h>

enum { WIDTH = 16, HEIGHT = 9 };
static const Color GREY = 0x404040;
static const Color WHITE = 0xFFFFFF;

static Color pixel_at(const Framebuffer *fb, int x, int y) {
    return Framebuffer_Pixels(fb)[y * Framebuffer_Width(fb) + x];
}

static unsigned channel(Color color, int shift) {
    return (color >> shift) & 0xFF;
}

static long total_brightness(const Framebuffer *fb) {
    long total = 0;
    const Color *pixels = Framebuffer_Pixels(fb);
    for (int i = 0; i < Framebuffer_Width(fb) * Framebuffer_Height(fb); i++)
        for (int shift = 0; shift <= 16; shift += 8)
            total += channel(pixels[i], shift);
    return total;
}

static void paint(Framebuffer *fb, Color color) {
    Color *pixels = Framebuffer_PixelsMutable(fb);
    for (int i = 0; i < Framebuffer_Width(fb) * Framebuffer_Height(fb); i++)
        pixels[i] = color;
}

// Nothing to smooth: a flat area must come out exactly as it went in, edges
// included. If it drifted even by one, the feedback loop would run away with
// it over a few hundred frames.
static int should_leave_a_flat_frame_alone(void) {
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    Color *scratch = malloc(WIDTH * HEIGHT * sizeof(Color));
    CHECK_AND_FAIL(fb != NULL && scratch != NULL);
    paint(fb, GREY);

    for (int pass = 0; pass < 20; pass++)
        Blur_Apply(fb, scratch);

    for (int i = 0; i < WIDTH * HEIGHT; i++)
        CHECK_AND_FAIL(Framebuffer_Pixels(fb)[i] == GREY);

    free(scratch);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// A single lit pixel must spread evenly: a kernel that leaned one way would
// drag the whole image across the screen as the feedback loop repeated it.
static int should_spread_a_point_symmetrically(void) {
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    Color *scratch = malloc(WIDTH * HEIGHT * sizeof(Color));
    CHECK_AND_FAIL(fb != NULL && scratch != NULL);
    paint(fb, BLACK);
    Framebuffer_PutPixel(fb, (Pixel){8, 4}, WHITE);

    Blur_Apply(fb, scratch);

    Color centre = pixel_at(fb, 8, 4);
    CHECK(centre != BLACK);
    CHECK(pixel_at(fb, 7, 4) == pixel_at(fb, 9, 4));
    CHECK(pixel_at(fb, 8, 3) == pixel_at(fb, 8, 5));
    CHECK(pixel_at(fb, 7, 3) == pixel_at(fb, 9, 5));
    CHECK(pixel_at(fb, 9, 3) == pixel_at(fb, 7, 5));
    // The middle keeps the most of it, and the neighbours got some.
    CHECK(channel(centre, 0) > channel(pixel_at(fb, 7, 4), 0));
    CHECK(channel(pixel_at(fb, 7, 4), 0) > 0);
    free(scratch);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// Blurring moves light around; it must not create or destroy much of it.
static int should_conserve_brightness(void) {
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    Color *scratch = malloc(WIDTH * HEIGHT * sizeof(Color));
    CHECK_AND_FAIL(fb != NULL && scratch != NULL);
    paint(fb, BLACK);
    for (int x = 4; x < 12; x++)
        for (int y = 2; y < 7; y++)
            Framebuffer_PutPixel(fb, (Pixel){x, y}, 0x808080);

    long before = total_brightness(fb);
    Blur_Apply(fb, scratch);
    long after = total_brightness(fb);

    // Within a percent: the only loss is the rounding in each tap.
    CHECK(after > before - before / 100);
    CHECK(after < before + before / 100);

    free(scratch);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// At the border the kernel reuses the edge pixel. Reading black from outside
// would ring the image in a dark frame, which the feedback zoom would then
// pull inward as a growing vignette.
static int should_clamp_at_the_edges(void) {
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    Color *scratch = malloc(WIDTH * HEIGHT * sizeof(Color));
    CHECK_AND_FAIL(fb != NULL && scratch != NULL);
    paint(fb, BLACK);
    for (int y = 0; y < HEIGHT; y++)
        Framebuffer_PutPixel(fb, (Pixel){0, y}, WHITE);

    Blur_Apply(fb, scratch);

    // The lit column keeps most of its light rather than losing half of it
    // to an imaginary black column to its left.
    CHECK(channel(pixel_at(fb, 0, 4), 0) > 170);
    CHECK(channel(pixel_at(fb, 1, 4), 0) > 0);
    // Corners are on two clamped edges at once and must stay just as bright.
    CHECK(pixel_at(fb, 0, 0) == pixel_at(fb, 0, HEIGHT - 1));
    CHECK(pixel_at(fb, 0, 0) == pixel_at(fb, 0, 4));

    free(scratch);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// Through the chain, which is also what proves the scratch buffer is sized,
// owned and freed properly: the sanitiser build fails the run otherwise.
static int should_run_as_a_plugin(void) {
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(fb != NULL);
    paint(fb, BLACK);
    Framebuffer_PutPixel(fb, (Pixel){8, 4}, WHITE);

    const Plugin *const plugins[] = {Blur_Plugin()};
    PluginChain *chain = PluginChain_Create(plugins, 1, WIDTH, HEIGHT);
    CHECK_AND_FAIL(chain != NULL);
    CHECK(Blur_Plugin()->Create != NULL);
    CHECK(Blur_Plugin()->Destroy != NULL);

    // How soft the frame is, is the preset's call, so it has to ask for the
    // pass before anything is spread.
    FrameContext frame = {.params = {.visual = {.blurPasses = 1}},
                          .previous = NULL};
    PluginChain_Render(chain, fb, &frame);
    CHECK(pixel_at(fb, 7, 4) != BLACK);

    PluginChain_Destroy(chain);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

static int should_abort_without_scratch(void) {
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(fb != NULL);
    CHECK_ABORTS(Blur_Apply(fb, NULL));
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// A preset that wants a sharp picture gets the frame back untouched, and
// pays nothing for the pass it did not ask for.
static int should_leave_the_frame_alone_without_a_pass(void) {
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(fb != NULL);
    paint(fb, BLACK);
    Framebuffer_PutPixel(fb, (Pixel){8, 4}, WHITE);

    const Plugin *const plugins[] = {Blur_Plugin()};
    PluginChain *chain = PluginChain_Create(plugins, 1, WIDTH, HEIGHT);
    CHECK_AND_FAIL(chain != NULL);

    FrameContext frame = {.params = {0}, .previous = NULL};
    PluginChain_Render(chain, fb, &frame);

    CHECK(pixel_at(fb, 8, 4) == WHITE);
    CHECK(pixel_at(fb, 7, 4) == BLACK);

    PluginChain_Destroy(chain);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// Two passes spread the light further than one: that is the whole of what
// the knob means.
static int should_spread_further_with_a_second_pass(void) {
    Framebuffer *once = Framebuffer_Create(WIDTH, HEIGHT);
    Framebuffer *twice = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(once != NULL && twice != NULL);
    paint(once, BLACK);
    paint(twice, BLACK);
    Framebuffer_PutPixel(once, (Pixel){8, 4}, WHITE);
    Framebuffer_PutPixel(twice, (Pixel){8, 4}, WHITE);

    const Plugin *const plugins[] = {Blur_Plugin()};
    PluginChain *chain = PluginChain_Create(plugins, 1, WIDTH, HEIGHT);
    CHECK_AND_FAIL(chain != NULL);

    FrameContext single = {.params = {.visual = {.blurPasses = 1}}};
    FrameContext doubled = {.params = {.visual = {.blurPasses = 2}}};
    PluginChain_Render(chain, once, &single);
    PluginChain_Render(chain, twice, &doubled);

    // Two pixels out, only the twice-blurred frame has reached.
    CHECK(pixel_at(once, 6, 4) == BLACK);
    CHECK(pixel_at(twice, 6, 4) != BLACK);

    PluginChain_Destroy(chain);
    Framebuffer_Destroy(once);
    Framebuffer_Destroy(twice);
    return CHECK_RESULT();
}

int main(void) {
    CHECK_RUN(should_leave_a_flat_frame_alone);
    CHECK_RUN(should_spread_a_point_symmetrically);
    CHECK_RUN(should_conserve_brightness);
    CHECK_RUN(should_clamp_at_the_edges);
    CHECK_RUN(should_run_as_a_plugin);
    CHECK_RUN(should_leave_the_frame_alone_without_a_pass);
    CHECK_RUN(should_spread_further_with_a_second_pass);
    CHECK_RUN(should_abort_without_scratch);
    return CHECK_RESULT();
}
