#include "core/pipeline.h"
#include <assert.h>
#include <stdlib.h>

struct Pipeline {
    Framebuffer *current;
    Framebuffer *previous;
    PluginChain *effects;
    int effectCount;
};

Pipeline *Pipeline_Create(int width, int height, const Plugin *const *effects,
                          int effectCount) {
    assert(effectCount == 0 || effects != NULL);

    Pipeline *pipeline = calloc(1, sizeof *pipeline);
    if (pipeline == NULL)
        return NULL;

    pipeline->current = Framebuffer_Create(width, height);
    pipeline->previous = Framebuffer_Create(width, height);
    pipeline->effects = PluginChain_Create(effects, effectCount, width, height);
    pipeline->effectCount = effectCount;

    if (pipeline->current == NULL || pipeline->previous == NULL ||
        pipeline->effects == NULL) {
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
    return pipeline->current;
}
