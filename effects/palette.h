#ifndef EFFECTS_PALETTE_H
#define EFFECTS_PALETTE_H

#include "core/features.h"
#include "core/plugin.h"
#include "draw/framebuffer.h"

// Re-tints the whole frame, so the trails left by the feedback loop drift
// through colours instead of staying the shade they were drawn in. A beat
// moves to the next tint and the treble slides between them.

// How many tints there are to cycle through.
enum { PALETTE_STEPS = 4 };

// One colour through the tint at `step`, blended `mix` (0..1) of the way
// toward the next step. Every tint's factors sum to the same total, so a
// grey keeps its brightness: a palette that dimmed even slightly would be
// multiplied by the feedback loop every frame until the screen went black.
Color Palette_Map(Color color, int step, float mix);

// Where the palette goes next: a beat moves it on by one and wraps.
int Palette_Advance(int step, const AudioFeatures *audio);

const Plugin *Palette_Plugin(void);

#endif
