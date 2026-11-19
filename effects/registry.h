#ifndef EFFECTS_REGISTRY_H
#define EFFECTS_REGISTRY_H

#include "core/plugin.h"

// The default chain, in the order a frame passes through it. This is the one
// file that names the concrete effects: the core is handed descriptors and
// never learns what they are, so a new effect joins the world here rather
// than by changing anything below.
const Plugin *const *Effects_Default(int *outCount);

// The one effect that must NOT be fed back: the track's cover art, laid over
// each finished frame at a fixed weight. Handed to Pipeline_Create as its
// overlay, which is the slot for an effect that is shown and then forgotten.
const Plugin *Effects_Overlay(void);

#endif
