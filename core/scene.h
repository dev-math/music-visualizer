#ifndef CORE_SCENE_H
#define CORE_SCENE_H

#include "core/features.h"
#include "draw/framebuffer.h"
#include "draw/image.h"
#include "draw/raster.h"
#include "math/mat4.h"
#include "mesh/model.h"
#include <stdbool.h>

// A scene is a tree of nodes, and it is data: the caller owns every node and
// every binding, usually as static arrays, so nothing here allocates and
// nothing needs freeing. Rendering never writes to a node, which is what
// lets a whole scene be declared `static const`.

// What a preset asks the effect chain for. The names are Milkdrop's, but
// these are *amounts* rather than absolutes, so an all-zero struct means
// "leave the frame alone": there is no hidden default and nothing to forget
// to set. Milkdrop's `zoom` is 1 + zoomRate and its `decay` is 1 - fade.
//
// A scene with no knobs set therefore has no trail at all, which is what
// makes the chain's behaviour a property of the preset rather than of
// constants buried in the effects.
typedef struct {
    float zoomRate; // of the frame pushed outward per frame; 0.015 drifts out
    float spin;     // radians per frame about the pivot
    // Where zoom and spin pivot: 0 is the middle of the frame, -1 and 1 its
    // edges. Milkdrop's cx/cy run 0..1, so this is 2 * cx - 1.
    float pivotX, pivotY;
    // Constant pan, in fractions of the frame per frame; 0.01 moves the
    // image a hundredth of the way across each frame.
    float driftX, driftY;
    float fade;         // brightness lost per frame; 0.06 is a medium trail
    int blurPasses;     // 0 leaves it sharp, 1 is the soft pass, 2 softer
    float paletteDrift; // tints walked per second even without a beat
    float audioGain;    // how hard the music modulates the motion; 1 is normal
} VisualKnobs;

// The cover art is deliberately NOT a knob. It is a property of the track
// rather than of the look: whatever is playing, its picture fills the frame
// behind the scene at one fixed, modest weight (effects/sprite.c). Making it
// per-preset meant seven of ten presets silently showed nothing, and the
// three that did each chose a different size, turn and opacity -- which read
// as three bugs rather than one effect.

// What a frame knows about the world. Everything the music can drive reads
// its numbers from here.
typedef struct {
    float seconds;
    AudioFeatures audio;
    bool wireframe; // outlines instead of filled faces, for debugging shapes

    // The music itself, for a scene that draws the sound rather than only
    // reacting to three numbers about it: the window the features were
    // measured from, and the spectrum of that window. Both are NULL when
    // there is no track, so anything reading them must cope with that.
    const float *samples;
    int sampleCount;
    const float *spectrum;
    int spectrumCount;
    // The cover art of the track being played, or NULL when there is none --
    // most files have none, and there is no track at all in the idle path.
    // Owned by whatever supplied the frame, exactly like the samples above.
    const Image *cover;
    // The colours that cover is mostly made of, which is what gives the
    // track its own look rather than only its own backdrop. A count of 0 is
    // "no palette" and leaves the colours of the frame alone.
    //
    // Carried as a value rather than taken from the cover here, because
    // reading it off the picture is work that belongs to the track: it
    // cannot change until the track does, and sampling the cover is already
    // the most expensive thing a frame does.
    ImagePalette palette;

    VisualKnobs visual; // what the effects should do with the frame
} FrameParams;

// Hands the scene the music the features were just measured from. A scene
// that only reacts to the band levels never needs this; one that draws a
// waveform or a spectrum does. The tracker keeps its own copy of both, so
// there is no caller buffer to outlive here.
void FrameParams_SetMusic(FrameParams *params, const FeatureTracker *tracker);

