#include "scenes/registry.h"

#include "scenes/solids.h"
#include "scenes/sparks.h"
#include "scenes/surfaces.h"
#include "scenes/tunnels.h"
#include "scenes/waves.h"

#include <assert.h>
#include <stddef.h>

const ScenePreset *Scenes_All(int *outCount) {
    assert(outCount != NULL);

    // Adding a preset is one line here and nothing anywhere else.
    static const ScenePreset *(*const builders[])(void) = {
        Surfaces_Dome,   Surfaces_Ripples, Waves_Ribbon,      Waves_Ring,
        Waves_Lissajous, Tunnels_Spiral,   Tunnels_Nest,      Sparks_Motes,
        Sparks_Twinkle,  Sparks_Rays,      Solids_Octahedron,
    };
    enum { COUNT = sizeof builders / sizeof builders[0] };

    // Copied into one array rather than kept as a list of pointers: the show
    // walks its presets by index.
    static ScenePreset presets[COUNT];
    for (int at = 0; at < COUNT; at++)
        presets[at] = *builders[at]();

    *outCount = COUNT;
    return presets;
}

// The mesh preset is built here rather than in a file of its own: it is the
// demo scene the project grew up with, and the only thing it needs that the
// others do not is a model to put in it.
static const SceneBinding MESH_BINDINGS[] = {
    {SCENE_SOURCE_BASS, SCENE_TARGET_SCALE_XYZ, 0.5f, 0.9f},
    {SCENE_SOURCE_BEAT_PULSE, SCENE_TARGET_POSITION_Y, 0.25f, 0.0f},
    {SCENE_SOURCE_SECONDS, SCENE_TARGET_ROTATION_Y, 0.6f, 0.0f},
};

static const SceneCameraBinding MESH_CAMERA_BINDINGS[] = {
    {SCENE_SOURCE_BASS, SCENE_CAMERA_DISTANCE, 1.5f, 5.5f},
    {SCENE_SOURCE_BEAT_PULSE, SCENE_CAMERA_FIELD_OF_VIEW, 0.15f, 1.0f},
};

static const SceneCamera MESH_CAMERA = {.distance = 5.5f,
                                        .tilt = 0.35f,
                                        .fieldOfView = 1.0f,
                                        .bindings = MESH_CAMERA_BINDINGS,
                                        .bindingCount = 2};

const ScenePreset *Scenes_Mesh(const Model *model) {
    assert(model != NULL);

    static SceneNode root;
    static ScenePreset preset;

    // One base colour, lit by the scene, where this used to be a different
    // palette entry per face. The colour movement that palette gave is not
    // lost: the hue of the whole frame is turned by the palette effect on
    // every beat, which is Milkdrop's way of doing it.
    root = (SceneNode){.name = "mesh",
                       .kind = SCENE_NODE_MODEL,
                       .rest = SCENE_POSE_REST,
                       .bindings = MESH_BINDINGS,
                       .bindingCount = 3,
                       .color = 0x3BA7FF,
                       .model = model};
    preset = (ScenePreset){.name = "mesh",
                           .category = "Geometric",
                           .look = {.root = &root,
                                    .camera = &MESH_CAMERA,
                                    .visual = {.zoomRate = 0.015f,
                                               .fade = 0.06f,
                                               .blurPasses = 1,
                                               .audioGain = 1.0f}}};
    return &preset;
}
