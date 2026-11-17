#ifndef CORE_SCENE_H
#define CORE_SCENE_H

#include "core/features.h"
#include "draw/framebuffer.h"
#include "math/mat4.h"
#include "mesh/model.h"
#include <stdbool.h>

// A scene is a tree of nodes, and it is data: the caller owns every node and
// every binding, usually as static arrays, so nothing here allocates and
// nothing needs freeing. Rendering never writes to a node, which is what
// lets a whole scene be declared `static const`.

// What a frame knows about the world. Everything the music can drive reads
// its numbers from here.
typedef struct {
    float seconds;
    AudioFeatures audio;
    bool wireframe; // outlines instead of filled faces, for debugging shapes
} FrameParams;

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
    SCENE_NODE_GROUP,   // nothing of its own: a transform its children inherit
    SCENE_NODE_MODEL,   // a mesh loaded from an OBJ file
    SCENE_NODE_SURFACE, // geometry computed by a function
} SceneNodeKind;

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
    Color color;             // SCENE_NODE_SURFACE; models use their palette

    const SceneNode *children;
    int childCount;
};

// The node's resting pose with its bindings and callback applied.
ScenePose SceneNode_Pose(const SceneNode *node, const FrameParams *params);

// Scale, then rotate about X, Y, Z, then translate: T * Rz * Ry * Rx * S.
Mat4 ScenePose_Transform(const ScenePose *pose);

// Draws the tree depth-first. Each node's transform is multiplied into its
// parent's, so driving a parent moves everything beneath it. fb keeps
// whatever is already in it; clearing is the caller's business.
void Scene_Render(Framebuffer *fb, const SceneNode *root, Mat4 viewProjection,
                  const FrameParams *params);

// The camera is driven the same way, with its own small set of targets.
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

#endif
