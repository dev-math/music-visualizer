#include "scenes/sparks.h"

#include <math.h>

static const float TURN = 6.28318530717958647692f;

static const SceneCamera FLAT_CAMERA = {
    .distance = 2.2f, .tilt = 0.0f, .fieldOfView = 1.2f};

// A repeatable scatter in 0..1: the fractional part of a large sine is spread
// evenly enough to pass for random, and it is the same every frame, so a
// mote keeps its place instead of flickering to a new one. `salt` gives each
// use of it a different pattern.
static float scatter(float t, float salt) {
    float spread = sinf(t * 127.1f + salt) * 43758.5453f;
    return spread - floorf(spread);
}

// --- Particles: a rising field of motes ----------------------------------

enum { MOTE_COUNT = 700 };

static Vector3f motes(float t, float value, const FrameParams *params) {
    float x = scatter(t, 0.0f) * 2.0f - 1.0f;
    float base = scatter(t, 7.3f) * 2.0f;
    // Each mote rises at its own speed and wraps round the top, so the field
    // never settles; the sound under it shoves it sideways.
    float speed = 0.05f + scatter(t, 3.1f) * 0.12f;
    float rise = fmodf(base + params->seconds * speed, 2.0f) - 1.0f;
    return (Vector3f){x + value * 0.2f, rise, 0.0f};
}

static const SceneBinding MOTE_BINDINGS[] = {
    {SCENE_SOURCE_BASS, SCENE_TARGET_SCALE_X, 0.3f, 0.9f},
};

static const SceneNode MOTE_ROOT = {.name = "motes",
                                    .kind = SCENE_NODE_WAVEFORM,
                                    .rest = SCENE_POSE_REST,
                                    .bindings = MOTE_BINDINGS,
                                    .bindingCount = 1,
                                    .wave = motes,
                                    .waveSource = SCENE_WAVE_SAMPLES,
                                    .wavePoints = MOTE_COUNT,
                                    .dotSize = 2,
                                    .blend = DRAW_ADD,
                                    .color = 0x404860};

const ScenePreset *Sparks_Motes(void) {
    static const ScenePreset preset = {
        .name = "motes",
        .category = "Particles",
        .look = {.root = &MOTE_ROOT,
                 .camera = &FLAT_CAMERA,
                 // Barely any zoom and a slow pan: the motes leave short
                 // streaks rather than being smeared across the frame.
                 // A small cover off to one side, adding its light
                 // rather than covering anything: among drifting motes it
                 // reads as another light in the scene instead of a panel
                 // pasted over them.
                 .visual = {.zoomRate = 0.002f,
                            .driftY = 0.0008f,
                            .fade = 0.09f,
                            .blurPasses = 1,
                            .paletteDrift = 0.02f,
                            .audioGain = 0.5f,
                            // Low, because adding light inside the
                            // feedback loop builds up: each frame adds and
                            // only a fraction decays away, so the steady
                            // brightness is roughly the addition divided by
                            // the fade. At 0.55 it pinned the frame white.
                            .coverOpacity = 0.12f,
                            .coverSize = 0.30f,
                            .coverSpin = -0.15f,
                            .coverX = 0.35f,
                            .coverY = -0.25f,
                            .coverAdditive = true}}};
    return &preset;
}

// --- Sparkle: points placed by the spectrum ------------------------------

enum { TWINKLE_COUNT = 512 };

// Each point belongs to one band, so a cymbal lights the outer ring while a
// bass note lights the middle: the magnitude is what pushes it out from the
// radius it was scattered to.
static Vector3f twinkle(float t, float value, const FrameParams *params) {
    float angle = t * TURN * 9.0f + params->seconds * 0.25f;
    float radius = 0.15f + scatter(t, 11.0f) * 0.85f;
    float push = sqrtf(value) * 0.04f;
    return (Vector3f){cosf(angle) * (radius + push),
                      sinf(angle) * (radius + push), 0.0f};
}

static const SceneBinding TWINKLE_BINDINGS[] = {
    {SCENE_SOURCE_TREBLE, SCENE_TARGET_SCALE_XYZ, 0.4f, 0.85f},
};

static const SceneNode TWINKLE_ROOT = {.name = "twinkle",
                                       .kind = SCENE_NODE_WAVEFORM,
                                       .rest = SCENE_POSE_REST,
                                       .bindings = TWINKLE_BINDINGS,
                                       .bindingCount = 1,
                                       .wave = twinkle,
                                       .waveSource = SCENE_WAVE_SPECTRUM,
                                       .wavePoints = TWINKLE_COUNT,
                                       .dotSize = 1,
                                       .blend = DRAW_ADD,
                                       .color = 0x90A0C0};

const ScenePreset *Sparks_Twinkle(void) {
    static const ScenePreset preset = {
        .name = "twinkle",
        .category = "Sparkle",
        .look = {.root = &TWINKLE_ROOT,
                 .camera = &FLAT_CAMERA,
                 // A short trail and no blur, so the points stay points: a
                 // sparkle that smeared would be a haze.
                 .visual = {.zoomRate = 0.012f,
                            .spin = -0.008f,
                            .fade = 0.14f,
                            .blurPasses = 0,
                            .paletteDrift = 0.10f,
                            .audioGain = 0.9f}}};
    return &preset;
}

// --- Supernova: rays from the middle -------------------------------------

enum { RAY_COUNT = 64, RAY_POINTS = 1024 };

// One strip drawing many separate rays: it walks out along a ray and back to
// the middle before starting the next, so the return trip hides inside the
// one before it and each ray reads as its own line.
static Vector3f rays(float t, float value, const FrameParams *params) {
    float along = t * RAY_COUNT;
    float which = floorf(along);
    float phase = along - which;
    float reach = phase < 0.5f ? phase * 2.0f : (1.0f - phase) * 2.0f;

    float angle = which / RAY_COUNT * TURN + params->seconds * 0.15f;
    float length = 0.2f + fabsf(value) * 1.3f;
    return (Vector3f){cosf(angle) * reach * length,
                      sinf(angle) * reach * length, 0.0f};
}

static const SceneBinding RAY_BINDINGS[] = {
    {SCENE_SOURCE_BEAT_PULSE, SCENE_TARGET_SCALE_XYZ, 0.5f, 1.0f},
};

static const SceneNode RAY_ROOT = {.name = "rays",
                                   .kind = SCENE_NODE_WAVEFORM,
                                   .rest = SCENE_POSE_REST,
                                   .bindings = RAY_BINDINGS,
                                   .bindingCount = 1,
                                   .wave = rays,
                                   .waveSource = SCENE_WAVE_SAMPLES,
                                   .wavePoints = RAY_POINTS,
                                   .blend = DRAW_ADD,
                                   .color = 0x3A2610};

const ScenePreset *Sparks_Rays(void) {
    static const ScenePreset preset = {
        .name = "rays",
        .category = "Supernova",
        .look = {.root = &RAY_ROOT,
                 .camera = &FLAT_CAMERA,
                 // Thrown outward hard, so each frame's rays fly off behind
                 // the new ones and the middle keeps erupting. The fade has
                 // to keep up with that: rays are drawn additively and cross
                 // at the centre, so too long a trail burns the middle of
                 // the frame to white.
                 .visual = {.zoomRate = 0.055f,
                            .fade = 0.16f,
                            .blurPasses = 1,
                            .paletteDrift = 0.05f,
                            .audioGain = 0.9f}}};
    return &preset;
}
