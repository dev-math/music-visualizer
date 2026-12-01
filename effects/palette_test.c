#include "core/plugin.h"
#include "draw/framebuffer.h"
#include "effects/palette.h"
#include "tests/check.h"

enum { WIDTH = 8, HEIGHT = 4 };

static const float TURN = 6.28318530717958647692f;
static const Color GREY = 0x808080;
static const Color RED = 0xFF0000;
static const Color BLUE = 0x0000FF;
static const Color WHITE = 0xFFFFFF;
static const Color BLACK_PIXEL = 0x000000;
static const Color NAVY = 0x000080;
static const Color YELLOW = 0xFFFF00;

static int channel(Color color, int shift) {
    return (int)((color >> shift) & 0xFFu);
}

static int red_of(Color c) { return channel(c, 16); }
static int green_of(Color c) { return channel(c, 8); }
static int blue_of(Color c) { return channel(c, 0); }

// Brightness, the way the rotation's own matrix weights it: this is the
// quantity a hue rotation is supposed to leave alone.
static int luma_of(Color color) {
    return (299 * red_of(color) + 587 * green_of(color) +
            114 * blue_of(color)) /
           1000;
}

static bool near_enough(int a, int b, int slack) {
    int difference = a - b;
    return (difference < 0 ? -difference : difference) <= slack;
}

// Turning by nothing is the common case -- a preset with no drift between
// beats -- and it must not shift the colours by a rounding error each frame,
// or a long trail would crawl away from its colour for free.
static int should_leave_a_colour_alone_when_not_turning(void) {
    CHECK(Palette_RotateHue(RED, 0.0f) == RED);
    CHECK(Palette_RotateHue(GREY, 0.0f) == GREY);
    CHECK(Palette_RotateHue(0x123456, 0.0f) == 0x123456);
    return CHECK_RESULT();
}

// Grey has no hue to turn. If a grey drifted, the whole frame would drift,
// because the feedback loop applies this again every frame.
typedef struct {
    const char *name;
    float radians;
} TurnCase;

static int should_keep_grey_grey(const TurnCase *c) {
    Color turned = Palette_RotateHue(GREY, c->radians);
    CHECK(near_enough(red_of(turned), 0x80, 2));
    CHECK(near_enough(green_of(turned), 0x80, 2));
    CHECK(near_enough(blue_of(turned), 0x80, 2));
    return CHECK_RESULT();
}

// The point of the effect: the hue actually moves, and it goes round in one
// direction. This rotation takes red towards magenta and blue first, then on
// through cyan to green -- which way round is a convention, but it has to be
// the same way round every time.
static int should_move_the_hue_round(void) {
    Color third = Palette_RotateHue(RED, TURN / 3.0f);
    CHECK(blue_of(third) > red_of(third));
    CHECK(blue_of(third) > green_of(third));

    Color twoThirds = Palette_RotateHue(RED, 2.0f * TURN / 3.0f);
    CHECK(green_of(twoThirds) > red_of(twoThirds));
    CHECK(green_of(twoThirds) > blue_of(twoThirds));
    return CHECK_RESULT();
}

// A full turn comes back where it started, which is what makes this safe to
// apply over and over inside the feedback loop: it cycles instead of running
// away to a saturated corner.
static int should_come_back_after_a_full_turn(void) {
    Color turned = Palette_RotateHue(0x4080C0, TURN);
    CHECK(near_enough(red_of(turned), 0x40, 3));
    CHECK(near_enough(green_of(turned), 0x80, 3));
    CHECK(near_enough(blue_of(turned), 0xC0, 3));
    return CHECK_RESULT();
}

// Thirty frames of turning must not brighten or darken the picture. The old
// per-channel tint failed exactly here: it multiplied, so a second of it
// drove every frame to one saturated hue.
static int should_hold_its_brightness_over_a_second(void) {
    Color colour = 0x3060A0;
    int before = luma_of(colour);
    for (int frame = 0; frame < 30; frame++)
        colour = Palette_RotateHue(colour, TURN / 30.0f);

    CHECK(near_enough(luma_of(colour), before, 12));
    return CHECK_RESULT();
}

