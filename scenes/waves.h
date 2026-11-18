#ifndef SCENES_WAVES_H
#define SCENES_WAVES_H

#include "core/scene.h"

// Presets that draw the sound as a line. Milkdrop's wave_mode family is
// exactly this -- the window of samples mapped onto the screen -- and these
// three differ only in where that line is sent: straight across, wrapped
// around a circle, or chased around a Lissajous figure.
//
// They answer to the Waveform, Dancer and Drawing categories of the projectM
// "cream of the crop" collection. Nothing here is a port of a particular
// .milk file: Milkdrop presets are per-pixel shader equations, which this
// program has no equivalent for, so these are built from our own primitives
// with the same intent.

// Waveform: the sound above, its spectrum below, both drawn additively.
const ScenePreset *Waves_Ribbon(void);

// Dancer: the waveform wrapped around a circle that breathes with the bass.
const ScenePreset *Waves_Ring(void);

// Drawing: a slow Lissajous figure that the sound nudges, left to pile up
// over a long trail so the frame keeps a drawing rather than a moment.
const ScenePreset *Waves_Lissajous(void);

#endif
