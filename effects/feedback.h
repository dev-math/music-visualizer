#ifndef EFFECTS_FEEDBACK_H
#define EFFECTS_FEEDBACK_H

#include "core/features.h"
#include "core/plugin.h"
#include "draw/framebuffer.h"

// The Milkdrop loop: every frame starts as the one before it, zoomed and
// turned a little and dimmed, so whatever was drawn leaves a trail that
// drifts outward and fades.

typedef struct {
    float zoom;    // > 1 pushes the trail outward, < 1 pulls it in
    float radians; // turn about the centre of the frame
    float decay;   // 0..1, how much of the old frame survives
} FeedbackWarp;

// Bilinear sample in pixel coordinates: the four pixels around (x, y)
// blended by distance, each channel on its own. Anything beyond the edge
// reads as black, so a zoom that reaches past the border fades out instead
// of wrapping or smearing the edge pixel.
Color Feedback_Sample(const Framebuffer *fb, float x, float y);

// Fills fb with the warped, dimmed contents of previous. The two must be the
// same size and must not be the same framebuffer -- warping in place would
// read pixels it had already overwritten.
void Feedback_Apply(Framebuffer *fb, const Framebuffer *previous,
                    FeedbackWarp warp);

// How the music moves the trail: bass widens the zoom, the mids turn it, and
// a beat kicks both for one window. Exposed so the mapping can be checked
// directly, rather than inferred from pixels.
FeedbackWarp Feedback_WarpFor(const AudioFeatures *audio);

// The descriptor the core runs. Keeps no state: it reads the previous frame
// and writes this one.
const Plugin *Feedback_Plugin(void);

#endif