static int should_turn_further_on_a_beat(void) {
    AudioFeatures quiet = {0};
    AudioFeatures beating = {.beat = true};

    CHECK(Palette_TurnFor(&quiet, 0.0f, 0.033f) == 0.0f);
    CHECK(Palette_TurnFor(&beating, 0.0f, 0.033f) > 0.0f);
    CHECK(Palette_TurnFor(&quiet, 1.0f, 0.033f) > 0.0f);
    // Drift is per second, so a longer frame turns further.
    CHECK(Palette_TurnFor(&quiet, 1.0f, 0.1f) >
          Palette_TurnFor(&quiet, 1.0f, 0.033f));
    return CHECK_RESULT();
}

// The cover's colours, as the frame's parameters carry them. Written out
// here rather than taken from a picture: what this file is about is what the
// tint does with a palette, and draw/image_test.c is where the palette comes
// from a picture.
static ImagePalette palette_of(Color first, Color second) {
    ImagePalette palette = {.colours = {first, second}, .count = 2};
    return palette;
}

static ImagePalette one_colour(Color only) {
    ImagePalette palette = {.colours = {only}, .count = 1};
    return palette;
}

// No cover is the common case -- most files have no picture, and the idle
// path has no track at all -- and it has to cost the frame nothing and
// change nothing.
static int should_leave_a_colour_alone_without_a_palette(void) {
    ImagePalette none = {0};
    CHECK(Palette_TintToward(RED, &none, FRAMEBUFFER_OPAQUE) == RED);
    CHECK(Palette_TintToward(GREY, &none, FRAMEBUFFER_OPAQUE / 2) == GREY);
    return CHECK_RESULT();
}

static int should_leave_a_colour_alone_at_no_weight(void) {
    ImagePalette blue = one_colour(BLUE);
    CHECK(Palette_TintToward(RED, &blue, 0) == RED);
    return CHECK_RESULT();
}

// All of the way lands exactly on the entry, when the entry is already at
// the pixel's brightness and so is used as it stands. 0x1C1C1C is the grey
// that is exactly as bright as a pure blue.
static int should_reach_the_entry_at_full_weight(void) {
    ImagePalette blue = one_colour(BLUE);
    CHECK(Palette_TintToward(0x1C1C1C, &blue, FRAMEBUFFER_OPAQUE) == BLUE);
    return CHECK_RESULT();
}

// Part of the way is part of the way, and exactly so. The entry here is the
// green that is as bright as a pure red, so nothing is scaled and what is
// left is the blend itself -- the rounding case from the gotchas, where a
// truncated weight comes back a shade short and drifts darker every frame
// it is applied.
static int should_blend_part_of_the_way(void) {
    ImagePalette green = one_colour(0x008200);
    Color halfway = Palette_TintToward(RED, &green, FRAMEBUFFER_OPAQUE / 2);

    CHECK(red_of(halfway) == 0x80);
    CHECK(green_of(halfway) == 0x41);
    CHECK(blue_of(halfway) == 0x00);
    return CHECK_RESULT();
}

// The rule that lets the pull be strong enough to see: a pixel changes
// COLOUR, not brightness. The worst case is a cover that is pure white --
// blended towards straight it would walk the whole frame to white inside the
// feedback loop, and the burn-out guard caught exactly that. Taken at the
// pixel's own brightness, white has no light to give: it only drains the
// colour out.
static int should_keep_the_pixels_own_brightness(void) {
    ImagePalette white = one_colour(WHITE);
    static const Color pixels[] = {0x203040, 0xFF0000, 0x3060A0, 0x808080};

    for (int at = 0; at < 4; at++) {
        Color tinted =
            Palette_TintToward(pixels[at], &white, FRAMEBUFFER_OPAQUE);
        CHECK_AND_FAIL(near_enough(luma_of(tinted), luma_of(pixels[at]), 2));
    }
    // Black has no hue to take and no brightness to keep.
    CHECK(Palette_TintToward(BLACK_PIXEL, &white, FRAMEBUFFER_OPAQUE) ==
          BLACK_PIXEL);
    return CHECK_RESULT();
}

