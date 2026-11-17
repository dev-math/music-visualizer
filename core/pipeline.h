#ifndef CORE_PIPELINE_H
#define CORE_PIPELINE_H

#include "core/features.h"
#include "draw/framebuffer.h"
#include "mesh/model.h"
#include <stdbool.h>

// The composition point: everything the modules below provide -- matrices,
// a mesh, a framebuffer and a rasteriser -- is wired together here into one
// frame. It owns the scene (camera, animation, colours) and nothing else:
// no window, no file and no SDL. Clears fb and draws model into it as it
// stands at `seconds` into the animation, shaped by what the music is doing
// in `features`.
void Pipeline_RenderFrame(Framebuffer *fb, const Model *model, float seconds,
                          bool wireframe, const AudioFeatures *features);

#endif
