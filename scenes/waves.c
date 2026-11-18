#include "scenes/waves.h"

#include <math.h>

// -std=c17 does not expose M_PI, so a full turn is spelled out here.
static const float TURN = 6.28318530717958647692f;

// How many points each strip is drawn with. A thousand is more than the
// frame has columns, so the line never shows a corner; the spectrum has only
// FEATURES_WINDOW / 2 bins, so it needs fewer.
enum { SOUND_POINTS = 600, SPECTRUM_POINTS = 256, FIGURE_POINTS = 900 };

// A camera looking straight at the z = 0 plane, where all of these are
// drawn. At this distance and field of view the plane spans about 1.5 units
// up and down, so a strip 1.2 wide sits comfortably inside the frame.
static const SceneCamera FLAT_CAMERA = {
    .distance = 2.2f, .tilt = 0.0f, .fieldOfView = 1.2f};

// --- Waveform: sound above, spectrum below -------------------------------

static Vector3f sound_ribbon(float t, float value, const FrameParams *params) {
    (void)params;
    return (Vector3f){t * 2.4f - 1.2f, 0.35f + value * 0.55f, 0.0f};
}

// The magnitudes fall away so fast that the top bins would be a flat line on
// the axis; a square root lifts the quiet ones into view.
static Vector3f spectrum_ribbon(float t, float value,
                                const FrameParams *params) {
    (void)params;
    return (Vector3f){t * 2.4f - 1.2f, -0.5f + sqrtf(value) * 0.08f, 0.0f};
}

static const SceneBinding RIBBON_BINDINGS[] = {
    {SCENE_SOURCE_TREBLE, SCENE_TARGET_SCALE_Y, 0.6f, 0.9f},
};

static const SceneNode RIBBON_CHILDREN[] = {
    {.name = "sound",
     .kind = SCENE_NODE_WAVEFORM,
     .rest = SCENE_POSE_REST,
     .bindings = RIBBON_BINDINGS,
     .bindingCount = 1,
     .wave = sound_ribbon,
     .waveSource = SCENE_WAVE_SAMPLES,
     .wavePoints = SOUND_POINTS,
     .blend = DRAW_ADD,
     .color = 0x30FFC0},
    {.name = "spectrum",
     .kind = SCENE_NODE_WAVEFORM,
     .rest = SCENE_POSE_REST,
     .wave = spectrum_ribbon,
     .waveSource = SCENE_WAVE_SPECTRUM,
     .wavePoints = SPECTRUM_POINTS,
     .blend = DRAW_ADD,
     .color = 0xFF4080},
};

static const SceneBinding RIBBON_ROOT_BINDINGS[] = {
    {SCENE_SOURCE_MID, SCENE_TARGET_ROTATION_Z, 0.08f, 0.0f},
};

static const SceneNode RIBBON_ROOT = {.name = "ribbon",
                                      .kind = SCENE_NODE_GROUP,
                                      .rest = SCENE_POSE_REST,
                                      .bindings = RIBBON_ROOT_BINDINGS,
                                      .bindingCount = 1,
                                      .children = RIBBON_CHILDREN,
                                      .childCount = 2};

const ScenePreset *Waves_Ribbon(void) {
    static const ScenePreset preset = {
        .name = "ribbon",
        .category = "Waveform",
        .look = {.root = &RIBBON_ROOT,
                 .camera = &FLAT_CAMERA,
                 // A gentle drift down and out, so the strips smear into a
                 // field behind the live line rather than vanishing.
                 .visual = {.zoomRate = 0.004f,
                            .driftY = -0.002f,
                            .fade = 0.05f,
                            .blurPasses = 1,
                            .paletteDrift = 0.08f,
                            .audioGain = 0.6f}}};
    return &preset;
}

// --- Dancer: the sound wrapped around a circle ---------------------------

static Vector3f sounding_ring(float t, float value, const FrameParams *params) {
    float angle = t * TURN;
    float radius = 0.55f + value * 0.45f + params->audio.bass * 0.25f;
    return (Vector3f){radius * cosf(angle), radius * sinf(angle), 0.0f};
}

static const SceneBinding RING_BINDINGS[] = {
    {SCENE_SOURCE_SECONDS, SCENE_TARGET_ROTATION_Z, 0.25f, 0.0f},
    {SCENE_SOURCE_BEAT_PULSE, SCENE_TARGET_SCALE_XYZ, 0.2f, 1.0f},
};

static const SceneNode RING_ROOT = {.name = "ring",
                                    .kind = SCENE_NODE_WAVEFORM,
                                    .rest = SCENE_POSE_REST,
                                    .bindings = RING_BINDINGS,
                                    .bindingCount = 2,
                                    .wave = sounding_ring,
                                    .waveSource = SCENE_WAVE_SAMPLES,
                                    .wavePoints = SOUND_POINTS,
                                    .blend = DRAW_ADD,
                                    .color = 0x60C0FF};

const ScenePreset *Waves_Ring(void) {
    static const ScenePreset preset = {
        .name = "ring",
        .category = "Dancer",
        .look = {.root = &RING_ROOT,
                 .camera = &FLAT_CAMERA,
                 // Pulled inward and turned, which sends the trail spiralling
                 // into the middle behind the live ring.
                 // A big cover behind the ring, which the inward zoom
                 // pulls into the middle: the ring draws around it and the
                 // trail swallows it.
                 .visual = {.zoomRate = -0.012f,
                            .spin = 0.012f,
                            .fade = 0.06f,
                            .blurPasses = 1,
                            .paletteDrift = 0.05f,
                            .audioGain = 1.0f,
                            .coverOpacity = 0.60f,
                            .coverSize = 0.55f}}};
    return &preset;
}

// --- Drawing: a Lissajous figure the sound nudges ------------------------

// Two sines at different rates draw a closed figure; the sample at each
// point pushes it off that path, so the music scribbles over the drawing.
static Vector3f lissajous(float t, float value, const FrameParams *params) {
    float phase = params->seconds * 0.11f;
    float x = sinf(t * TURN * 3.0f + phase);
    float y = sinf(t * TURN * 2.0f + phase * 1.7f);
    float nudge = value * 0.3f;
    return (Vector3f){x * (0.9f + nudge), y * (0.9f - nudge), 0.0f};
}

static const SceneNode FIGURE_ROOT = {.name = "figure",
                                      .kind = SCENE_NODE_WAVEFORM,
                                      .rest = SCENE_POSE_REST,
                                      .wave = lissajous,
                                      .waveSource = SCENE_WAVE_SAMPLES,
                                      .wavePoints = FIGURE_POINTS,
                                      .blend = DRAW_ADD,
                                      .color = 0x203018};

const ScenePreset *Waves_Lissajous(void) {
    static const ScenePreset preset = {
        .name = "lissajous",
        .category = "Drawing",
        .look = {.root = &FIGURE_ROOT,
                 .camera = &FLAT_CAMERA,
                 // Almost no fade and a dim additive line: the figure builds
                 // up over hundreds of frames instead of being redrawn, which
                 // is what makes this one a drawing rather than a wave.
                 .visual = {.zoomRate = 0.001f,
                            .spin = 0.002f,
                            .fade = 0.012f,
                            .blurPasses = 0,
                            .paletteDrift = 0.03f,
                            .audioGain = 0.3f}}};
    return &preset;
}
