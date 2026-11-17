#ifndef CORE_PIPELINE_H
#define CORE_PIPELINE_H

#include "core/scene.h"
#include "draw/framebuffer.h"

// The composition point: one frame, start to finish. It owns the camera and
// the order of the stages, and nothing else -- no window, no file, no SDL.
// What is in the scene, and what the music does to it, is the caller's to
// describe; this just clears the frame and renders it.
void Pipeline_RenderFrame(Framebuffer *fb, const SceneNode *root,
                          const SceneCamera *camera, const FrameParams *params);

#endif
