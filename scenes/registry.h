#ifndef SCENES_REGISTRY_H
#define SCENES_REGISTRY_H

#include "core/scene.h"
#include "mesh/model.h"

// The presets the visualizer picks from. This is the one file that names the
// concrete presets, the same way effects/registry.c is the one file that
// names the concrete effects: core/ and app/ are handed a table of
// ScenePreset and never learn what is in it, so a new preset joins the world
// here rather than by changing anything below.

// Every built-in preset, in no particular order -- the show picks from them
// at random. The table is static and outlives any caller.
const ScenePreset *Scenes_All(int *outCount);

// The one preset that holds a loaded mesh, for when a model was asked for on
// the command line. The model must outlive the show. Returned as a table of
// one, so the caller treats it like any other preset table.
const ScenePreset *Scenes_Mesh(const Model *model);

#endif
