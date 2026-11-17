#include "effects/registry.h"
#include "effects/blur.h"
#include "effects/feedback.h"
#include "effects/palette.h"
#include <assert.h>
#include <stddef.h>

const Plugin *const *Effects_Default(int *outCount) {
    assert(outCount != NULL);

    // Warp what was on screen, soften it, then re-tint it. The scene is
    // drawn on top of the result afterwards, so fresh geometry stays sharp
    // while the trail it leaves is what blurs and drifts.
    static const Plugin *chain[3];
    chain[0] = Feedback_Plugin();
    chain[1] = Blur_Plugin();
    chain[2] = Palette_Plugin();

    *outCount = (int)(sizeof chain / sizeof chain[0]);
    return chain;
}
