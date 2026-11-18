#ifndef SCENES_TUNNELS_H
#define SCENES_TUNNELS_H

#include "core/scene.h"

// Presets whose picture is made by the feedback loop rather than by their
// geometry. Both draw something small and let the warp repeat it: a strong
// zoom turns one ring into a tunnel and one outline into a nest of outlines,
// at every scale, for the cost of drawing it once.
//
// That is also how Milkdrop gets its tunnels and fractals, and here it has a
// second benefit: the shape stays near the middle of the frame, where no
// triangle has to be dropped for crossing the edge (there is no clipping
// stage for triangles yet).
//
// They answer to the Hypnotic and Fractal categories, built from our own
// primitives rather than ported from any particular .milk file.

// Hypnotic: a ring of panels pushed outward and turned, which reads as an
// endless tunnel coming towards the viewer.
const ScenePreset *Tunnels_Spiral(void);

// Fractal: one outline, zoomed and turned hard enough that its own copies
// nest inside it.
const ScenePreset *Tunnels_Nest(void);

#endif
