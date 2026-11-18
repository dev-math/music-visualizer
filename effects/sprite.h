#ifndef EFFECTS_SPRITE_H
#define EFFECTS_SPRITE_H

#include "core/plugin.h"
#include "draw/framebuffer.h"
#include "draw/image.h"

// Lays a picture into the frame: Milkdrop's custom sprite, which there is an
// image with per-frame code deciding where it goes, how big it is, how far
// round it is turned and how solid it is. Here the picture is whatever the
// track carries as its cover, and the per-frame code is a preset's knobs plus
// what the music is doing.
//
// It composites between the feedback warp and the blur, so the cover is part
// of the frame rather than a label stuck on top: the warp picks it up next
// frame and it zooms, turns and trails away with everything else. A preset
// that asks for no cover costs nothing, and neither does a track without one.

// Where the picture goes this frame, in frame pixels. Worked out separately
// from the drawing so it can be checked without looking at any pixels.
typedef struct {
    float centreX, centreY;
    // Half the width and half the height it covers on screen, before it is
    // turned. The two are kept apart so the cover's own proportions survive:
    // scaling both to the same number would stretch a rectangular cover into
    // a square one.
    float halfWidth, halfHeight;
    float radians;
    // 0 draws nothing, FRAMEBUFFER_OPAQUE hides what is under it.
    int weight;
    // Adding light instead of blending, which is Milkdrop's additive
    // blendmode: the cover glows out of the frame rather than covering it.
    bool additive;
} SpritePlacement;

// What the knobs and the music make of the frame. A cover of coverWidth x
// coverHeight is being placed into a frameWidth x frameHeight frame.
SpritePlacement Sprite_PlacementFor(const FrameParams *params, int coverWidth,
                                    int coverHeight, int frameWidth,
                                    int frameHeight);

// Draws the cover into fb as the placement says. Only the pixels the picture
// can reach are touched -- a sprite a fifth of the frame across costs a
// twenty-fifth of the frame, not all of it.
void Sprite_Apply(Framebuffer *fb, const Image *cover,
                  SpritePlacement placement);

const Plugin *Sprite_Plugin(void);

#endif // EFFECTS_SPRITE_H
