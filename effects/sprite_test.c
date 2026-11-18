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

static Image *flat_cover(void) {
    Image *cover = Image_Create(COVER, COVER);
    if (cover == NULL)
        return NULL;
    for (int i = 0; i < COVER * COVER; i++)
        Image_PixelsMutable(cover)[i] = COVER_COLOUR;
    return cover;
}

static int painted_pixels(const Framebuffer *fb) {
    int count = 0;
    for (int y = 0; y < HEIGHT; y++)
        for (int x = 0; x < WIDTH; x++)
            count += pixel_at(fb, x, y) != UNDER;
    return count;
}

// A cover that is asked for lands in the middle of the frame, covers roughly
// the share of it the knob asked for, and leaves the rest alone.
static int should_lay_the_cover_into_the_frame(void) {
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    Image *cover = flat_cover();
    CHECK_AND_FAIL(fb != NULL && cover != NULL);

    FrameParams params = {.visual = {.coverOpacity = 1.0f, .coverSize = 0.5f}};
    paint(fb, UNDER);
    Sprite_Apply(fb, cover,
                 Sprite_PlacementFor(&params, COVER, COVER, WIDTH, HEIGHT));

    // The middle is the cover. Mostly, not entirely: between beats it eases
    // back to about three fifths solid, so the frame shows faintly through.
    // On the beat it reaches the knob in full, which the music test checks.
    Color middle = pixel_at(fb, WIDTH / 2, HEIGHT / 2);
    CHECK(((middle >> 16) & 0xFFu) > 0x90u);
    CHECK(middle != UNDER);
    // The far corners are not: a square cover half the frame's height cannot
    // reach them.
    CHECK(pixel_at(fb, 0, 0) == UNDER);
    CHECK(pixel_at(fb, WIDTH - 1, HEIGHT - 1) == UNDER);

    // Half of 24 rows is 12, so about 12 x 12 pixels of a 32 x 24 frame.
    int painted = painted_pixels(fb);
    CHECK(painted > 100 && painted < 190);

    Image_Destroy(cover);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// Zero has to mean "leave the frame alone", as it does for every other knob,
// so the nine presets that say nothing about a cover are untouched.
typedef struct {
    const char *name;
    float opacity;
    float size;
} QuietCase;

static int should_leave_the_frame_alone(const QuietCase *tc) {
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    Image *cover = flat_cover();
    CHECK_AND_FAIL(fb != NULL && cover != NULL);

    FrameParams params = {
        .visual = {.coverOpacity = tc->opacity, .coverSize = tc->size}};
    paint(fb, UNDER);
    Sprite_Apply(fb, cover,
                 Sprite_PlacementFor(&params, COVER, COVER, WIDTH, HEIGHT));

    CHECK(painted_pixels(fb) == 0);

    Image_Destroy(cover);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// No cover is the ordinary case: most files carry none, and the idle path has
// no track at all. It must not be a special case anybody has to remember.
static int should_leave_the_frame_alone_without_a_cover(void) {
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(fb != NULL);

    FrameParams params = {.visual = {.coverOpacity = 1.0f, .coverSize = 0.5f}};
    paint(fb, UNDER);
    Sprite_Apply(fb, NULL,
                 Sprite_PlacementFor(&params, COVER, COVER, WIDTH, HEIGHT));

    CHECK(painted_pixels(fb) == 0);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// Half solid is half way between the frame and the cover, not one or the
// other: a sprite that could only be on or off would be no use for fading.
static int should_blend_a_partly_solid_cover(void) {
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    Image *cover = flat_cover();
    CHECK_AND_FAIL(fb != NULL && cover != NULL);

    FrameParams params = {.visual = {.coverOpacity = 0.5f, .coverSize = 0.5f}};
    paint(fb, UNDER);
    Sprite_Apply(fb, cover,
                 Sprite_PlacementFor(&params, COVER, COVER, WIDTH, HEIGHT));

    Color middle = pixel_at(fb, WIDTH / 2, HEIGHT / 2);
    unsigned red = (middle >> 16) & 0xFFu;
    CHECK(middle != COVER_COLOUR);
    CHECK(middle != UNDER);
    CHECK(red > 0x30u && red < 0xD0u);

    Image_Destroy(cover);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// The cover's proportions survive. A cover twice as wide as it is tall has
// to come out twice as wide on screen: scaling both sides to one number
// would square it up, which is the mistake that is invisible on the square
// covers most tracks carry.
static int should_keep_the_covers_proportions(void) {
    FrameParams params = {.visual = {.coverOpacity = 1.0f, .coverSize = 0.5f}};

    SpritePlacement square = Sprite_PlacementFor(&params, 8, 8, WIDTH, HEIGHT);
    SpritePlacement wide = Sprite_PlacementFor(&params, 16, 8, WIDTH, HEIGHT);

    CHECK(fabsf(square.halfWidth - square.halfHeight) < 0.001f);
    CHECK(fabsf(wide.halfWidth - 2.0f * wide.halfHeight) < 0.001f);
    // The height is the knob either way, so only the width changed.
    CHECK(fabsf(wide.halfHeight - square.halfHeight) < 0.001f);
    return CHECK_RESULT();
}

// The music moves it: a beat makes it more solid, bass swells it, mids turn
// it. And solidity never passes what the preset asked for, or a loud passage
// would blot the frame out with a knob that said "half visible".
static int should_be_driven_by_the_music(void) {
    VisualKnobs knobs = {
        .coverOpacity = 0.5f, .coverSize = 0.4f, .audioGain = 1.0f};
    FrameParams quiet = {.visual = knobs};
    FrameParams thumping = {
        .visual = knobs,
        .audio = {.bass = 1.0f, .mid = 1.0f, .beat = true, .beatPulse = 1.0f}};

    SpritePlacement still =
        Sprite_PlacementFor(&quiet, COVER, COVER, WIDTH, HEIGHT);
    SpritePlacement driven =
        Sprite_PlacementFor(&thumping, COVER, COVER, WIDTH, HEIGHT);

    CHECK(driven.weight > still.weight);
    CHECK(driven.halfHeight > still.halfHeight);
    CHECK(fabsf(driven.radians) > fabsf(still.radians));

    // Half solid, so never past half of the frame's full weight.
    CHECK(driven.weight <= FRAMEBUFFER_OPAQUE / 2 + 1);

    // And on the beat it reaches the knob in full rather than stopping short.
    FrameParams solid = {
        .visual = {.coverOpacity = 1.0f, .coverSize = 0.4f, .audioGain = 1.0f},
        .audio = {.beatPulse = 1.0f}};
    SpritePlacement peak =
        Sprite_PlacementFor(&solid, COVER, COVER, WIDTH, HEIGHT);
    CHECK(peak.weight == FRAMEBUFFER_OPAQUE);
    return CHECK_RESULT();
}

// Turning it moves pixels about without changing how much of the frame it
// covers, give or take the edges.
static int should_turn_without_changing_how_much_it_covers(void) {
    Framebuffer *straight = Framebuffer_Create(WIDTH, HEIGHT);
    Framebuffer *turned = Framebuffer_Create(WIDTH, HEIGHT);
    Image *cover = flat_cover();
    CHECK_AND_FAIL(straight != NULL && turned != NULL && cover != NULL);

    FrameParams params = {.visual = {.coverOpacity = 1.0f, .coverSize = 0.5f}};
    paint(straight, UNDER);
    paint(turned, UNDER);

    SpritePlacement flat =
        Sprite_PlacementFor(&params, COVER, COVER, WIDTH, HEIGHT);
    SpritePlacement tilted = flat;
    tilted.radians = 0.6f;

    Sprite_Apply(straight, cover, flat);
    Sprite_Apply(turned, cover, tilted);

    int before = painted_pixels(straight);
    int after = painted_pixels(turned);
    CHECK_AND_FAIL(before > 0 && after > 0);
    // Within a quarter: a rotated square covers the same area, but its edge
    // pixels land differently.
    CHECK(after > before * 3 / 4 && after < before * 5 / 4);

    // And it really did move: the two frames are not the same picture.
    bool differs = false;
    for (int y = 0; y < HEIGHT && !differs; y++)
        for (int x = 0; x < WIDTH && !differs; x++)
            differs = pixel_at(straight, x, y) != pixel_at(turned, x, y);
    CHECK(differs);

    Image_Destroy(cover);
    Framebuffer_Destroy(turned);
    Framebuffer_Destroy(straight);
    return CHECK_RESULT();
}

// Adding light instead of blending, which is what makes a cover glow out of
// a dark frame rather than sit in a panel on it.
static int should_add_light_when_asked(void) {
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    Image *cover = flat_cover();
    CHECK_AND_FAIL(fb != NULL && cover != NULL);

    FrameParams params = {.visual = {.coverOpacity = 1.0f,
                                     .coverSize = 0.5f,
                                     .coverAdditive = true}};
    paint(fb, UNDER);
    Sprite_Apply(fb, cover,
                 Sprite_PlacementFor(&params, COVER, COVER, WIDTH, HEIGHT));

    // The frame's own grey is still in there, with some of the cover's red
    // added on top -- SOME, scaled by how solid the cover is, not all of it.
    // Adding the full colour every frame would saturate the frame to white
    // inside the feedback loop however faint the preset asked for.
    Color middle = pixel_at(fb, WIDTH / 2, HEIGHT / 2);
    unsigned red = (middle >> 16) & 0xFFu;
    CHECK(red > 0x20u);
    CHECK(red < 0xFFu);
    // Light only lands in the channels the cover has, so the grey's own
    // green and blue are untouched.
    CHECK(((middle >> 8) & 0xFFu) == 0x20u);
    CHECK((middle & 0xFFu) == 0x20u);

    // On the beat it is fully solid, so the whole of the cover's red goes in
    // and the channel saturates.
    FrameParams onTheBeat = {.visual = {.coverOpacity = 1.0f,
                                        .coverSize = 0.5f,
                                        .coverAdditive = true,
                                        .audioGain = 1.0f},
                             .audio = {.beatPulse = 1.0f}};
    paint(fb, UNDER);
    Sprite_Apply(fb, cover,
                 Sprite_PlacementFor(&onTheBeat, COVER, COVER, WIDTH, HEIGHT));
    CHECK(((pixel_at(fb, WIDTH / 2, HEIGHT / 2) >> 16) & 0xFFu) == 0xFFu);

    Image_Destroy(cover);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

static int should_abort_without_a_framebuffer(void) {
    Image *cover = flat_cover();
    CHECK_AND_FAIL(cover != NULL);
    SpritePlacement placement = {
        .halfWidth = 4.0f, .halfHeight = 4.0f, .weight = FRAMEBUFFER_OPAQUE};
    CHECK_ABORTS(Sprite_Apply(NULL, cover, placement));
    CHECK_ABORTS(Sprite_PlacementFor(NULL, COVER, COVER, WIDTH, HEIGHT));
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
    FrameContext frame = {
        .params = {.visual = {.coverOpacity = 1.0f, .coverSize = 0.5f},
                   .cover = cover},
        .previous = previous};
    PluginChain_Render(chain, fb, &frame);
    CHECK(painted_pixels(fb) > 0);

    // And with no cover on the frame it does nothing, rather than reaching
    // for a pointer that is not there.
    paint(fb, UNDER);
    FrameContext bare = {
        .params = {.visual = {.coverOpacity = 1.0f, .coverSize = 0.5f}},
        .previous = previous};
    PluginChain_Render(chain, fb, &bare);
    CHECK(painted_pixels(fb) == 0);

    PluginChain_Destroy(chain);
    Image_Destroy(cover);
    Framebuffer_Destroy(previous);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

int main(void) {
    CHECK_RUN(should_lay_the_cover_into_the_frame);

    static const QuietCase quiet[] = {
        {"no opacity", 0.0f, 0.5f},
        {"no size", 1.0f, 0.0f},
        {"neither", 0.0f, 0.0f},
    };
    CHECK_EACH_CASE(quiet, should_leave_the_frame_alone);

    CHECK_RUN(should_leave_the_frame_alone_without_a_cover);
    CHECK_RUN(should_blend_a_partly_solid_cover);
    CHECK_RUN(should_keep_the_covers_proportions);
    CHECK_RUN(should_be_driven_by_the_music);
    CHECK_RUN(should_turn_without_changing_how_much_it_covers);
    CHECK_RUN(should_add_light_when_asked);
    CHECK_RUN(should_abort_without_a_framebuffer);
    CHECK_RUN(should_describe_itself_as_a_plugin);
    CHECK_RUN(should_run_through_a_chain);
    return CHECK_RESULT();
}
