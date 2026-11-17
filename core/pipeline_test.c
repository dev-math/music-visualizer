#include "core/pipeline.h"
#include "tests/check.h"
#include <stdlib.h>

enum { WIDTH = 32, HEIGHT = 24 };
static const Color RED = 0xFF0000;
static const Color GREEN = 0x00FF00;

static const SceneCamera CAMERA = {
    .distance = 4.0f, .tilt = 0.0f, .fieldOfView = 1.0f};

static Vector3f flat_quad(float u, float v, const FrameParams *params) {
    (void)params;
    return (Vector3f){u - 0.5f, v - 0.5f, 0.0f};
}

static SceneNode quad_node(void) {
    return (SceneNode){.name = "quad",
                       .kind = SCENE_NODE_SURFACE,
                       .rest = SCENE_POSE_REST,
                       .surface = flat_quad,
                       .surfaceColumns = 4,
                       .surfaceRows = 4,
                       .color = GREEN};
}

static SceneNode empty_node(void) {
    return (SceneNode){
        .name = "nothing", .kind = SCENE_NODE_GROUP, .rest = SCENE_POSE_REST};
}

static int count_pixels(const Framebuffer *fb, Color color) {
    int found = 0;
    const Color *pixels = Framebuffer_Pixels(fb);
    for (int i = 0; i < Framebuffer_Width(fb) * Framebuffer_Height(fb); i++)
        found += pixels[i] == color;
    return found;
}

// A named fake effect that copies the previous frame across unchanged. If
// the pipeline's two buffers are not being swapped, what it copies is not
// last frame and the trail tests below cannot pass.
static int fakeRenders = 0;
static int fakeDestroys = 0;

static void *fake_create(int width, int height) {
    (void)width, (void)height;
    return calloc(1, 1); // state the chain has to free
}

static void fake_copy_previous(void *state, Framebuffer *fb,
                               const FrameContext *frame) {
    (void)state;
    fakeRenders++;
    const Color *source = Framebuffer_Pixels(frame->previous);
    Color *target = Framebuffer_PixelsMutable(fb);
    for (int i = 0; i < Framebuffer_Width(fb) * Framebuffer_Height(fb); i++)
        target[i] = source[i];
}

static void fake_destroy(void *state) {
    fakeDestroys++;
    free(state);
}

static const Plugin COPY_PREVIOUS = {.name = "copy previous",
                                     .Create = fake_create,
                                     .Render = fake_copy_previous,
                                     .Destroy = fake_destroy};

static void *failing_create(int width, int height) {
    (void)width, (void)height;
    return NULL;
}

static const Plugin BROKEN = {.name = "broken",
                              .Create = failing_create,
                              .Render = fake_copy_previous,
                              .Destroy = fake_destroy};

// The scene has to reach the frame, effects or no effects.
static int should_render_the_scene(void) {
    Pipeline *pipeline = Pipeline_Create(WIDTH, HEIGHT, NULL, 0);
    CHECK_AND_FAIL(pipeline != NULL);
    SceneNode quad = quad_node();
    FrameParams params = {0};

    const Framebuffer *frame =
        Pipeline_RenderFrame(pipeline, &quad, &CAMERA, &params);
    CHECK_AND_FAIL(frame != NULL);
    CHECK(count_pixels(frame, GREEN) > 0);

    Pipeline_Destroy(pipeline);
    return CHECK_RESULT();
}

// Without effects nothing carries the old image over, so each frame has to
// start black -- otherwise the frame from two buffers ago would show through.
static int should_start_black_without_effects(void) {
    Pipeline *pipeline = Pipeline_Create(WIDTH, HEIGHT, NULL, 0);
    CHECK_AND_FAIL(pipeline != NULL);
    SceneNode quad = quad_node();
    SceneNode nothing = empty_node();
    FrameParams params = {0};

    Pipeline_RenderFrame(pipeline, &quad, &CAMERA, &params);
    Pipeline_RenderFrame(pipeline, &quad, &CAMERA, &params);
    // Now render an empty scene twice: both buffers must come back clean.
    const Framebuffer *first =
        Pipeline_RenderFrame(pipeline, &nothing, &CAMERA, &params);
    CHECK(count_pixels(first, BLACK) == WIDTH * HEIGHT);
    const Framebuffer *second =
        Pipeline_RenderFrame(pipeline, &nothing, &CAMERA, &params);
    CHECK(count_pixels(second, BLACK) == WIDTH * HEIGHT);

    Pipeline_Destroy(pipeline);
    return CHECK_RESULT();
}

