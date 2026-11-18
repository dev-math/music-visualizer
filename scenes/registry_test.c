#include "core/pipeline.h"
#include "scenes/registry.h"
#include "tests/check.h"

#include <string.h>

enum { WIDTH = 64, HEIGHT = 48 };

// Every preset has to be something a show can actually run: a named look
// with a tree and a camera, and knobs inside the ranges the effects document.
// A preset is static data, so a mistake in one is exactly the kind of thing
// nobody notices until it is on screen in front of the class.
static int should_be_a_usable_preset(const ScenePreset *preset) {
    CHECK_AND_FAIL(preset->name != NULL && preset->name[0] != '\0');
    CHECK_AND_FAIL(preset->category != NULL && preset->category[0] != '\0');
    CHECK_AND_FAIL(preset->look.root != NULL);
    CHECK_AND_FAIL(preset->look.camera != NULL);

    const SceneCamera *camera = preset->look.camera;
    CHECK(camera->distance > 0.0f);
    CHECK(camera->fieldOfView > 0.0f && camera->fieldOfView < 3.0f);

    const VisualKnobs *knobs = &preset->look.visual;
    // A zoom that reversed the frame or a fade over 1 would not be a look,
    // it would be a bug: Milkdrop's zoom is 1 + zoomRate, so this keeps it
    // positive, and the decay is 1 - fade.
    CHECK(knobs->zoomRate > -1.0f && knobs->zoomRate < 1.0f);
    CHECK(knobs->fade >= 0.0f && knobs->fade <= 1.0f);
    CHECK(knobs->blurPasses >= 0 && knobs->blurPasses <= 2);
    CHECK(knobs->paletteDrift >= 0.0f);
    CHECK(knobs->audioGain >= 0.0f && knobs->audioGain <= 4.0f);
    CHECK(knobs->pivotX >= -1.0f && knobs->pivotX <= 1.0f);
    CHECK(knobs->pivotY >= -1.0f && knobs->pivotY <= 1.0f);
    return CHECK_RESULT();
}

static int should_offer_usable_presets(void) {
    int count = 0;
    const ScenePreset *presets = Scenes_All(&count);
    CHECK_AND_FAIL(presets != NULL);
    CHECK_AND_FAIL(count >= 5); // the project promised at least five

    for (int at = 0; at < count; at++)
        CHECK_AND_FAIL(should_be_a_usable_preset(&presets[at]) == 0);
    return CHECK_RESULT();
}

// Two presets with the same name would be indistinguishable in a log, and
// the point of the categories is that the set covers several families.
static int should_name_every_preset_once(void) {
    int count = 0;
    const ScenePreset *presets = Scenes_All(&count);
    CHECK_AND_FAIL(presets != NULL && count > 0);

    for (int at = 0; at < count; at++)
        for (int other = at + 1; other < count; other++)
            CHECK_AND_FAIL(strcmp(presets[at].name, presets[other].name) != 0);

    int categories = 0;
    for (int at = 0; at < count; at++) {
        bool seen = false;
        for (int before = 0; before < at; before++)
            seen = seen ||
                   strcmp(presets[at].category, presets[before].category) == 0;
        categories += seen ? 0 : 1;
    }
    CHECK(categories >= 4);
    return CHECK_RESULT();
}

// The table is handed out again and again over a long show, so it has to say
// the same thing every time.
static int should_hand_out_the_same_table_every_time(void) {
    int first = 0;
    int second = 0;
    const ScenePreset *once = Scenes_All(&first);
    const ScenePreset *twice = Scenes_All(&second);

    CHECK_AND_FAIL(once == twice);
    CHECK(first == second);
    return CHECK_RESULT();
}

