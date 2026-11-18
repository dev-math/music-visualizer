#include "core/scene.h"
#include "draw/raster.h"
#include <assert.h>
#include <math.h>
#include <stddef.h>

// A colour per face so a mesh's shape reads without lighting, walked along by
// the treble: bright passages recolour the model without moving it.
static const Color FACE_PALETTE[] = {0xFF4136, 0xFF851B, 0xFFDC00, 0x2ECC40,
                                     0x0074D9, 0xB10DC9, 0xF012BE, 0x01FF70};
enum { FACE_PALETTE_SIZE = sizeof FACE_PALETTE / sizeof FACE_PALETTE[0] };

void FrameParams_SetMusic(FrameParams *params, const float *window, int count,
                          const FeatureTracker *tracker) {
    assert(params != NULL && window != NULL && count > 0 && tracker != NULL);

    params->samples = window;
    params->sampleCount = count;
    params->spectrum = FeatureTracker_Spectrum(tracker, &params->spectrumCount);
}

static float source_value(SceneSource source, const FrameParams *params) {
    switch (source) {
    case SCENE_SOURCE_SECONDS:
        return params->seconds;
    case SCENE_SOURCE_BASS:
        return params->audio.bass;
    case SCENE_SOURCE_MID:
        return params->audio.mid;
    case SCENE_SOURCE_TREBLE:
        return params->audio.treble;
    case SCENE_SOURCE_BEAT:
        return params->audio.beat ? 1.0f : 0.0f;
    case SCENE_SOURCE_BEAT_STRENGTH:
        return params->audio.beatStrength;
    case SCENE_SOURCE_BEAT_PULSE:
        return params->audio.beatPulse;
    }
    assert(!"unknown scene source");
    return 0.0f;
}

static void write_target(ScenePose *pose, SceneTarget target, float value) {
    switch (target) {
    case SCENE_TARGET_SCALE_XYZ:
        pose->scale = (Vector3f){value, value, value};
        return;
    case SCENE_TARGET_SCALE_X:
        pose->scale.x = value;
        return;
    case SCENE_TARGET_SCALE_Y:
        pose->scale.y = value;
        return;
    case SCENE_TARGET_SCALE_Z:
        pose->scale.z = value;
        return;
    case SCENE_TARGET_ROTATION_X:
        pose->rotation.x = value;
        return;
    case SCENE_TARGET_ROTATION_Y:
        pose->rotation.y = value;
        return;
    case SCENE_TARGET_ROTATION_Z:
        pose->rotation.z = value;
        return;
    case SCENE_TARGET_POSITION_X:
        pose->position.x = value;
        return;
    case SCENE_TARGET_POSITION_Y:
        pose->position.y = value;
        return;
    case SCENE_TARGET_POSITION_Z:
        pose->position.z = value;
        return;
    }
    assert(!"unknown scene target");
}

ScenePose SceneNode_Pose(const SceneNode *node, const FrameParams *params) {
    assert(node != NULL && params != NULL);

    ScenePose pose = node->rest;
    for (int i = 0; i < node->bindingCount; i++) {
        const SceneBinding *binding = &node->bindings[i];
        float value = binding->offset +
                      binding->gain * source_value(binding->source, params);
        write_target(&pose, binding->target, value);
    }

    if (node->Animate != NULL)
        node->Animate(&pose, params);
    return pose;
}

Mat4 ScenePose_Transform(const ScenePose *pose) {
    assert(pose != NULL);

    Mat4 rotation =
        Mat4_Multiply(Mat4_RotationZ(pose->rotation.z),
                      Mat4_Multiply(Mat4_RotationY(pose->rotation.y),
                                    Mat4_RotationX(pose->rotation.x)));
    Mat4 scaled = Mat4_Multiply(
        rotation, Mat4_Scale(pose->scale.x, pose->scale.y, pose->scale.z));

    return Mat4_Multiply(
        Mat4_Translation(pose->position.x, pose->position.y, pose->position.z),
        scaled);
}

// How far in front of the camera a corner has to be to have a projection.
// Exactly on the camera plane there is none, and just in front of it the
// divide below sends the corner off towards infinity.
static const float NEAREST_W = 0.001f;

// How far outside the frame a projected corner may land before the triangle
// is given up on. The rasteriser clips happily, but `(int)` of a float past
// INT_MAX is undefined behaviour, and a corner a hair in front of the camera
// projects arbitrarily far out. A million pixels is thousands of screens
// away, so nothing legitimate is lost; proper near-plane clipping, which
// would cut such a triangle instead of dropping it, is the upgrade.
static const float WIDEST_PIXEL = 1.0e6f;

