#include "core/plugin.h"
#include "draw/framebuffer.h"
#include "draw/image.h"
#include "effects/sprite.h"
#include "tests/check.h"
#include <math.h>
#include <stddef.h>

enum { WIDTH = 32, HEIGHT = 24, COVER = 4 };

static const Color UNDER = 0x202020;
static const Color COVER_COLOUR = 0xFF0000;

static Color pixel_at(const Framebuffer *fb, int x, int y) {
    return Framebuffer_Pixels(fb)[y * Framebuffer_Width(fb) + x];
}

static void paint(Framebuffer *fb, Color colour) {
    Framebuffer_Clear(fb, colour);
}

static Image *flat_cover_of(int width, int height) {
    Image *cover = Image_Create(width, height);
    if (cover == NULL)
        return NULL;
    for (int i = 0; i < width * height; i++)
        Image_PixelsMutable(cover)[i] = COVER_COLOUR;
    return cover;
}

static Image *flat_cover(void) { return flat_cover_of(COVER, COVER); }

static int untouched_pixels(const Framebuffer *fb) {
    int count = 0;
    for (int y = 0; y < HEIGHT; y++)
        for (int x = 0; x < WIDTH; x++)
            count += pixel_at(fb, x, y) == UNDER;
    return count;
}

// A backdrop, so every pixel of the frame has the cover in it -- including
// the corners, which is exactly what the old sized-and-turned sprite could
// never reach.
static int should_fill_the_whole_frame(void) {
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    Image *cover = flat_cover();
    CHECK_AND_FAIL(fb != NULL && cover != NULL);

    paint(fb, UNDER);
    Sprite_Apply(fb, cover, Sprite_PlacementFor(COVER, COVER, WIDTH, HEIGHT));

    CHECK(untouched_pixels(fb) == 0);
    CHECK(pixel_at(fb, 0, 0) != UNDER);
    CHECK(pixel_at(fb, WIDTH - 1, 0) != UNDER);
    CHECK(pixel_at(fb, 0, HEIGHT - 1) != UNDER);
    CHECK(pixel_at(fb, WIDTH - 1, HEIGHT - 1) != UNDER);

    Image_Destroy(cover);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// A quarter of the way from the frame to the cover, and no further: the
// geometry has to stay readable through it.
static int should_blend_at_a_quarter(void) {
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    Image *cover = flat_cover();
    CHECK_AND_FAIL(fb != NULL && cover != NULL);

    paint(fb, UNDER);
    Sprite_Apply(fb, cover, Sprite_PlacementFor(COVER, COVER, WIDTH, HEIGHT));

    // 0x20 under, 0xFF of cover, a quarter of the way along: 0x20 + (0xFF -
    // 0x20) / 4 = 0x58. Within one, for the rounding.
    Color middle = pixel_at(fb, WIDTH / 2, HEIGHT / 2);
    unsigned red = (middle >> 16) & 0xFFu;
    CHECK(red >= 0x57u && red <= 0x59u);

    // The cover has no green or blue, so those channels fall a quarter of
    // the way towards nothing rather than staying put.
    unsigned green = (middle >> 8) & 0xFFu;
    CHECK(green >= 0x17u && green <= 0x19u);

    Image_Destroy(cover);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// No cover is the ordinary case: most files carry none, and the idle path has
// no track at all. It must not be a special case anybody has to remember.
static int should_leave_the_frame_alone_without_a_cover(void) {
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(fb != NULL);

    paint(fb, UNDER);
    Sprite_Apply(fb, NULL, Sprite_PlacementFor(COVER, COVER, WIDTH, HEIGHT));

    CHECK(untouched_pixels(fb) == WIDTH * HEIGHT);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// The cover's proportions survive being made to fill a frame of another
// shape: it is scaled by one number, not stretched to fit. Squaring up a
// rectangular cover is the mistake that stays invisible on the square covers
// most tracks carry.
typedef struct {
    const char *name;
    int coverWidth, coverHeight;
} ShapeCase;

static int should_keep_the_covers_proportions(const ShapeCase *tc) {
    SpritePlacement placement =
        Sprite_PlacementFor(tc->coverWidth, tc->coverHeight, WIDTH, HEIGHT);

    float wanted = (float)tc->coverWidth / (float)tc->coverHeight;
    float got = placement.halfWidth / placement.halfHeight;
    CHECK(fabsf(got - wanted) < 0.001f);

    // And it still covers the frame in both directions, whichever way it had
    // to be scaled to get there.
    CHECK(placement.halfWidth * 2.0f >= (float)WIDTH - 1.0f);
    CHECK(placement.halfHeight * 2.0f >= (float)HEIGHT - 1.0f);
    return CHECK_RESULT();
}

// Filling rather than fitting: a cover of the wrong shape overhangs the
// frame and is cropped, instead of leaving bars down the sides.
static int should_crop_rather_than_letterbox(void) {
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    // Twice as wide as it is tall, against a frame that is 4:3.
    Image *cover = flat_cover_of(16, 8);
    CHECK_AND_FAIL(fb != NULL && cover != NULL);

    paint(fb, UNDER);
    Sprite_Apply(fb, cover, Sprite_PlacementFor(16, 8, WIDTH, HEIGHT));

    CHECK(untouched_pixels(fb) == 0);

    SpritePlacement placement = Sprite_PlacementFor(16, 8, WIDTH, HEIGHT);
    // Height is what had to stretch to cover, so the width overhangs.
    CHECK(placement.halfWidth * 2.0f > (float)WIDTH);

    Image_Destroy(cover);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// The whole point of the rewrite: the backdrop holds still. Nothing about
// where it lands depends on the music or the clock, so there is nothing for
// a frame to pass in -- which is checked here by the signature taking only
// sizes, and by the same sizes always giving the same answer.
static int should_not_move_between_frames(void) {
    SpritePlacement first = Sprite_PlacementFor(COVER, COVER, WIDTH, HEIGHT);
    SpritePlacement later = Sprite_PlacementFor(COVER, COVER, WIDTH, HEIGHT);

    CHECK(first.centreX == later.centreX);
    CHECK(first.centreY == later.centreY);
    CHECK(first.halfWidth == later.halfWidth);
    CHECK(first.halfHeight == later.halfHeight);
    CHECK(first.weight == later.weight);

    // Centred, and at the one weight the module names.
    CHECK(fabsf(first.centreX - ((float)WIDTH - 1.0f) / 2.0f) < 0.001f);
    CHECK(fabsf(first.centreY - ((float)HEIGHT - 1.0f) / 2.0f) < 0.001f);
    CHECK(first.weight == (int)(SPRITE_OPACITY * FRAMEBUFFER_OPAQUE + 0.5f));
    return CHECK_RESULT();
}

static int should_abort_on_a_size_that_cannot_be_placed(void) {
    Image *cover = flat_cover();
    CHECK_AND_FAIL(cover != NULL);
    SpritePlacement placement = {
        .halfWidth = 4.0f, .halfHeight = 4.0f, .weight = FRAMEBUFFER_OPAQUE};
    CHECK_ABORTS(Sprite_Apply(NULL, cover, placement));
    CHECK_ABORTS(Sprite_PlacementFor(0, COVER, WIDTH, HEIGHT));
    CHECK_ABORTS(Sprite_PlacementFor(COVER, 0, WIDTH, HEIGHT));
    CHECK_ABORTS(Sprite_PlacementFor(COVER, COVER, 0, HEIGHT));
    CHECK_ABORTS(Sprite_PlacementFor(COVER, COVER, WIDTH, 0));
    Image_Destroy(cover);
    return CHECK_RESULT();
}

static int should_describe_itself_as_a_plugin(void) {
    const Plugin *plugin = Sprite_Plugin();
    CHECK_AND_FAIL(plugin != NULL);
    CHECK(plugin->name != NULL);
    CHECK(plugin->Render != NULL);
    // Nothing to keep between frames, so nothing to create or free.
    CHECK(plugin->Create == NULL);
    CHECK(plugin->Destroy == NULL);
    return CHECK_RESULT();
}

// Through a real chain, which is what proves the plugin is wired correctly
// and owns nothing it fails to give back.
static int should_run_through_a_chain(void) {
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    Framebuffer *previous = Framebuffer_Create(WIDTH, HEIGHT);
    Image *cover = flat_cover();
    CHECK_AND_FAIL(fb != NULL && previous != NULL && cover != NULL);

    const Plugin *const plugins[] = {Sprite_Plugin()};
    PluginChain *chain = PluginChain_Create(plugins, 1, WIDTH, HEIGHT);
    CHECK_AND_FAIL(chain != NULL);

    paint(fb, UNDER);
    FrameContext frame = {.params = {.cover = cover}, .previous = previous};
    PluginChain_Render(chain, fb, &frame);
    CHECK(untouched_pixels(fb) == 0);

    // And with no cover on the frame it does nothing, rather than reaching
    // for a pointer that is not there.
    paint(fb, UNDER);
    FrameContext bare = {.previous = previous};
    PluginChain_Render(chain, fb, &bare);
    CHECK(untouched_pixels(fb) == WIDTH * HEIGHT);

    PluginChain_Destroy(chain);
    Image_Destroy(cover);
    Framebuffer_Destroy(previous);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

int main(void) {
    CHECK_RUN(should_fill_the_whole_frame);
    CHECK_RUN(should_blend_at_a_quarter);
    CHECK_RUN(should_leave_the_frame_alone_without_a_cover);

    static const ShapeCase shapes[] = {
        {.name = "a square cover", .coverWidth = 8, .coverHeight = 8},
        {.name = "wider than it is tall", .coverWidth = 16, .coverHeight = 8},
        {.name = "taller than it is wide", .coverWidth = 8, .coverHeight = 16},
    };
    CHECK_EACH_CASE(shapes, should_keep_the_covers_proportions);

    CHECK_RUN(should_crop_rather_than_letterbox);
    CHECK_RUN(should_not_move_between_frames);
    CHECK_RUN(should_abort_on_a_size_that_cannot_be_placed);
    CHECK_RUN(should_describe_itself_as_a_plugin);
    CHECK_RUN(should_run_through_a_chain);
    return CHECK_RESULT();
}
