#ifndef CORE_PIPELINE_H
#define CORE_PIPELINE_H

#include "core/plugin.h"
#include "core/scene.h"
#include "draw/framebuffer.h"

// The composition point: one frame, start to finish. It owns the two frames
// the feedback loop needs and the order of the stages, and nothing else --
// no window, no file, no SDL, and no idea which effects it is running.
typedef struct Pipeline Pipeline;

// Two framebuffers of this size plus one state per effect. The descriptors
// must outlive the pipeline (they are normally static) and effectCount may
// be zero, which renders the scene on a black background. Returns NULL if
// anything could not be allocated.
Pipeline *Pipeline_Create(int width, int height, const Plugin *const *effects,
                          int effectCount);

void Pipeline_Destroy(Pipeline *pipeline);

// Renders one frame and returns the framebuffer now holding it: the effects
// run first, each seeing the frame before, and the scene is drawn on top of
// what they left. The result stays valid until the next call.
const Framebuffer *Pipeline_RenderFrame(Pipeline *pipeline,
                                        const SceneNode *root,
                                        const SceneCamera *camera,
                                        const FrameParams *params);

#endif