// Hands the scene the colours of the track's cover art. Taken by whoever
// owns the track, once, when the cover is loaded -- the palette is copied in
// rather than pointed at, because it is sixteen bytes and because a frame
// that borrowed it would have to outlive a track change.
//
// A palette whose count is not between 0 and IMAGE_PALETTE_SIZE is a caller
// that built one wrongly and aborts here, where the mistake is, rather than
// being read as colours in a pass over the frame.
void FrameParams_SetPalette(FrameParams *params, const ImagePalette *palette);

// Where a node sits this frame: its resting pose with the bindings applied.
typedef struct {
    Vector3f position;
    Vector3f rotation; // radians, applied X then Y then Z
    Vector3f scale;
} ScenePose;

// A zero-initialised pose would have zero scale and collapse to nothing, so
// scene literals start from this instead.
#define SCENE_POSE_REST                                                        \
    {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}}

typedef enum {
    SCENE_SOURCE_SECONDS,
    SCENE_SOURCE_BASS,
    SCENE_SOURCE_MID,
    SCENE_SOURCE_TREBLE,
    SCENE_SOURCE_BEAT,          // 1 on the window a beat starts, else 0
    SCENE_SOURCE_BEAT_STRENGTH, // how far over the threshold that window was
    // 1 on the window a beat starts and easing back to 0 over a fraction of
    // a second. This is the one to bind anything that MOVES to: a beat lasts
    // a single 33 ms frame, which the eye reads as a flicker rather than a
    // kick.
    SCENE_SOURCE_BEAT_PULSE,
} SceneSource;

typedef enum {
    SCENE_TARGET_SCALE_XYZ, // all three axes at once
    SCENE_TARGET_SCALE_X,
    SCENE_TARGET_SCALE_Y,
    SCENE_TARGET_SCALE_Z,
    SCENE_TARGET_ROTATION_X,
    SCENE_TARGET_ROTATION_Y,
    SCENE_TARGET_ROTATION_Z,
    SCENE_TARGET_POSITION_X,
    SCENE_TARGET_POSITION_Y,
    SCENE_TARGET_POSITION_Z,
} SceneTarget;

// One parameter of one node, wired to one number the music provides:
//
//     value = offset + gain * source
//
// so {SCENE_SOURCE_BASS, SCENE_TARGET_SCALE_XYZ, 0.4f, 1.0f} swells a node
// from its normal size up to 1.4x on a heavy bass. The binding replaces that
// field of the resting pose rather than adding to it; a node's bindings are
// applied in order, so a later one wins.
typedef struct {
    SceneSource source;
    SceneTarget target;
    float gain;
    float offset;
} SceneBinding;

typedef enum {
    SCENE_NODE_GROUP,    // nothing of its own: a transform its children inherit
    SCENE_NODE_MODEL,    // a mesh loaded from an OBJ file
    SCENE_NODE_SURFACE,  // geometry computed by a function
    SCENE_NODE_WAVEFORM, // a strip of points taken from the music
} SceneNodeKind;

// Which numbers a waveform node walks along.
typedef enum {
    SCENE_WAVE_SAMPLES,  // the window itself: the shape of the sound
    SCENE_WAVE_SPECTRUM, // its magnitudes: the shape of its frequencies
} SceneWaveSource;

// A point on a parametric surface. u and v run 0..1 across the grid, and the
// music is in scope, so the shape itself can move:
//
//     static Vector3f ripple(float u, float v, const FrameParams *p) {
//         float r = 0.5f + 0.2f * p->audio.bass * sinf(6.0f * u + p->seconds);
//         return (Vector3f){r * cosf(u * 6.2832f), v - 0.5f,
//                           r * sinf(u * 6.2832f)};
//     }
typedef Vector3f (*SurfaceFunction)(float u, float v,
                                    const FrameParams *params);

// A point on a waveform. t runs 0..1 along the strip and value is the sample
// (or magnitude) there, so where the sound goes is the function's choice --
// across the screen, around a circle, out along a radius:
//
//     static Vector3f ribbon(float t, float value, const FrameParams *p) {
//         (void)p;
//         return (Vector3f){t * 2.0f - 1.0f, value * 0.8f, 0.0f};
//     }
typedef Vector3f (*WaveFunction)(float t, float value,
                                 const FrameParams *params);

