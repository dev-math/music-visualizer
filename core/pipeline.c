#include "core/pipeline.h"
#include <assert.h>
#include <stdlib.h>

struct Pipeline {
    Framebuffer *current;
    Framebuffer *previous;
    // The frame as shown, when there is an overlay: a copy of `current` with
    // the overlay laid on. Kept apart from `current` precisely so the
    // overlay never reaches `previous` and never compounds.
    Framebuffer *display;
    PluginChain *effects;
    // The one-entry array the overlay chain BORROWS. PluginChain_Create
    // keeps the caller's array rather than copying it -- which is fine for
    // the static table the effects come from, and would be a dangling stack
    // pointer if this were a local here.
    const Plugin *overlayPlugin;
    PluginChain *overlay; // NULL when none was given
    int effectCount;
};

Pipeline *Pipeline_Create(int width, int height, const Plugin *const *effects,
                          int effectCount, const Plugin *overlay) {
    assert(effectCount == 0 || effects != NULL);

    Pipeline *pipeline = calloc(1, sizeof *pipeline);
    if (pipeline == NULL)
        return NULL;

    pipeline->current = Framebuffer_Create(width, height);
    pipeline->previous = Framebuffer_Create(width, height);
    pipeline->effects = PluginChain_Create(effects, effectCount, width, height);
    pipeline->effectCount = effectCount;

    bool overlayFailed = false;
    if (overlay != NULL) {
        pipeline->display = Framebuffer_Create(width, height);
        pipeline->overlayPlugin = overlay;
        pipeline->overlay =
            PluginChain_Create(&pipeline->overlayPlugin, 1, width, height);
        overlayFailed = pipeline->display == NULL || pipeline->overlay == NULL;
    }

    if (pipeline->current == NULL || pipeline->previous == NULL ||
        pipeline->effects == NULL || overlayFailed) {
        Pipeline_Destroy(pipeline);
        return NULL;
    }
    return pipeline;
}

void Pipeline_Destroy(Pipeline *pipeline) {
    if (pipeline == NULL)
        return;
    PluginChain_Destroy(pipeline->effects);
    if (pipeline->previous != NULL)
        Framebuffer_Destroy(pipeline->previous);
    if (pipeline->display != NULL)
        Framebuffer_Destroy(pipeline->display);
    if (pipeline->overlay != NULL)
        PluginChain_Destroy(pipeline->overlay);
    if (pipeline->current != NULL)
        Framebuffer_Destroy(pipeline->current);
    free(pipeline);
}

// Last frame becomes the one the effects read, and the frame before that is
// the canvas they paint over. Two buffers swapped is what makes feedback
// possible without copying a whole image every frame.
static void swap_frames(Pipeline *pipeline) {
    Framebuffer *finished = pipeline->current;
    pipeline->current = pipeline->previous;
    pipeline->previous = finished;
}

// With effects, the first one covers every pixel from the previous frame, so
// only the depths need resetting -- skipping the colour clear saves a whole
// pass over the frame. With no effects there is nothing to cover the image
// from two frames ago, so it has to go.
static void prepare_frame(Pipeline *pipeline) {
    if (pipeline->effectCount > 0)
        Framebuffer_ClearDepth(pipeline->current);
    else
        Framebuffer_Clear(pipeline->current, BLACK);
}

const Framebuffer *Pipeline_RenderFrame(Pipeline *pipeline,
                                        const SceneNode *root,
                                        const SceneCamera *camera,
                                        const FrameParams *params) {
    assert(pipeline != NULL && params != NULL);

    swap_frames(pipeline);
    prepare_frame(pipeline);

    FrameContext frame = {.params = *params, .previous = pipeline->previous};
    PluginChain_Render(pipeline->effects, pipeline->current, &frame);

    float aspect = (float)Framebuffer_Width(pipeline->current) /
                   (float)Framebuffer_Height(pipeline->current);
    Scene_Render(pipeline->current, root,
                 SceneCamera_ViewProjection(camera, aspect, params), params);

    if (pipeline->overlay == NULL)
        return pipeline->current;

    // Onto a copy, so what the overlay draws is shown and then forgotten.
    // `current` goes on to be the next frame's `previous` untouched, which
    // is what keeps a full-frame overlay from building up towards its own
    // colour one frame at a time.
    Framebuffer_CopyFrom(pipeline->display, pipeline->current);
    PluginChain_Render(pipeline->overlay, pipeline->display, &frame);
    return pipeline->display;
}
