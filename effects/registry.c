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
    static const Plugin *chain[3];
    chain[0] = Feedback_Plugin();
    chain[1] = Blur_Plugin();
    chain[2] = Palette_Plugin();

    *outCount = (int)(sizeof chain / sizeof chain[0]);
    return chain;
}

const Plugin *Effects_Overlay(void) {
    // The cover is NOT in the chain above, and that is the whole design.
    // Everything in the chain is warped and laid down again every frame, so
    // what it draws creeps towards its own colour: a quarter-solid backdrop
    // over the whole frame settled at about four fifths and whited the
    // picture out, which the burn-out guard in scenes/registry_test caught.
    // As an overlay it lands on each finished frame exactly once.
    return Sprite_Plugin();
}
