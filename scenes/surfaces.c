#include "scenes/surfaces.h"

#include <math.h>

static const float TURN = 6.28318530717958647692f;
static const float HALF_TURN = 3.14159265358979323846f;

// --- Geometric: a faceted dome -------------------------------------------

// A hemisphere, deliberately coarse: at this many facets the triangles read
// as panels of a dome rather than as a smooth ball, which is the look the
// Geometric family lives on.
enum { DOME_COLUMNS = 24, DOME_ROWS = 7 };

static Vector3f dome(float u, float v, const FrameParams *params) {
    float angle = u * TURN;
    float rise = v * HALF_TURN / 2.0f;
    float radius = 1.0f + params->audio.bass * 0.18f;
    return (Vector3f){radius * cosf(rise) * cosf(angle), radius * sinf(rise),
                      radius * cosf(rise) * sinf(angle)};
}

static const SceneBinding DOME_BINDINGS[] = {
    {SCENE_SOURCE_SECONDS, SCENE_TARGET_ROTATION_Y, 0.18f, 0.0f},
    {SCENE_SOURCE_BEAT_PULSE, SCENE_TARGET_SCALE_Y, 0.25f, 1.0f},
};

static const SceneNode DOME_ROOT = {.name = "dome",
                                    .kind = SCENE_NODE_SURFACE,
                                    .rest = SCENE_POSE_REST,
                                    .bindings = DOME_BINDINGS,
                                    .bindingCount = 2,
                                    .surface = dome,
                                    .surfaceColumns = DOME_COLUMNS,
                                    .surfaceRows = DOME_ROWS,
                                    .color = 0x1B4F72};

static const SceneCameraBinding DOME_CAMERA_BINDINGS[] = {
    {SCENE_SOURCE_BASS, SCENE_CAMERA_DISTANCE, -0.8f, 3.4f},
};

static const SceneCamera DOME_CAMERA = {.distance = 3.4f,
                                        .tilt = 0.45f,
                                        .fieldOfView = 1.0f,
                                        .bindings = DOME_CAMERA_BINDINGS,
                                        .bindingCount = 1};

const ScenePreset *Surfaces_Dome(void) {
    static const ScenePreset preset = {
        .name = "dome",
        .category = "Geometric",
        .look = {.root = &DOME_ROOT,
                 .camera = &DOME_CAMERA,
                 // A slow push outward with a short trail: the panels leave
                 // edges behind them without the frame filling up.
                 .visual = {.zoomRate = 0.010f,
                            .fade = 0.08f,
                            .blurPasses = 1,
                            .audioGain = 0.8f}}};
    return &preset;
}

// --- Reaction: a sheet of standing waves ---------------------------------

enum { SHEET_COLUMNS = 40, SHEET_ROWS = 40 };

// Three ripples at once, one per band, crossing at different angles: where
// they meet they add up, so the pattern reorganises itself as the balance of
// the music shifts rather than simply growing louder.
static Vector3f ripples(float u, float v, const FrameParams *params) {
    float x = u * 2.0f - 1.0f;
    float z = v * 2.0f - 1.0f;
    float time = params->seconds;

    float low = sinf((x + z) * 4.0f + time * 1.3f) * params->audio.bass;
    float middle = sinf((x - z) * 7.0f - time * 2.1f) * params->audio.mid;
    float high =
        sinf(x * 13.0f + z * 11.0f + time * 3.7f) * params->audio.treble * 0.5f;
    return (Vector3f){x, (low + middle + high) * 0.35f, z};
}

static const SceneBinding SHEET_BINDINGS[] = {
    {SCENE_SOURCE_SECONDS, SCENE_TARGET_ROTATION_Y, 0.07f, 0.0f},
};

static const SceneNode SHEET_ROOT = {.name = "sheet",
                                     .kind = SCENE_NODE_SURFACE,
                                     .rest = SCENE_POSE_REST,
                                     .bindings = SHEET_BINDINGS,
                                     .bindingCount = 1,
                                     .surface = ripples,
                                     .surfaceColumns = SHEET_COLUMNS,
                                     .surfaceRows = SHEET_ROWS,
                                     .color = 0x0E6655};

static const SceneCamera SHEET_CAMERA = {
    .distance = 2.6f, .tilt = 0.85f, .fieldOfView = 1.1f};

const ScenePreset *Surfaces_Ripples(void) {
    static const ScenePreset preset = {
        .name = "ripples",
        .category = "Reaction",
        .look = {.root = &SHEET_ROOT,
                 .camera = &SHEET_CAMERA,
                 // Pulled in and panned sideways, so the sheet appears to run
                 // away under the camera.
                 .visual = {.zoomRate = -0.006f,
                            .driftX = 0.0015f,
                            .fade = 0.10f,
                            .blurPasses = 2,
                            .paletteDrift = 0.02f,
                            .audioGain = 1.2f}}};
    return &preset;
}