// Rendering each preset once is what catches a function that reads off the
// end of its grid or a node with a NULL surface: the asserts in core/scene.c
// fire, and ASan sees any bad read.
static int should_render_every_preset(void) {
    Pipeline *pipeline = Pipeline_Create(WIDTH, HEIGHT, NULL, 0);
    CHECK_AND_FAIL(pipeline != NULL);

    float samples[FEATURES_WINDOW];
    for (int i = 0; i < FEATURES_WINDOW; i++)
        samples[i] = (float)(i % 32) / 32.0f - 0.5f;

    FeatureTracker tracker;
    FeatureTracker_Init(&tracker);
    FrameParams params = {.seconds = 2.5f,
                          .audio = {.bass = 0.7f,
                                    .mid = 0.4f,
                                    .treble = 0.2f,
                                    .beat = true,
                                    .beatStrength = 1.2f}};
    FeatureTracker_Update(&tracker, samples, FEATURES_WINDOW, 44100);
    FrameParams_SetMusic(&params, samples, FEATURES_WINDOW, &tracker);

    int count = 0;
    const ScenePreset *presets = Scenes_All(&count);
    for (int at = 0; at < count; at++) {
        params.visual = presets[at].look.visual;
        const Framebuffer *frame = Pipeline_RenderFrame(
            pipeline, presets[at].look.root, presets[at].look.camera, &params);
        CHECK_AND_FAIL(frame != NULL);
    }

    Pipeline_Destroy(pipeline);
    return CHECK_RESULT();
}

// Each preset has to put something on screen with music playing: one that
// drew nothing would look like a crash to anyone watching.
static int should_draw_something_for_every_preset(void) {
    Pipeline *pipeline = Pipeline_Create(WIDTH, HEIGHT, NULL, 0);
    CHECK_AND_FAIL(pipeline != NULL);

    float samples[FEATURES_WINDOW];
    for (int i = 0; i < FEATURES_WINDOW; i++)
        samples[i] = (float)(i % 32) / 32.0f - 0.5f;

    FeatureTracker tracker;
    FeatureTracker_Init(&tracker);
    FeatureTracker_Update(&tracker, samples, FEATURES_WINDOW, 44100);

    int count = 0;
    const ScenePreset *presets = Scenes_All(&count);
    int drew = 0;
    for (int at = 0; at < count; at++) {
        FrameParams params = {
            .seconds = 1.0f,
            .audio = {.bass = 0.8f, .mid = 0.5f, .treble = 0.3f}};
        FrameParams_SetMusic(&params, samples, FEATURES_WINDOW, &tracker);
        params.visual = presets[at].look.visual;

        const Framebuffer *frame = Pipeline_RenderFrame(
            pipeline, presets[at].look.root, presets[at].look.camera, &params);
        const Color *pixels = Framebuffer_Pixels(frame);
        int lit = 0;
        for (int i = 0; i < WIDTH * HEIGHT; i++)
            lit += pixels[i] != BLACK;

        if (lit == 0)
            fprintf(stderr, "    preset \"%s\" drew nothing\n",
                    presets[at].name);
        drew += lit > 0;
    }

    Pipeline_Destroy(pipeline);
    CHECK(drew == count);
    return CHECK_RESULT();
}

static int should_build_a_preset_around_a_mesh(void) {
    Model model = {0};
    CHECK_AND_FAIL(Model_ParseWavefrontObj("tests/octahedron.obj", &model));
    Model_FitToUnitBox(&model);

    const ScenePreset *preset = Scenes_Mesh(&model);
    CHECK_AND_FAIL(preset != NULL);
    CHECK(should_be_a_usable_preset(preset) == 0);
    CHECK(preset->look.root->kind == SCENE_NODE_MODEL);
    CHECK(preset->look.root->model == &model);

    Model_Destroy(&model);
    return CHECK_RESULT();
}

int main(void) {
    CHECK_RUN(should_offer_usable_presets);
    CHECK_RUN(should_name_every_preset_once);
    CHECK_RUN(should_hand_out_the_same_table_every_time);
    CHECK_RUN(should_render_every_preset);
    CHECK_RUN(should_draw_something_for_every_preset);
    CHECK_RUN(should_build_a_preset_around_a_mesh);
    return CHECK_RESULT();
}
