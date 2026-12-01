#ifndef EFFECTS_PALETTE_H
#define EFFECTS_PALETTE_H

#include "core/features.h"
#include "core/plugin.h"
#include "draw/framebuffer.h"
#include "draw/image.h"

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

// The other half of this effect: the colours of the track itself. The cover
// art's palette (draw/image.h) is what the frame is coloured WITH, where the
// turn above is only where the frame's own colours are moved TO. One is the
// track, the other is the preset, and they are applied in that order.
//
// How much of the way towards the cover's colours the frame moves each
// second: at 30 fps, a tenth of the way per frame, so a trail takes about a
// third of a second to take the track's colours on. Measured per second
// rather than per frame so a render drifts at the same rate as the screen.
//
// A pull this strong is only safe because the tint keeps each pixel's own
// brightness (see Palette_TintToward). The first version blended straight
// towards the entry, and at this strength an all-white cover washed 8.7% of
// the lissajous preset out against the 2% the burn-out guard allows -- even
// 1.0 washed out 3.2%. Changing either the strength or the brightness rule
// means re-running `should_not_burn_out_under_a_loud_signal`
// (scenes/registry_test.c), which now renders with a palette for exactly
// this reason.
#define PALETTE_COVER_PULL 3.0f

// `colour` pulled `weight` of the way (0 .. FRAMEBUFFER_OPAQUE) towards the
// palette entry closest to it in brightness. A palette of no colours, or no
// weight, gives the colour back untouched.
//
// The entry is taken at the pixel's OWN brightness, so a pixel changes
// colour without changing how bright it is: the frame takes the track's
// colours and keeps the scene's light and shade. Matching the entry on
// brightness as well means the entry that naturally belongs at that
// brightness is the one used, so it is scaled the least.
//
// Part of the way TOWARDS a colour is also the one safe shape for a tint
// inside the feedback loop, where whatever is done to a frame is done again
// next frame: the result lies between the two colours, so repeating it
// converges on the cover's colours. A multiplicative tint has no such
// bound -- red x1.25 is x9 in ten frames, which is how the first version of
// this effect whited the screen out in under a second.
Color Palette_TintToward(Color colour, const ImagePalette *palette, int weight);

// Does nothing at all when the frame asks for no turn and the track has no
// palette, which is the common case for a preset with no drift between beats
// on a file with no cover art.
const Plugin *Palette_Plugin(void);

#endif
