#ifndef EFFECTS_SPRITE_H
#define EFFECTS_SPRITE_H

#include "core/plugin.h"
#include "draw/framebuffer.h"
#include "draw/image.h"

// Lays the track's cover art into the frame as a backdrop: scaled to fill
// the frame, square on, at one fixed modest weight, so the scene is drawn
// over its own album art.
//
// This is Milkdrop's custom sprite with all of its per-frame code taken away
// on purpose. Milkdrop drives a sprite's position, turn, scale and opacity
// from the music; driven that way here the cover read as a separate object
// tumbling in front of the scene rather than as part of it, so none of it is
// driven at all. The beat still shows, in the warp, the palette turn and the
// preset cuts -- the backdrop is the one thing that holds still.
//
// It composites between the feedback warp and the blur, so the cover is part
// of the frame rather than a label stuck on top: the warp picks it up next
// frame and it zooms, turns and trails away with everything else. A track
// without a cover costs nothing.

// How solid the cover is, everywhere it reaches. A quarter is enough to read
// the picture and little enough that the geometry still leads.
#define SPRITE_OPACITY 0.25f

// Where the picture goes this frame, in frame pixels. Worked out separately
// from the drawing so it can be checked without looking at any pixels.
typedef struct {
    float centreX, centreY;
    // Half the width and half the height it covers on screen. The two are
    // kept apart so the cover's own proportions survive: scaling both to the
    // same number would stretch a rectangular cover into a square one.
    // Filling a frame of another shape means one of them overhangs, and the
    // overhang is cropped.
    float halfWidth, halfHeight;
    // 0 draws nothing, FRAMEBUFFER_OPAQUE hides what is under it.
    int weight;
} SpritePlacement;

// Where a coverWidth x coverHeight picture lands in a frameWidth x
// frameHeight frame: centred, and scaled by whichever of the two axes needs
// the most to cover the frame completely.
SpritePlacement Sprite_PlacementFor(int coverWidth, int coverHeight,
                                    int frameWidth, int frameHeight);

// Draws the cover into fb as the placement says.
void Sprite_Apply(Framebuffer *fb, const Image *cover,
                  SpritePlacement placement);

const Plugin *Sprite_Plugin(void);

#endif // EFFECTS_SPRITE_H
