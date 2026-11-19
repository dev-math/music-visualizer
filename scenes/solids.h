#ifndef SCENES_SOLIDS_H
#define SCENES_SOLIDS_H

#include "core/scene.h"

// Presets built around a solid mesh carried in the program rather than
// loaded from a file: the only SCENE_NODE_MODEL looks that are always
// available, so the rotation shows a lit, faceted object between the
// surfaces and the waveforms.
//
// They answer to the Solid category.

// Solid: an octahedron turning on two axes, inflated by the bass.
const ScenePreset *Solids_Octahedron(void);

#endif