// Clip space [-1, 1] to pixels, keeping z as the depth the z-buffer sorts
// on. False when the corner has no usable projection -- behind the camera,
// or so far out that the cast to pixels would overflow. Corners merely
// outside the frame project fine and are the rasteriser's business.
static bool project(Mat4 transform, Vector3f point, int width, int height,
                    Vertex *out) {
    float w = 0.0f;
    Vector3f clip = Mat4_TransformPointHomogeneous(transform, point, &w);
    if (w < NEAREST_W)
        return false;

    float x = (clip.x / w + 1.0f) * (width - 1) / 2.0f;
    float y = (1.0f - clip.y / w) * (height - 1) / 2.0f;
    if (!(fabsf(x) < WIDEST_PIXEL) || !(fabsf(y) < WIDEST_PIXEL))
        return false;

    Vertex vertex = {{(int)x, (int)y}, clip.z / w};
    *out = vertex;
    return true;
}

// Only triangles with a corner the camera cannot see at all are dropped.
// One that merely leaves the viewport is drawn clipped, so geometry that
// grows past the edge loses the part that left instead of vanishing whole --
// which is what used to happen on every loud passage, the bass swelling the
// model until its triangles popped out of existence.
static void draw_triangle(Framebuffer *fb, Mat4 transform, Vector3f a,
                          Vector3f b, Vector3f c, Color color, bool wireframe) {
    int width = Framebuffer_Width(fb);
    int height = Framebuffer_Height(fb);
    Vertex va, vb, vc;
    if (!project(transform, a, width, height, &va) ||
        !project(transform, b, width, height, &vb) ||
        !project(transform, c, width, height, &vc))
        return;

    if (wireframe)
        Draw_TrianglePerimeterClipped(fb, va.position, vb.position, vc.position,
                                      color);
    else
        Draw_FilledTriangleDepth(fb, va, vb, vc, color);
}

static void draw_model_node(Framebuffer *fb, const SceneNode *node,
                            Mat4 transform, const FrameParams *params) {
    const Model *model = node->model;
    assert(model != NULL);

    int shift = (int)(params->audio.treble * FACE_PALETTE_SIZE);
    for (int i = 0; i < model->facesSize; i++) {
        const Face *face = &model->faces[i];
        draw_triangle(
            fb, transform, model->vertices[face->edges[0].positionIndex],
            model->vertices[face->edges[1].positionIndex],
            model->vertices[face->edges[2].positionIndex],
            FACE_PALETTE[(i + shift) % FACE_PALETTE_SIZE], params->wireframe);
    }
}

// Neighbouring facets of a surface share one colour, so a deformed sheet
// reads as a silhouette with nothing inside it. Dimming every other cell
// gives the geometry edges to catch the eye, which is as much shading as a
// program with no lighting model can offer.
static Color shaded(Color color, bool darker) {
    if (!darker)
        return color;

    Color dimmed = 0;
    for (int shift = 0; shift <= 16; shift += 8) {
        unsigned channel = ((color >> shift) & 0xFFu) * 5u / 8u;
        dimmed |= (Color)channel << shift;
    }
    return dimmed;
}

// The grid is walked cell by cell, each cell split into two triangles. The
// function is evaluated per corner, so neighbouring cells agree on the
// corners they share and the surface has no seams.
static void draw_surface_node(Framebuffer *fb, const SceneNode *node,
                              Mat4 transform, const FrameParams *params) {
    assert(node->surface != NULL);
    assert(node->surfaceColumns >= 1 && node->surfaceRows >= 1);

    for (int column = 0; column < node->surfaceColumns; column++) {
        float u0 = (float)column / node->surfaceColumns;
        float u1 = (float)(column + 1) / node->surfaceColumns;
        for (int row = 0; row < node->surfaceRows; row++) {
            float v0 = (float)row / node->surfaceRows;
            float v1 = (float)(row + 1) / node->surfaceRows;

            Vector3f corner00 = node->surface(u0, v0, params);
            Vector3f corner10 = node->surface(u1, v0, params);
            Vector3f corner11 = node->surface(u1, v1, params);
            Vector3f corner01 = node->surface(u0, v1, params);

            Color facet = shaded(node->color, (column + row) % 2 == 1);
            draw_triangle(fb, transform, corner00, corner10, corner11, facet,
                          params->wireframe);
            draw_triangle(fb, transform, corner00, corner11, corner01, facet,
                          params->wireframe);
        }
    }
}