// Which entry a pixel is pulled towards is the entry closest to it in
// brightness, so a dark corner of the frame goes to the cover's dark colour
// and a highlight to its bright one. Pulling everything towards the one
// dominant colour instead would flatten the frame to a single shade, and
// matching on brightness is what keeps the picture's own light and shade.
static int should_pick_the_entry_closest_in_brightness(void) {
    ImagePalette cover = palette_of(NAVY, YELLOW);

    Color dark = Palette_TintToward(0x101010, &cover, FRAMEBUFFER_OPAQUE);
    CHECK(blue_of(dark) > red_of(dark));
    CHECK(blue_of(dark) > green_of(dark));

    // The bright one has to find the SECOND entry: an effect that always
    // took the dominant colour would turn this blue as well.
    Color bright = Palette_TintToward(0xF0F0F0, &cover, FRAMEBUFFER_OPAQUE);
    CHECK(red_of(bright) > blue_of(bright));
    CHECK(green_of(bright) > blue_of(bright));
    return CHECK_RESULT();
}

// The guard that matters, because this runs INSIDE the feedback loop: a
// frame is tinted, fed back, and tinted again, hundreds of times. Pulling
// part of the way towards a colour is bounded by that colour, so no channel
// can ever climb past the brightest thing in play. A tint that multiplied or
// added instead would be at a saturated corner within a second.
static int should_not_run_away_over_many_frames(void) {
    ImagePalette cover = palette_of(0x204060, 0xC0A080);
    int brightest = 0xC0; // the brightest channel of the start or the cover
    Color colour = 0x3060A0;
    int before = luma_of(colour);

    for (int frame = 0; frame < 300; frame++) {
        colour = Palette_TintToward(colour, &cover, 25);
        CHECK_AND_FAIL(red_of(colour) <= brightest);
        CHECK_AND_FAIL(green_of(colour) <= brightest);
        CHECK_AND_FAIL(blue_of(colour) <= brightest);
    }
    // Ten seconds of it, and the pixel is no brighter or darker than it
    // started: rounding that leaked a bit a frame would show up here long
    // before it showed up on screen.
    CHECK(near_enough(luma_of(colour), before, 4));
    return CHECK_RESULT();
}

// A count outside the palette is a caller that built one wrongly, not a
// frame without a cover: it aborts rather than quietly reading whatever is
// in the unused entries.
static int should_abort_on_a_palette_that_cannot_be(void) {
    ImagePalette tooMany = {.colours = {RED}, .count = IMAGE_PALETTE_SIZE + 1};
    ImagePalette negative = {.colours = {RED}, .count = -1};

    CHECK_ABORTS(Palette_TintToward(GREY, &tooMany, 128));
    CHECK_ABORTS(Palette_TintToward(GREY, &negative, 128));
    CHECK_ABORTS(Palette_TintToward(GREY, NULL, 128));
    return CHECK_RESULT();
}

static void paint(Framebuffer *fb, Color color) {
    for (int y = 0; y < HEIGHT; y++)
        for (int x = 0; x < WIDTH; x++)
            Framebuffer_PutPixel(fb, (Pixel){x, y}, color);
}

static int count_pixels(const Framebuffer *fb, Color color) {
    int found = 0;
    const Color *pixels = Framebuffer_Pixels(fb);
    for (int i = 0; i < WIDTH * HEIGHT; i++)
        found += pixels[i] == color;
    return found;
}

