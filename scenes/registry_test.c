#include "core/pipeline.h"
#include "draw/image.h"
#include "draw/ppm.h"
#include "effects/registry.h"
#include "scenes/registry.h"
#include "scenes/solids.h"
#include "tests/check.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

// Big enough that a preset's shape is recognisable in the dumped image, and
// small enough that forty frames of eleven presets cost nothing.
enum { WIDTH = 256, HEIGHT = 192 };

// Frames to settle before looking: the feedback loop builds its trail out of
// the frames before it, so the first frame of a preset is not what it looks
// like.
enum { SETTLE_FRAMES = 40 };

// With CHECK_IMAGES_DIR set (make test IMAGES=1), writes each preset's
// settled frame to <dir>/preset-<name>.ppm, so what they actually look like
// can be checked by eye rather than only counted.
static void dump_preset(const Framebuffer *fb, const char *name) {
    const char *dir = getenv("CHECK_IMAGES_DIR");
    if (dir == NULL)
        return;

    char path[256];
    snprintf(path, sizeof path, "%s/preset-%s.ppm", dir, name);
    FILE *file = fopen(path, "wb");
    if (file == NULL)
        return;
    if (PPM_Write(fb, file) != 0)
        fprintf(stderr, "    could not write %s\n", path);
    fclose(file);
}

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
    // One per category of the projectM collection this set answers to.
    CHECK_AND_FAIL(count >= 10);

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
    CHECK(categories >= 10);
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
    Pipeline *pipeline = Pipeline_Create(WIDTH, HEIGHT, NULL, 0, NULL);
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
                                    .beatStrength = 1.2f,
                                    .beatPulse = 1.0f}};
    FeatureTracker_Update(&tracker, samples, FEATURES_WINDOW, 44100);
    FrameParams_SetMusic(&params, &tracker);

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
// drew nothing would look like a crash to anyone watching. This runs the
// real effect chain for as long as the feedback loop takes to settle, so the
// frame it checks is the picture a viewer would get.
static int should_draw_something_for_every_preset(void) {
    int effectCount = 0;
    const Plugin *const *effects = Effects_Default(&effectCount);
    Pipeline *pipeline =
        Pipeline_Create(WIDTH, HEIGHT, effects, effectCount, Effects_Overlay());
    CHECK_AND_FAIL(pipeline != NULL);

    float samples[FEATURES_WINDOW];
    for (int i = 0; i < FEATURES_WINDOW; i++)
        samples[i] = 0.6f * sinf(6.2831853f * 220.0f * i / 44100.0f);

    FeatureTracker tracker;
    FeatureTracker_Init(&tracker);
    FeatureTracker_Update(&tracker, samples, FEATURES_WINDOW, 44100);

    // A cover with two halves of its own, so that in the dumped images the
    // presets wearing one can be told apart from the presets that are not,
    // and so a cover drawn mirrored or sideways is visible rather than
    // plausible.
    Image *cover = Image_Create(16, 16);
    CHECK_AND_FAIL(cover != NULL);
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++)
            Image_PixelsMutable(cover)[y * 16 + x] =
                x < 8 ? 0xFF00FF : 0xFFFF00;

    int count = 0;
    const ScenePreset *presets = Scenes_All(&count);
    int drew = 0;
    for (int at = 0; at < count; at++) {
        const Framebuffer *frame = NULL;
        for (int step = 0; step < SETTLE_FRAMES; step++) {
            FrameParams params = {
                .seconds = (float)step / 30.0f,
                .audio = {.bass = 0.8f,
                          .mid = 0.5f,
                          .treble = 0.3f,
                          .beat = step % 12 == 0,
                          .beatStrength = 1.3f,
                          .beatPulse = step % 12 == 0 ? 1.0f : 0.0f},
                .cover = cover,
                .visual = presets[at].look.visual};
            // And its palette, which is where the white actually gets INTO
            // the loop: the sprite is an overlay and is never fed back, but
            // palette.c pulls every pixel towards the cover's colours from
            // inside the chain, so the trail converges on them. Without
            // this the guard watches the one path that cannot compound and
            // misses the one that can -- and it caught a pull three times
            // too strong the first time it was given a palette.
            ImagePalette white = Image_Palette(cover);
            FrameParams_SetPalette(&params, &white);
            FrameParams_SetMusic(&params, &tracker);
            frame = Pipeline_RenderFrame(pipeline, presets[at].look.root,
                                         presets[at].look.camera, &params);
        }
        CHECK_AND_FAIL(frame != NULL);

        const Color *pixels = Framebuffer_Pixels(frame);
        int lit = 0;
        for (int i = 0; i < WIDTH * HEIGHT; i++)
            lit += pixels[i] != BLACK;

        if (lit == 0)
            fprintf(stderr, "    preset \"%s\" drew nothing\n",
                    presets[at].name);
        drew += lit > 0;
        dump_preset(frame, presets[at].name);
    }
    Image_Destroy(cover);

    Pipeline_Destroy(pipeline);
    CHECK(drew == count);
    return CHECK_RESULT();
}

