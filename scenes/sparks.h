#ifndef SCENES_SPARKS_H
#define SCENES_SPARKS_H

#include "core/scene.h"

// Presets drawn as points and rays rather than surfaces, all of them
// additive, so where they overlap they burn towards white. Milkdrop does
// this with wave_usedots and bAdditiveWaves; here it is a waveform node with
// a dot size and DRAW_ADD.
//
// They answer to the Particles, Sparkle and Supernova categories, built from
// our own primitives rather than ported from any particular .milk file.

// Particles: a field of motes that rise, wrap around and are shoved sideways
// by the sound.
const ScenePreset *Sparks_Motes(void);

// Sparkle: points placed by the spectrum, so each one twinkles with its own
// band rather than with the music as a whole.
const ScenePreset *Sparks_Twinkle(void);

// Supernova: rays out from the middle, each as long as the sound under it,
// thrown outward by the warp.
const ScenePreset *Sparks_Rays(void);

#endif
