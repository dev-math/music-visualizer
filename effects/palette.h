#ifndef EFFECTS_PALETTE_H
#define EFFECTS_PALETTE_H

#include "core/features.h"
#include "core/plugin.h"
#include "draw/framebuffer.h"

// Walks the whole frame's colours around the hue circle, so the trails left
// by the feedback loop drift through the spectrum instead of staying the
// shade they were drawn in. A beat jumps the colour; a preset's paletteDrift
// turns it steadily.
//
// Only the *change* is applied each frame, never an absolute tint. That
// matters because this effect sits inside the feedback loop: whatever it
// does to a frame is carried into the next one and done again. A constant
// per-channel tint compounds -- multiplying red by 1.25 a frame makes it
// nine times brighter in ten frames while blue all but vanishes, and within
// a second every preset is a single saturated hue. Turning the hue by a
// small angle has no such run-away: hue wraps, and brightness is left alone.

// The colour turned `radians` around the hue circle, in the YIQ rotation
// every paint program uses: greys stay grey, brightness is preserved, and a
// full turn comes back where it started.
Color Palette_RotateHue(Color color, float radians);

// How far to turn this frame: the preset's steady drift over the time since
// the last frame, plus a jump on a beat. Exposed so the mapping from music
// to colour can be checked without looking at pixels.
float Palette_TurnFor(const AudioFeatures *audio, float driftPerSecond,
                      float elapsedSeconds);

// Does nothing at all when the frame asks for no turn, which is the common
// case for a preset with no drift between beats.
const Plugin *Palette_Plugin(void);

#endif
