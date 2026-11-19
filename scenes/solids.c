#include "scenes/solids.h"

// The same shape as tests/octahedron.obj, written out rather than parsed:
// Scenes_All is static data with no file to find at run time, and a mesh in
// the rotation must not depend on a path next to the binary.
//
// The corners sit at +/-1 on each axis, which is where Model_FitToUnitBox
// would put them, so this is framed by the same camera distances as a model
// loaded with --model.
static Vector3f OCTAHEDRON_VERTICES[] = {
    {1.0f, 0.0f, 0.0f},  {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f},
    {0.0f, -1.0f, 0.0f}, {0.0f, 0.0f, 1.0f},  {0.0f, 0.0f, -1.0f},
};

// Wound counter-clockwise seen from outside, so the face normals point out
// of the solid and the shading matches the loaded model's.
static Face OCTAHEDRON_FACES[] = {
    {{{0}, {2}, {4}}}, {{{2}, {1}, {4}}}, {{{1}, {3}, {4}}}, {{{3}, {0}, {4}}},
    {{{2}, {0}, {5}}}, {{{1}, {2}, {5}}}, {{{3}, {1}, {5}}}, {{{0}, {3}, {5}}},
};

// Four faces meet at every corner and they are symmetric about its axis, so
// averaging them -- what mesh/model.c does for a parsed file -- leaves each
// normal pointing straight along that axis.
static Vector3f OCTAHEDRON_NORMALS[] = {
    {1.0f, 0.0f, 0.0f},  {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f},
    {0.0f, -1.0f, 0.0f}, {0.0f, 0.0f, 1.0f},  {0.0f, 0.0f, -1.0f},
};

static const Model OCTAHEDRON = {.vertices = OCTAHEDRON_VERTICES,
                                 .normals = OCTAHEDRON_NORMALS,
                                 .verticesSize = 6,
                                 .faces = OCTAHEDRON_FACES,
                                 .facesSize = 8};

// Turning about two axes at once: a solid spun about Y alone reads as flat
// from the front, because the silhouette of an octahedron barely changes.
static const SceneBinding OCTAHEDRON_BINDINGS[] = {
    {SCENE_SOURCE_SECONDS, SCENE_TARGET_ROTATION_Y, 0.45f, 0.0f},
    {SCENE_SOURCE_SECONDS, SCENE_TARGET_ROTATION_X, 0.17f, 0.0f},
    {SCENE_SOURCE_BASS, SCENE_TARGET_SCALE_XYZ, 0.35f, 0.95f},
};

static const SceneNode OCTAHEDRON_ROOT = {.name = "octahedron",
                                          .kind = SCENE_NODE_MODEL,
                                          .rest = SCENE_POSE_REST,
                                          .bindings = OCTAHEDRON_BINDINGS,
                                          .bindingCount = 3,
                                          .color = 0x2E8BC0,
                                          .model = &OCTAHEDRON};

static const SceneCameraBinding OCTAHEDRON_CAMERA_BINDINGS[] = {
    {SCENE_SOURCE_BEAT_PULSE, SCENE_CAMERA_DISTANCE, -0.6f, 4.2f},
};

static const SceneCamera OCTAHEDRON_CAMERA = {.distance = 4.2f,
                                              .tilt = 0.3f,
                                              .fieldOfView = 1.0f,
                                              .bindings =
                                                  OCTAHEDRON_CAMERA_BINDINGS,
                                              .bindingCount = 1};

const ScenePreset *Solids_Octahedron(void) {
    static const ScenePreset preset = {
        .name = "octahedron",
        .category = "Solid",
        .look = {.root = &OCTAHEDRON_ROOT,
                 .camera = &OCTAHEDRON_CAMERA,
                 // A little spin on top of the model's own turn, and a
                 // medium trail: the facets smear into a ribbon behind the
                 // edges instead of leaving the solid on its own.
                 .visual = {.zoomRate = 0.012f,
                            .spin = 0.004f,
                            .fade = 0.07f,
                            .blurPasses = 1,
                            .audioGain = 1.0f}}};
    return &preset;
}
