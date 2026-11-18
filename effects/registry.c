#include "effects/registry.h"
#include "effects/blur.h"
#include "effects/feedback.h"
#include "effects/palette.h"
#include "effects/sprite.h"
#include <assert.h>
#include <stddef.h>

const Plugin *const *Effects_Default(int *outCount) {
    assert(outCount != NULL);

    // Warp what was on screen, soften it, then re-tint it. The scene is
    // drawn on top of the result afterwards, so fresh geometry stays sharp
    // while the trail it leaves is what blurs and drifts.
    static const Plugin *chain[4];
    chain[0] = Feedback_Plugin();
    // After the warp and before the blur: the cover lands on the frame the
    // warp has just moved, then softens and takes on the hue with the rest
    // of it, rather than sitting on top looking stuck on.
    chain[1] = Sprite_Plugin();
    chain[2] = Blur_Plugin();
    chain[3] = Palette_Plugin();

    *outCount = (int)(sizeof chain / sizeof chain[0]);
    return chain;
}