// The point of the two buffers: what was drawn last frame is still there for
// an effect to work from, which is what a trail is made of.
static int should_hand_the_previous_frame_to_the_effects(void) {
    fakeRenders = fakeDestroys = 0;
    static const Plugin *const effects[] = {&COPY_PREVIOUS};
    Pipeline *pipeline = Pipeline_Create(WIDTH, HEIGHT, effects, 1);
    CHECK_AND_FAIL(pipeline != NULL);
    SceneNode quad = quad_node();
    SceneNode nothing = empty_node();
    FrameParams params = {0};

    // Frame 1 draws the quad; frame 2 draws nothing, so anything green in it
    // can only have come from frame 1 through the effect.
    Pipeline_RenderFrame(pipeline, &quad, &CAMERA, &params);
    const Framebuffer *second =
        Pipeline_RenderFrame(pipeline, &nothing, &CAMERA, &params);

    CHECK(fakeRenders == 2);
    CHECK(count_pixels(second, GREEN) > 0);

    Pipeline_Destroy(pipeline);
    CHECK(fakeDestroys == 1);
    return CHECK_RESULT();
}

// The scene is drawn after the effects, so fresh geometry sits on top of the
// trail rather than being warped along with it.
static int should_draw_the_scene_over_the_effects(void) {
    static const Plugin *const effects[] = {&COPY_PREVIOUS};
    Pipeline *pipeline = Pipeline_Create(WIDTH, HEIGHT, effects, 1);
    CHECK_AND_FAIL(pipeline != NULL);
    SceneNode quad = quad_node();
    quad.color = RED;
    FrameParams params = {0};

    Pipeline_RenderFrame(pipeline, &quad, &CAMERA, &params);
    const Framebuffer *frame =
        Pipeline_RenderFrame(pipeline, &quad, &CAMERA, &params);
    // The quad is opaque and drawn last, so its pixels are its own colour.
    CHECK(count_pixels(frame, RED) > 0);

    Pipeline_Destroy(pipeline);
    return CHECK_RESULT();
}

// A plugin that cannot start up must take the whole pipeline down rather
// than leave a half-built one running.
static int should_fail_when_an_effect_cannot_start(void) {
    static const Plugin *const effects[] = {&BROKEN};
    CHECK(Pipeline_Create(WIDTH, HEIGHT, effects, 1) == NULL);
    return CHECK_RESULT();
}

static int should_tolerate_destroying_null(void) {
    Pipeline_Destroy(NULL);
    CHECK(true);
    return CHECK_RESULT();
}

// A bad frame size is a reported failure, like Framebuffer_Create's: it
// prints the reason and returns NULL. Claiming a plugin list that is not
// there is a caller bug, and that does abort.
static int should_refuse_a_bad_size(void) {
    CHECK(Pipeline_Create(0, HEIGHT, NULL, 0) == NULL);
    CHECK(Pipeline_Create(WIDTH, -1, NULL, 0) == NULL);
    CHECK_ABORTS(Pipeline_Create(WIDTH, HEIGHT, NULL, 1));
    return CHECK_RESULT();
}

int main(void) {
    CHECK_RUN(should_render_the_scene);
    CHECK_RUN(should_start_black_without_effects);
    CHECK_RUN(should_hand_the_previous_frame_to_the_effects);
    CHECK_RUN(should_draw_the_scene_over_the_effects);
    CHECK_RUN(should_fail_when_an_effect_cannot_start);
    CHECK_RUN(should_tolerate_destroying_null);
    CHECK_RUN(should_refuse_a_bad_size);
    return CHECK_RESULT();
}
