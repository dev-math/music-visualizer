#include "core/scene.h"
#include "draw/raster.h"
#include <assert.h>
#include <math.h>
#include <stddef.h>

void FrameParams_SetMusic(FrameParams *params, const FeatureTracker *tracker) {
    assert(params != NULL && tracker != NULL);

    params->samples = FeatureTracker_Window(tracker, &params->sampleCount);
    params->spectrum = FeatureTracker_Spectrum(tracker, &params->spectrumCount);
}

void FrameParams_SetPalette(FrameParams *params, const ImagePalette *palette) {
    assert(params != NULL && palette != NULL);
    assert(palette->count >= 0 && palette->count <= IMAGE_PALETTE_SIZE);

    params->palette = *palette;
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

    Vertex vertex = {{(int)x, (int)y}, clip.z / w, VERTEX_UNSHADED};
    *out = vertex;
    return true;
}

// Where the light comes from, as the direction pointing TOWARDS it, in world
// space: above, to the left, and towards the viewer. A single fixed direction
// is the whole lighting rig -- the scene already spins, and a spinning object
// under a fixed light is what makes its shape readable.
static const Vector3f LIGHT_FROM = {-0.41f, 0.61f, 0.68f};

// How much of the colour a surface keeps when it faces away from the light,
// and how much the light itself adds. They sum to 1, so a facet square on to
// the light is the colour as authored and one facing away is dim rather than
// black -- a black facet reads as a hole rather than as a shadow.
static const float AMBIENT = 0.25f;
static const float DIFFUSE = 0.75f;

static float dot(Vector3f a, Vector3f b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

// The normal has to be taken into world space before it can be compared with
// the light, and as a DIRECTION: it must not pick up the model's position, or
// moving the model would relight it. Renormalising afterwards is what makes a
// uniform scale harmless.
//
// Lambert's cosine law is the diffuse term: a surface square on to the light
// catches the most of it and one edge-on catches none, which the dot product
// of two unit vectors gives directly. Facets facing away clamp to zero rather
// than going negative.
float Scene_ShadeFor(Vector3f objectNormal, Mat4 world) {
    Vector3f normal = Mat4_TransformDirection(world, objectNormal);
    float length = sqrtf(dot(normal, normal));
    if (length <= 0.0f)
        return AMBIENT;

    Vector3f unit = {normal.x / length, normal.y / length, normal.z / length};
    float facing = dot(unit, LIGHT_FROM);
    if (facing < 0.0f)
        facing = 0.0f;
    return AMBIENT + DIFFUSE * facing;
}

// One triangle on its way to the rasteriser: where its corners are in the
// node's own space, how lit each one is, and what colour it is. Grouped
// because the three travel together, and a function taking nine loose
// arguments is one nobody can call correctly.
typedef struct {
    Vector3f corner[3];
    float shade[3];
    Color color;
} SceneTriangle;

#define SCENE_TRIANGLE_UNSHADED                                                \
    {VERTEX_UNSHADED, VERTEX_UNSHADED, VERTEX_UNSHADED}

// Only triangles with a corner the camera cannot see at all are dropped.
// One that merely leaves the viewport is drawn clipped, so geometry that
// grows past the edge loses the part that left instead of vanishing whole --
// which is what used to happen on every loud passage, the bass swelling the
// model until its triangles popped out of existence.
static void draw_triangle(Framebuffer *fb, Mat4 transform,
                          const SceneTriangle *triangle, bool wireframe) {
    int width = Framebuffer_Width(fb);
    int height = Framebuffer_Height(fb);
    Vertex at[3];
    for (int corner = 0; corner < 3; corner++) {
        if (!project(transform, triangle->corner[corner], width, height,
                     &at[corner]))
            return;
        at[corner].shade = triangle->shade[corner];
    }

    if (wireframe)
        Draw_TrianglePerimeterClipped(fb, at[0].position, at[1].position,
                                      at[2].position, triangle->color);
    else
        Draw_FilledTriangleDepth(fb, at[0], at[1], at[2], triangle->color);
}

// A mesh is lit rather than painted. Before this each face took the next
// colour from a palette, which gave a dense mesh the look of a harlequin
// patchwork; brightness from the surface's own orientation is what makes the
// shape readable instead.
static void draw_model_node(Framebuffer *fb, const SceneNode *node, Mat4 world,
                            Mat4 transform, const FrameParams *params) {
    const Model *model = node->model;
    assert(model != NULL);

    for (int i = 0; i < model->facesSize; i++) {
        const Face *face = &model->faces[i];
        SceneTriangle triangle = {.color = node->color};
        for (int corner = 0; corner < 3; corner++) {
            int index = face->edges[corner].positionIndex;
            triangle.corner[corner] = model->vertices[index];
            triangle.shade[corner] =
                model->normals != NULL
                    ? Scene_ShadeFor(model->normals[index], world)
                    : VERTEX_UNSHADED;
        }
        draw_triangle(fb, transform, &triangle, params->wireframe);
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

// The surface function is evaluated per corner, so neighbouring cells agree
// on the corners they share and the surface has no seams.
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
            SceneTriangle first = {.corner = {corner00, corner10, corner11},
                                   .shade = SCENE_TRIANGLE_UNSHADED,
                                   .color = facet};
            SceneTriangle second = {.corner = {corner00, corner11, corner01},
                                    .shade = SCENE_TRIANGLE_UNSHADED,
                                    .color = facet};
            draw_triangle(fb, transform, &first, params->wireframe);
            draw_triangle(fb, transform, &second, params->wireframe);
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

// Two matrices travel down the tree, not one. `world` is model-to-world,
// which is what lighting needs: a normal has to meet the light in a space
// they share, and once the projection has been multiplied in there is no way
// to recover it. `viewProjection` turns that into clip space for drawing.
static void render_node(Framebuffer *fb, const SceneNode *node, Mat4 world,
                        Mat4 viewProjection, const FrameParams *params) {
    ScenePose pose = SceneNode_Pose(node, params);
    Mat4 here = Mat4_Multiply(world, ScenePose_Transform(&pose));
    Mat4 transform = Mat4_Multiply(viewProjection, here);

    switch (node->kind) {
    case SCENE_NODE_GROUP:
        break;
    case SCENE_NODE_MODEL:
        draw_model_node(fb, node, here, transform, params);
        break;
    case SCENE_NODE_SURFACE:
        draw_surface_node(fb, node, transform, params);
        break;
    case SCENE_NODE_WAVEFORM:
        draw_waveform_node(fb, node, transform, params);
        break;
    }

    for (int i = 0; i < node->childCount; i++)
        render_node(fb, &node->children[i], here, viewProjection, params);
}

void Scene_Render(Framebuffer *fb, const SceneNode *root, Mat4 viewProjection,
                  const FrameParams *params) {
    assert(fb != NULL && root != NULL && params != NULL);
    render_node(fb, root, Mat4_Identity(), viewProjection, params);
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
