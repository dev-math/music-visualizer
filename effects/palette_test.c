#include "core/plugin.h"
#include "draw/framebuffer.h"
#include "effects/palette.h"
#include "tests/check.h"

enum { WIDTH = 8, HEIGHT = 4 };

static const float TURN = 6.28318530717958647692f;
static const Color GREY = 0x808080;
static const Color RED = 0xFF0000;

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
    CHECK_RUN(should_run_as_a_plugin);
    CHECK_RUN(should_describe_itself_as_a_plugin);
    return CHECK_RESULT();
}
