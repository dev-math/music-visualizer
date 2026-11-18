#include "scenes/tunnels.h"

#include <math.h>

static const float TURN = 6.28318530717958647692f;

static const SceneCamera FLAT_CAMERA = {
    .distance = 2.2f, .tilt = 0.0f, .fieldOfView = 1.2f};

// --- Hypnotic: a ring the warp pulls into a tunnel -----------------------

enum { RING_COLUMNS = 32, RING_ROWS = 2 };

// A flat annulus: u runs around it, v across its width. It is deliberately
// small and central -- the tunnel is what the feedback zoom makes of it,
// frame after frame, not what is drawn here.
static Vector3f annulus(float u, float v, const FrameParams *params) {
    float angle = u * TURN;
    float inner = 0.34f + params->audio.bass * 0.10f;
    float radius = inner + v * 0.12f;
    return (Vector3f){radius * cosf(angle), radius * sinf(angle), 0.0f};
}

static const SceneBinding SPIRAL_BINDINGS[] = {
    {SCENE_SOURCE_SECONDS, SCENE_TARGET_ROTATION_Z, 0.9f, 0.0f},
    {SCENE_SOURCE_TREBLE, SCENE_TARGET_SCALE_XYZ, 0.35f, 0.9f},
};

static const SceneNode SPIRAL_ROOT = {.name = "annulus",
                                      .kind = SCENE_NODE_SURFACE,
                                      .rest = SCENE_POSE_REST,
                                      .bindings = SPIRAL_BINDINGS,
                                      .bindingCount = 2,
                                      .surface = annulus,
                                      .surfaceColumns = RING_COLUMNS,
                                      .surfaceRows = RING_ROWS,
                                      .color = 0x7B2D8E};

const ScenePreset *Tunnels_Spiral(void) {
    static const ScenePreset preset = {
        .name = "spiral",
        .category = "Hypnotic",
        .look = {.root = &SPIRAL_ROOT,
                 .camera = &FLAT_CAMERA,
                 // The zoom is the whole preset: every frame the last one is
                 // pushed outward and turned, so the ring leaves an endless
                 // throat behind it. A long trail keeps all of it visible.
                 // The cover sits in the throat of the tunnel, turning
                 // slowly, and the zoom drags copies of it away down the
                 // tunnel behind the live one.
                 .visual = {.zoomRate = 0.045f,
                            .spin = 0.025f,
                            .fade = 0.035f,
                            .blurPasses = 1,
                            .paletteDrift = 0.06f,
                            .audioGain = 1.0f,
                            // Kept well under half solid: this preset's
                            // zoom lays the cover down again every frame on
                            // top of where the last one was pushed to, and a
                            // blend repeated like that converges on the
                            // cover's own colour -- white, for a pale cover.
                            // The burn-out guard in registry_test caught
                            // exactly that at 0.75.
                            .coverOpacity = 0.40f,
                            .coverSize = 0.45f,
                            .coverSpin = 0.08f}}};
    return &preset;
}

// --- Fractal: one outline, nested inside itself --------------------------

enum { NEST_POINTS = 240 };

// A closed five-pointed outline whose corners the sound pushes in and out.
// Because the warp zooms by more than it fades, every copy of it survives at
// a smaller scale, and the result is the same figure at a dozen sizes.
static Vector3f star(float t, float value, const FrameParams *params) {
    float angle = t * TURN;
    float points = 5.0f;
    float spikes = cosf(angle * points + params->seconds * 0.4f);
    float radius = 0.30f + spikes * 0.12f + value * 0.10f;
    return (Vector3f){radius * cosf(angle), radius * sinf(angle), 0.0f};
}

static const SceneBinding NEST_BINDINGS[] = {
    {SCENE_SOURCE_BEAT_PULSE, SCENE_TARGET_SCALE_XYZ, 0.30f, 1.0f},
    {SCENE_SOURCE_SECONDS, SCENE_TARGET_ROTATION_Z, -0.15f, 0.0f},
};

static const SceneNode NEST_ROOT = {.name = "star",
                                    .kind = SCENE_NODE_WAVEFORM,
                                    .rest = SCENE_POSE_REST,
                                    .bindings = NEST_BINDINGS,
                                    .bindingCount = 2,
                                    .wave = star,
                                    .waveSource = SCENE_WAVE_SAMPLES,
                                    .wavePoints = NEST_POINTS,
                                    .blend = DRAW_ADD,
                                    .color = 0x806020};

const ScenePreset *Tunnels_Nest(void) {
    static const ScenePreset preset = {
        .name = "nest",
        .category = "Fractal",
        .look = {.root = &NEST_ROOT,
                 .camera = &FLAT_CAMERA,
                 // A hard zoom, a slow turn and almost no fade: each copy is
                 // still there when the next one is drawn over it, which is
                 // what makes the self-similar stack.
                 .visual = {.zoomRate = 0.060f,
                            .spin = 0.010f,
                            .fade = 0.020f,
                            .blurPasses = 0,
                            .paletteDrift = 0.04f,
                            .audioGain = 0.5f}}};
    return &preset;
}
