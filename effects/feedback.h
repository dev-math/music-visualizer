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
    float radians; // turn about the pivot
    float decay;   // 0..1, how much of the old frame survives
    // Where the zoom and the turn pivot: 0 is the middle of the frame, -1
    // and 1 its edges. An all-zero warp therefore pivots in the middle.
    float pivotX, pivotY;
    // Constant pan, in fractions of the frame per frame.
    float driftX, driftY;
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

// The preset's motion with the music folded into it: bass widens the zoom,
// the mids turn it and a beat kicks both, all scaled by the preset's
// audioGain, so a calm preset stays calm through a loud passage. Exposed so
// the mapping can be checked directly rather than inferred from pixels.
FeedbackWarp Feedback_WarpFor(const VisualKnobs *knobs,
                              const AudioFeatures *audio);

// The descriptor the core runs. Keeps no state: it reads the previous frame
// and writes this one.
const Plugin *Feedback_Plugin(void);

#endif
