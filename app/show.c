#include "app/show.h"
#include <assert.h>
#include <stddef.h>

bool Show_Run(Pipeline *pipeline, const SceneNode *root,
              const SceneCamera *camera, const FrameSource *source,
              const FrameSink *sink) {
    assert(pipeline != NULL && root != NULL && camera != NULL);
    assert(source != NULL && source->Next != NULL);
    assert(sink != NULL && sink->Present != NULL);

    FrameParams params = {0};
    bool wireframe = false;

    while (source->Next(source->state, &params)) {
        // The source says what the music is doing; what the viewer has asked
        // for on top of that is the loop's own business.
        params.wireframe = wireframe;
        const Framebuffer *frame =
            Pipeline_RenderFrame(pipeline, root, camera, &params);

        ShowInput input = {0};
        if (!sink->Present(sink->state, frame, &params, &input))
            return false;
        if (input.quit)
            return true;
        if (input.toggleWireframe)
            wireframe = !wireframe;
    }
    return true;
}