// Nothing may burn out. An effect inside the feedback loop is applied again
// to its own output every frame, so anything that brightens compounds: the
// per-channel tint this program used to have multiplied red by 1.25 a frame
// and had the whole screen one saturated colour inside a second. Held under
// a loud steady signal, which is the worst case, no preset should end up
// with more than a trace of the frame at full white.
static int should_not_burn_out_under_a_loud_signal(void) {
    int effectCount = 0;
    const Plugin *const *effects = Effects_Default(&effectCount);
    Pipeline *pipeline =
        Pipeline_Create(WIDTH, HEIGHT, effects, effectCount, Effects_Overlay());
    CHECK_AND_FAIL(pipeline != NULL);

    float samples[FEATURES_WINDOW];
    for (int i = 0; i < FEATURES_WINDOW; i++)
        samples[i] = 0.9f * sinf(6.2831853f * 110.0f * i / 44100.0f);

    FeatureTracker tracker;
    FeatureTracker_Init(&tracker);
    FeatureTracker_Update(&tracker, samples, FEATURES_WINDOW, 44100);

    // A white cover, which is the worst case there is for this: it is the
    // brightest thing a track can bring, and its palette is what the colour
    // pass pulls the whole frame towards from inside the feedback loop.
    // Without a cover on the frame the presets that wear one were not being
    // tested here at all.
    Image *cover = Image_Create(16, 16);
    CHECK_AND_FAIL(cover != NULL);
    for (int i = 0; i < 16 * 16; i++)
        Image_PixelsMutable(cover)[i] = 0xFFFFFF;

    int count = 0;
    const ScenePreset *presets = Scenes_All(&count);
    for (int at = 0; at < count; at++) {
        const Framebuffer *frame = NULL;
        for (int step = 0; step < SETTLE_FRAMES * 2; step++) {
            FrameParams params = {
                .seconds = (float)step / 30.0f,
                .audio = {.bass = 1.0f,
                          .mid = 0.9f,
                          .treble = 0.8f,
                          .beat = step % 8 == 0,
                          .beatStrength = 1.6f,
                          .beatPulse = step % 8 == 0 ? 1.0f : 0.0f},
                .cover = cover,
                .visual = presets[at].look.visual};
            // And its palette, which is where the white actually gets INTO
            // the loop: the sprite is an overlay and is never fed back, but
            // palette.c pulls every pixel towards the cover's colours from
            // inside the chain, so the trail converges on them. Without
            // this the guard watches the one path that cannot compound and
            // misses the one that can -- and it caught a pull three times
            // too strong the first time it was given a palette.
            ImagePalette white = Image_Palette(cover);
            FrameParams_SetPalette(&params, &white);
            FrameParams_SetMusic(&params, &tracker);
            frame = Pipeline_RenderFrame(pipeline, presets[at].look.root,
                                         presets[at].look.camera, &params);
        }

        const Color *pixels = Framebuffer_Pixels(frame);
        int glaring = 0;
        for (int i = 0; i < WIDTH * HEIGHT; i++) {
            Color colour = pixels[i];
            glaring += (colour & 0xFF) > 0xF0 &&
                       ((colour >> 8) & 0xFF) > 0xF0 &&
                       ((colour >> 16) & 0xFF) > 0xF0;
        }

        int limit = WIDTH * HEIGHT / 50; // two percent of the frame
        if (glaring > limit)
            fprintf(stderr, "    preset \"%s\" burns %d of %d pixels out\n",
                    presets[at].name, glaring, WIDTH * HEIGHT);
        // Recorded rather than returned on, so the cover below is still
        // freed and so one bad preset does not hide the others.
        CHECK(glaring <= limit);
    }

    Image_Destroy(cover);
    Pipeline_Destroy(pipeline);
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

// The octahedron preset carries its mesh as static data rather than parsing
// a file, so nothing at run time would catch an index off the end of the
// vertex array or a normal left at zero: a face would simply read whatever
// is next in memory and the shading would go black.
static int should_carry_a_well_formed_solid_mesh(void) {
    const ScenePreset *preset = Solids_Octahedron();
    CHECK_AND_FAIL(preset->look.root->kind == SCENE_NODE_MODEL);

    const Model *model = preset->look.root->model;
    CHECK_AND_FAIL(model != NULL);
    CHECK_AND_FAIL(model->verticesSize > 0 && model->facesSize > 0);
    CHECK_AND_FAIL(model->normals != NULL);

    for (int at = 0; at < model->facesSize; at++)
        for (int corner = 0; corner < 3; corner++) {
            int index = model->faces[at].edges[corner].positionIndex;
            CHECK_AND_FAIL(index >= 0 && index < model->verticesSize);
        }

    for (int at = 0; at < model->verticesSize; at++) {
        Vector3f n = model->normals[at];
        float length = sqrtf(n.x * n.x + n.y * n.y + n.z * n.z);
        CHECK(fabsf(length - 1.0f) < 1e-5f);
    }
    return CHECK_RESULT();
}

int main(void) {
    CHECK_RUN(should_offer_usable_presets);
    CHECK_RUN(should_name_every_preset_once);
    CHECK_RUN(should_hand_out_the_same_table_every_time);
    CHECK_RUN(should_render_every_preset);
    CHECK_RUN(should_draw_something_for_every_preset);
    CHECK_RUN(should_not_burn_out_under_a_loud_signal);
    CHECK_RUN(should_build_a_preset_around_a_mesh);
    CHECK_RUN(should_carry_a_well_formed_solid_mesh);
    return CHECK_RESULT();
}
