#include "core/pipeline.h"
#include <assert.h>
#include <stddef.h>

void Pipeline_RenderFrame(Framebuffer *fb, const SceneNode *root,
                          const SceneCamera *camera,
                          const FrameParams *params) {
    assert(fb != NULL);

    float aspect = (float)Framebuffer_Width(fb) / (float)Framebuffer_Height(fb);
    Mat4 viewProjection = SceneCamera_ViewProjection(camera, aspect, params);

    Framebuffer_Clear(fb, BLACK);
    Scene_Render(fb, root, viewProjection, params);
}