typedef struct SceneNode SceneNode;
struct SceneNode {
    const char *name;
    SceneNodeKind kind;

    ScenePose rest;
    const SceneBinding *bindings;
    int bindingCount;
    // Escape hatch for anything a binding cannot say. It runs after the
    // bindings and sees what they wrote, so it can adjust or replace them.
    void (*Animate)(ScenePose *pose, const FrameParams *params);

    const Model *model;      // SCENE_NODE_MODEL, must not be NULL
    SurfaceFunction surface; // SCENE_NODE_SURFACE, must not be NULL
    int surfaceColumns;      // cells across the u direction, >= 1
    int surfaceRows;         // cells across the v direction, >= 1
    Color color;             // SCENE_NODE_SURFACE and SCENE_NODE_MODEL

    WaveFunction wave;          // SCENE_NODE_WAVEFORM, must not be NULL
    SceneWaveSource waveSource; // samples or spectrum
    int wavePoints;             // points along the strip, >= 2
    int dotSize;                // 0 joins the points, >= 1 draws dots
    DrawBlend blend;            // replace the pixels, or add light into them

    const SceneNode *children;
    int childCount;
};

// The node's resting pose with its bindings and callback applied.
ScenePose SceneNode_Pose(const SceneNode *node, const FrameParams *params);

// How brightly lit a point on a mesh is: 0 is black, 1 is the colour as
// authored. `objectNormal` is which way the surface faces in the model's own
// space (Model keeps one per vertex) and `world` is where the model sits, so
// the normal can be brought into the space the light lives in.
//
// Exposed because it is the lighting model itself, and a brightness is worth
// checking directly rather than inferred from pixels: turning a model moves
// its vertices on screen, so a rendered frame changes either way and cannot
// tell you whether the light stayed put.
float Scene_ShadeFor(Vector3f objectNormal, Mat4 world);

// Scale, then rotate about X, Y, Z, then translate: T * Rz * Ry * Rx * S.
Mat4 ScenePose_Transform(const ScenePose *pose);

// Draws the tree depth-first. Each node's transform is multiplied into its
// parent's, so driving a parent moves everything beneath it. fb keeps
// whatever is already in it; clearing is the caller's business.
void Scene_Render(Framebuffer *fb, const SceneNode *root, Mat4 viewProjection,
                  const FrameParams *params);

// The camera is driven the same way, with its own small set of targets.
// (SceneLook, at the bottom of this header, ties a tree to one of these.)
typedef enum {
    SCENE_CAMERA_DISTANCE, // how far back from the origin, > 0
    SCENE_CAMERA_TILT,     // radians about x
    SCENE_CAMERA_FIELD_OF_VIEW,
} SceneCameraTarget;

typedef struct {
    SceneSource source;
    SceneCameraTarget target;
    float gain;
    float offset;
} SceneCameraBinding;

typedef struct {
    float distance;
    float tilt;
    float fieldOfView;
    const SceneCameraBinding *bindings;
    int bindingCount;
} SceneCamera;

// World -> clip for this frame: the camera's own bindings applied, then the
// view and the perspective projection for the given aspect ratio.
Mat4 SceneCamera_ViewProjection(const SceneCamera *camera, float aspect,
                                const FrameParams *params);

// Everything that makes one look: the tree to draw, the camera to draw it
// with, and what the effect chain should do with the frame afterwards. These
// three only ever travel together, because changing one without the others
// is not a different look but a broken one.
typedef struct {
    const SceneNode *root;
    const SceneCamera *camera;
    VisualKnobs visual;
} SceneLook;

// A look with a name on it, which is what Milkdrop calls a preset. The
// category is the family of Milkdrop presets it answers to, so what a preset
// was aiming at stays attached to it.
typedef struct {
    const char *name;
    const char *category;
    SceneLook look;
} ScenePreset;

#endif
