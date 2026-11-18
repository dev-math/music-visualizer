#ifndef SCENES_SURFACES_H
#define SCENES_SURFACES_H

#include "core/scene.h"

// Presets made of geometry: a parametric surface sampled into triangles, the
// way the scene primitive does it. Where the wave presets draw the sound as a
// line, these give it a shape to deform.
//
// They answer to the Geometric and Reaction categories. As with the rest of
// scenes/, these are built from our own primitives with the same intent as
// that family, not ported from any particular .milk file.

// Geometric: a faceted dome, lit only by its own face colours, that the bass
// inflates.
const ScenePreset *Surfaces_Dome(void);

// Reaction: a sheet of standing waves whose ripples come from the three
// bands at once, so the pattern reorganises itself as the music changes.
const ScenePreset *Surfaces_Ripples(void);

#endif
