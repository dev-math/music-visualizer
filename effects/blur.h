#ifndef EFFECTS_BLUR_H
#define EFFECTS_BLUR_H

#include "core/plugin.h"
#include "draw/framebuffer.h"

// Softens the frame, which is what turns the feedback trail from a stack of
// sharp copies into a glow. Two three-tap passes, one across and one down:
// doing it separably costs 6 samples per pixel instead of the 9 a 3x3 kernel
// would, and the result is the same.

// Blurs fb in place. scratch must hold at least width * height colours and
// is where the horizontal pass lands before the vertical one reads it.
void Blur_Apply(Framebuffer *fb, Color *scratch);

// The descriptor the core runs. Its state is the scratch buffer, sized once
// when the chain is built.
const Plugin *Blur_Plugin(void);

#endif