// The numbers this node walks along, or nothing at all when there is no
// music: a waveform with no sound to draw simply does not appear.
static const float *wave_values(const SceneNode *node,
                                const FrameParams *params, int *outCount) {
    if (node->waveSource == SCENE_WAVE_SPECTRUM) {
        *outCount = params->spectrumCount;
        return params->spectrum;
    }
    *outCount = params->sampleCount;
    return params->samples;
}

// Unlike geometry, a waveform is *meant* to run off the edge -- Milkdrop's
// waves are wider than the screen -- so these points are clipped rather than
// dropped. A point behind the camera is skipped: the perspective divide
// turns it inside out, and a line to it would sweep across the frame.
static void draw_waveform_node(Framebuffer *fb, const SceneNode *node,
                               Mat4 transform, const FrameParams *params) {
    assert(node->wave != NULL && node->wavePoints >= 2);

    int count = 0;
    const float *values = wave_values(node, params, &count);
    if (values == NULL || count <= 0)
        return;

    int width = Framebuffer_Width(fb);
    int height = Framebuffer_Height(fb);
    bool joined = false;
    Pixel previous = {0, 0};

    for (int point = 0; point < node->wavePoints; point++) {
        float along = (float)point / (node->wavePoints - 1);
        float value = values[(int)(along * (count - 1))];
        Vertex at;
        if (!project(transform, node->wave(along, value, params), width, height,
                     &at) ||
            at.depth < -1.0f || at.depth > 1.0f) {
            joined = false;
            continue;
        }

        if (node->dotSize > 0)
            Draw_Dot(fb, at.position, node->dotSize, node->color, node->blend);
        else if (joined)
            Draw_LineClipped(fb, previous, at.position, node->color,
                             node->blend);
        previous = at.position;
        joined = true;
    }
}

static void render_node(Framebuffer *fb, const SceneNode *node, Mat4 parent,
                        const FrameParams *params) {
    ScenePose pose = SceneNode_Pose(node, params);
    Mat4 transform = Mat4_Multiply(parent, ScenePose_Transform(&pose));

    switch (node->kind) {
    case SCENE_NODE_GROUP:
        break;
    case SCENE_NODE_MODEL:
        draw_model_node(fb, node, transform, params);
        break;
    case SCENE_NODE_SURFACE:
        draw_surface_node(fb, node, transform, params);
        break;
    case SCENE_NODE_WAVEFORM:
        draw_waveform_node(fb, node, transform, params);
        break;
    }

    for (int i = 0; i < node->childCount; i++)
        render_node(fb, &node->children[i], transform, params);
}

void Scene_Render(Framebuffer *fb, const SceneNode *root, Mat4 viewProjection,
                  const FrameParams *params) {
    assert(fb != NULL && root != NULL && params != NULL);
    render_node(fb, root, viewProjection, params);
}

static float camera_value(const SceneCamera *camera, SceneCameraTarget target,
                          float rest, const FrameParams *params) {
    float value = rest;
    for (int i = 0; i < camera->bindingCount; i++) {
        const SceneCameraBinding *binding = &camera->bindings[i];
        if (binding->target == target)
            value = binding->offset +
                    binding->gain * source_value(binding->source, params);
    }
    return value;
}

// Near and far are fixed: the camera moves between them, and a model fitted
// into [-1, 1]^3 never comes close to either.
static const float NEAR_PLANE = 0.1f;
static const float FAR_PLANE = 100.0f;

Mat4 SceneCamera_ViewProjection(const SceneCamera *camera, float aspect,
                                const FrameParams *params) {
    assert(camera != NULL && params != NULL && aspect > 0.0f);

    float distance =
        camera_value(camera, SCENE_CAMERA_DISTANCE, camera->distance, params);
    float tilt = camera_value(camera, SCENE_CAMERA_TILT, camera->tilt, params);
    float fieldOfView = camera_value(camera, SCENE_CAMERA_FIELD_OF_VIEW,
                                     camera->fieldOfView, params);

    Mat4 view = Mat4_Multiply(Mat4_Translation(0.0f, 0.0f, -distance),
                              Mat4_RotationX(tilt));
    Mat4 projection =
        Mat4_Perspective(fieldOfView, aspect, NEAR_PLANE, FAR_PLANE);
    return Mat4_Multiply(projection, view);
}