// Through the chain: a frame nobody asked to turn comes back untouched, and
// a beat turns the whole of it.
static int should_run_as_a_plugin(void) {
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(fb != NULL);

    const Plugin *const plugins[] = {Palette_Plugin()};
    PluginChain *chain = PluginChain_Create(plugins, 1, WIDTH, HEIGHT);
    CHECK_AND_FAIL(chain != NULL);

    paint(fb, RED);
    FrameContext still = {.params = {.seconds = 1.0f}};
    PluginChain_Render(chain, fb, &still);
    CHECK(count_pixels(fb, RED) == WIDTH * HEIGHT);

    FrameContext beat = {.params = {.seconds = 1.1f, .audio = {.beat = true}}};
    PluginChain_Render(chain, fb, &beat);
    CHECK(count_pixels(fb, RED) == 0);

    PluginChain_Destroy(chain);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// The whole point of the slice, through the chain: the track's cover brings
// its colours, and the frame drifts towards them on its own -- no beat, no
// drift, nothing the preset asked for. The first frame still changes
// nothing, because no time has passed on it yet.
static int should_tint_the_frame_toward_the_cover_palette(void) {
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(fb != NULL);

    const Plugin *const plugins[] = {Palette_Plugin()};
    PluginChain *chain = PluginChain_Create(plugins, 1, WIDTH, HEIGHT);
    CHECK_AND_FAIL(chain != NULL);

    paint(fb, RED);
    ImagePalette cover = one_colour(BLUE);
    FrameContext first = {.params = {.seconds = 1.0f, .palette = cover}};
    PluginChain_Render(chain, fb, &first);
    CHECK(count_pixels(fb, RED) == WIDTH * HEIGHT);

    FrameContext later = {.params = {.seconds = 1.1f, .palette = cover}};
    PluginChain_Render(chain, fb, &later);
    Color moved = Framebuffer_Pixels(fb)[0];
    CHECK(count_pixels(fb, RED) == 0);
    CHECK(blue_of(moved) > 0);             // towards the cover's blue
    CHECK(red_of(moved) < 0xFF);           // and away from where it was
    CHECK(red_of(moved) > blue_of(moved)); // a step a frame, not a jump

    PluginChain_Destroy(chain);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

static int should_describe_itself_as_a_plugin(void) {
    const Plugin *plugin = Palette_Plugin();
    CHECK_AND_FAIL(plugin != NULL);
    CHECK(plugin->name != NULL);
    CHECK(plugin->Create != NULL);
    CHECK(plugin->Render != NULL);
    CHECK(plugin->Destroy != NULL);
    return CHECK_RESULT();
}

int main(void) {
    CHECK_RUN(should_leave_a_colour_alone_when_not_turning);

    static const TurnCase turns[] = {
        {.name = "a twelfth", .radians = 6.2831853f / 12.0f},
        {.name = "a quarter", .radians = 6.2831853f / 4.0f},
        {.name = "half way round", .radians = 6.2831853f / 2.0f},
        {.name = "backwards", .radians = -6.2831853f / 3.0f},
    };
    CHECK_EACH_CASE(turns, should_keep_grey_grey);

    CHECK_RUN(should_move_the_hue_round);
    CHECK_RUN(should_come_back_after_a_full_turn);
    CHECK_RUN(should_hold_its_brightness_over_a_second);
    CHECK_RUN(should_turn_further_on_a_beat);
    CHECK_RUN(should_leave_a_colour_alone_without_a_palette);
    CHECK_RUN(should_leave_a_colour_alone_at_no_weight);
    CHECK_RUN(should_reach_the_entry_at_full_weight);
    CHECK_RUN(should_blend_part_of_the_way);
    CHECK_RUN(should_keep_the_pixels_own_brightness);
    CHECK_RUN(should_pick_the_entry_closest_in_brightness);
    CHECK_RUN(should_not_run_away_over_many_frames);
    CHECK_RUN(should_abort_on_a_palette_that_cannot_be);
    CHECK_RUN(should_run_as_a_plugin);
    CHECK_RUN(should_tint_the_frame_toward_the_cover_palette);
    CHECK_RUN(should_describe_itself_as_a_plugin);
    return CHECK_RESULT();
}
