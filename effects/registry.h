#ifndef EFFECTS_REGISTRY_H
#define EFFECTS_REGISTRY_H

#include "core/plugin.h"

// The default chain, in the order a frame passes through it. This is the one
// file that names the concrete effects: the core is handed descriptors and
// never learns what they are, so a new effect joins the world here rather
// than by changing anything below.
const Plugin *const *Effects_Default(int *outCount);

#endif
