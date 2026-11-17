#include "core/scene.h"
#include "draw/framebuffer.h"
#include "tests/check.h"
#include <math.h>
#include <stddef.h>

enum { WIDTH = 64, HEIGHT = 64 };
static const Color RED = 0xFF0000;
static const float TOLERANCE = 1e-5f;
// Not M_PI_2: that needs _XOPEN_SOURCE, which the -std=c17 build does not set.
static const float QUARTER_TURN = 1.57079632679489661923f;

static bool near(float actual, float expected) {
    return fabsf(actual - expected) < TOLERANCE;
}

static bool near_point(Vector3f actual, Vector3f expected) {
    return near(actual.x, expected.x) && near(actual.y, expected.y) &&
           near(actual.z, expected.z);
}

// A pose with nothing driving it must survive untouched: a scene that is
// never animated still has to render where it was authored.
static int should_keep_the_resting_pose_without_bindings(void) {
    SceneNode node = {
        .name = "still",
        .kind = SCENE_NODE_GROUP,
        .rest = {{1.0f, 2.0f, 3.0f}, {0.1f, 0.2f, 0.3f}, {2.0f, 2.0f, 2.0f}}};
    FrameParams params = {0};

    ScenePose pose = SceneNode_Pose(&node, &params);
    CHECK(near_point(pose.position, node.rest.position));
    CHECK(near_point(pose.rotation, node.rest.rotation));
    CHECK(near_point(pose.scale, node.rest.scale));
    return CHECK_RESULT();
}

// The documented order is T * Rz * Ry * Rx * S, so a pure scale and
// translation must place a unit point at scale * p + position.
static int should_compose_scale_rotation_and_translation(void) {
    ScenePose pose = {
        {10.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, {3.0f, 3.0f, 3.0f}};
    Mat4 transform = ScenePose_Transform(&pose);

    Vector3f moved =
        Mat4_TransformPoint(transform, (Vector3f){1.0f, 2.0f, 0.0f});
    CHECK(near_point(moved, (Vector3f){13.0f, 6.0f, 0.0f}));

    ScenePose turned = {
        {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, QUARTER_TURN}, {1.0f, 1.0f, 1.0f}};
    Vector3f spun =
        Mat4_TransformPoint(ScenePose_Transform(&turned), (Vector3f){1, 0, 0});
    CHECK(near_point(spun, (Vector3f){0.0f, 1.0f, 0.0f}));
    return CHECK_RESULT();
}

typedef struct {
    const char *name;
    SceneSource source;
    SceneTarget target;
    float gain;
    float offset;
    FrameParams params;
    ScenePose expected;
} BindingCase;

static int should_apply_a_binding(const BindingCase *tc) {
    SceneBinding binding = {tc->source, tc->target, tc->gain, tc->offset};
    SceneNode node = {.name = "bound",
                      .kind = SCENE_NODE_GROUP,
                      .rest = SCENE_POSE_REST,
                      .bindings = &binding,
                      .bindingCount = 1};

    ScenePose pose = SceneNode_Pose(&node, &tc->params);
    CHECK(near_point(pose.position, tc->expected.position));
    CHECK(near_point(pose.rotation, tc->expected.rotation));
    CHECK(near_point(pose.scale, tc->expected.scale));
    return CHECK_RESULT();
}

// Bindings are applied in order, so a scene author can read the list top to
// bottom and know the last word wins.
static int should_apply_bindings_in_order(void) {
    static const SceneBinding bindings[] = {
        {SCENE_SOURCE_BASS, SCENE_TARGET_SCALE_XYZ, 1.0f, 0.0f},
        {SCENE_SOURCE_MID, SCENE_TARGET_SCALE_X, 1.0f, 0.0f},
    };
    SceneNode node = {.name = "layered",
                      .kind = SCENE_NODE_GROUP,
                      .rest = SCENE_POSE_REST,
                      .bindings = bindings,
                      .bindingCount = 2};
    FrameParams params = {.audio = {.bass = 0.5f, .mid = 0.25f}};

    ScenePose pose = SceneNode_Pose(&node, &params);
    CHECK(near(pose.scale.x, 0.25f)); // the later binding won
    CHECK(near(pose.scale.y, 0.5f));
    CHECK(near(pose.scale.z, 0.5f));
    return CHECK_RESULT();
}

static void lift_by_beat(ScenePose *pose, const FrameParams *params) {
    pose->position.y = pose->scale.x + (params->audio.beat ? 1.0f : 0.0f);
}

// The callback runs last and sees what the bindings wrote, so it can build on
// them instead of fighting them.
static int should_run_the_callback_after_the_bindings(void) {
    SceneBinding binding = {SCENE_SOURCE_BASS, SCENE_TARGET_SCALE_XYZ, 2.0f,
                            0.0f};
    SceneNode node = {.name = "scripted",
                      .kind = SCENE_NODE_GROUP,
                      .rest = SCENE_POSE_REST,
                      .bindings = &binding,
                      .bindingCount = 1,
                      .Animate = lift_by_beat};
    FrameParams params = {.audio = {.bass = 0.5f, .beat = true}};

    ScenePose pose = SceneNode_Pose(&node, &params);
    CHECK(near(pose.scale.x, 1.0f));    // binding: 2.0 * 0.5
    CHECK(near(pose.position.y, 2.0f)); // callback saw it, plus the beat
    return CHECK_RESULT();
}

static int count_pixels(const Framebuffer *fb, Color color) {
    int found = 0;
    const Color *pixels = Framebuffer_Pixels(fb);
    for (int i = 0; i < Framebuffer_Width(fb) * Framebuffer_Height(fb); i++)
        found += pixels[i] == color;
    return found;
}

// A flat quad straight in front of the camera, so the maths stays checkable
// by hand: the surface covers a known fraction of the frame.
static Vector3f flat_quad(float u, float v, const FrameParams *params) {
    (void)params;
    return (Vector3f){u - 0.5f, v - 0.5f, 0.0f};
}

static Mat4 identity_view(void) { return Mat4_Identity(); }

static int should_draw_a_surface_node(void) {
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(fb != NULL);

    SceneNode node = {.name = "quad",
                      .kind = SCENE_NODE_SURFACE,
                      .rest = SCENE_POSE_REST,
                      .surface = flat_quad,
                      .surfaceColumns = 4,
                      .surfaceRows = 4,
                      .color = RED};
    FrameParams params = {0};

    Framebuffer_Clear(fb, BLACK);
    Scene_Render(fb, &node, identity_view(), &params);

    // Half the clip space across and down, so about a quarter of the frame.
    int painted = count_pixels(fb, RED);
    int expected = WIDTH * HEIGHT / 4;
    CHECK(painted > expected * 3 / 4);
    CHECK(painted < expected * 5 / 4);

    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// The whole point of the tree: a parent's transform reaches its children, so
// one binding can move a group.
static int should_pass_the_parent_transform_to_children(void) {
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    Framebuffer *scaled = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(fb != NULL && scaled != NULL);

    SceneNode child = {.name = "child",
                       .kind = SCENE_NODE_SURFACE,
                       .rest = SCENE_POSE_REST,
                       .surface = flat_quad,
                       .surfaceColumns = 4,
                       .surfaceRows = 4,
                       .color = RED};
    SceneNode parent = {.name = "group",
                        .kind = SCENE_NODE_GROUP,
                        .rest = SCENE_POSE_REST,
                        .children = &child,
                        .childCount = 1};
    FrameParams params = {0};

    Framebuffer_Clear(fb, BLACK);
    Scene_Render(fb, &parent, identity_view(), &params);

    parent.rest.scale = (Vector3f){0.5f, 0.5f, 0.5f};
    Framebuffer_Clear(scaled, BLACK);
    Scene_Render(scaled, &parent, identity_view(), &params);

    // Halving the parent quarters the child's area, give or take rounding.
    int whole = count_pixels(fb, RED);
    int quarter = count_pixels(scaled, RED);
    CHECK_AND_FAIL(whole > 0 && quarter > 0);
    CHECK(quarter < whole / 3);
    CHECK(quarter > whole / 6);

    Framebuffer_Destroy(scaled);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

static int should_draw_nothing_for_an_empty_group(void) {
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(fb != NULL);

    SceneNode empty = {
        .name = "nothing", .kind = SCENE_NODE_GROUP, .rest = SCENE_POSE_REST};
    FrameParams params = {0};

    Framebuffer_Clear(fb, BLACK);
    Scene_Render(fb, &empty, identity_view(), &params);
    CHECK(count_pixels(fb, BLACK) == WIDTH * HEIGHT);

    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// A surface that ignores time must render identically twice: no hidden state
// between frames.
static int should_be_repeatable(void) {
    Framebuffer *first = Framebuffer_Create(WIDTH, HEIGHT);
    Framebuffer *second = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(first != NULL && second != NULL);

    SceneNode node = {.name = "quad",
                      .kind = SCENE_NODE_SURFACE,
                      .rest = SCENE_POSE_REST,
                      .surface = flat_quad,
                      .surfaceColumns = 3,
                      .surfaceRows = 3,
                      .color = RED};
    FrameParams params = {0};

    Framebuffer_Clear(first, BLACK);
    Scene_Render(first, &node, identity_view(), &params);
    Framebuffer_Clear(second, BLACK);
    Scene_Render(second, &node, identity_view(), &params);

    const Color *a = Framebuffer_Pixels(first);
    const Color *b = Framebuffer_Pixels(second);
    for (int i = 0; i < WIDTH * HEIGHT; i++)
        CHECK_AND_FAIL(a[i] == b[i]);

    Framebuffer_Destroy(second);
    Framebuffer_Destroy(first);
    return CHECK_RESULT();
}

// A surface reading the audio must actually change when the audio does.
static Vector3f bass_quad(float u, float v, const FrameParams *params) {
    float size = 0.25f + params->audio.bass;
    return (Vector3f){(u - 0.5f) * size, (v - 0.5f) * size, 0.0f};
}

static int should_let_the_music_reshape_a_surface(void) {
    Framebuffer *quiet = Framebuffer_Create(WIDTH, HEIGHT);
    Framebuffer *loud = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(quiet != NULL && loud != NULL);

    SceneNode node = {.name = "breathing",
                      .kind = SCENE_NODE_SURFACE,
                      .rest = SCENE_POSE_REST,
                      .surface = bass_quad,
                      .surfaceColumns = 4,
                      .surfaceRows = 4,
                      .color = RED};
    FrameParams silent = {0};
    FrameParams thumping = {.audio = {.bass = 0.9f}};

    Framebuffer_Clear(quiet, BLACK);
    Scene_Render(quiet, &node, identity_view(), &silent);
    Framebuffer_Clear(loud, BLACK);
    Scene_Render(loud, &node, identity_view(), &thumping);

    CHECK(count_pixels(loud, RED) > count_pixels(quiet, RED) * 2);

    Framebuffer_Destroy(loud);
    Framebuffer_Destroy(quiet);
    return CHECK_RESULT();
}

// Missing content is a caller bug, like an off-screen corner reaching the
// rasteriser: fail loudly rather than draw nothing and look fine.
static int should_abort_on_a_malformed_node(void) {
    SceneNode noModel = {.name = "empty model",
                         .kind = SCENE_NODE_MODEL,
                         .rest = SCENE_POSE_REST};
    SceneNode noSurface = {.name = "empty surface",
                           .kind = SCENE_NODE_SURFACE,
                           .rest = SCENE_POSE_REST,
                           .surfaceColumns = 2,
                           .surfaceRows = 2};
    SceneNode noGrid = {.name = "no grid",
                        .kind = SCENE_NODE_SURFACE,
                        .rest = SCENE_POSE_REST,
                        .surface = flat_quad};
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(fb != NULL);
    FrameParams params = {0};

    CHECK_ABORTS(Scene_Render(fb, &noModel, identity_view(), &params));
    CHECK_ABORTS(Scene_Render(fb, &noSurface, identity_view(), &params));
    CHECK_ABORTS(Scene_Render(fb, &noGrid, identity_view(), &params));

    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

typedef struct {
    const char *name;
    SceneCameraTarget target;
    float gain;
    float offset;
    FrameParams params;
    float expectedDistance;
    float expectedTilt;
    float expectedFieldOfView;
} CameraCase;

// The camera is driven by the same kind of table, so bass can pull it back or
// a beat widen the lens.
static int should_bind_the_camera(const CameraCase *tc) {
    SceneCameraBinding binding = {tc->params.audio.beat ? SCENE_SOURCE_BEAT
                                                        : SCENE_SOURCE_BASS,
                                  tc->target, tc->gain, tc->offset};
    SceneCamera camera = {.distance = 6.0f,
                          .tilt = 0.0f,
                          .fieldOfView = 1.0f,
                          .bindings = &binding,
                          .bindingCount = 1};

    // Where a corner of the scene lands tells us what the camera did. The
    // probe is off-axis on purpose: the origin would not move under a tilt or
    // a change of field of view, so it could not tell those bindings apart
    // from no binding at all.
    static const Vector3f PROBE = {0.5f, 0.7f, 0.0f};
    Mat4 bound = SceneCamera_ViewProjection(&camera, 1.0f, &tc->params);
    camera.bindingCount = 0;
    Mat4 rest = SceneCamera_ViewProjection(&camera, 1.0f, &tc->params);

    CHECK(!near_point(Mat4_TransformPoint(bound, PROBE),
                      Mat4_TransformPoint(rest, PROBE)));
    return CHECK_RESULT();
}

int main(void) {
    static const BindingCase bindings[] = {
        {.name = "bass swells every axis",
         .source = SCENE_SOURCE_BASS,
         .target = SCENE_TARGET_SCALE_XYZ,
         .gain = 0.4f,
         .offset = 1.0f,
         .params = {.audio = {.bass = 0.5f}},
         .expected = {{0, 0, 0}, {0, 0, 0}, {1.2f, 1.2f, 1.2f}}},
        {.name = "mid turns y",
         .source = SCENE_SOURCE_MID,
         .target = SCENE_TARGET_ROTATION_Y,
         .gain = 2.0f,
         .offset = 0.0f,
         .params = {.audio = {.mid = 0.25f}},
         .expected = {{0, 0, 0}, {0, 0.5f, 0}, {1, 1, 1}}},
        {.name = "treble lifts z",
         .source = SCENE_SOURCE_TREBLE,
         .target = SCENE_TARGET_POSITION_Z,
         .gain = 3.0f,
         .offset = -1.0f,
         .params = {.audio = {.treble = 0.5f}},
         .expected = {{0, 0, 0.5f}, {0, 0, 0}, {1, 1, 1}}},
        {.name = "a beat reads as one",
         .source = SCENE_SOURCE_BEAT,
         .target = SCENE_TARGET_POSITION_Y,
         .gain = 0.3f,
         .offset = 0.0f,
         .params = {.audio = {.beat = true}},
         .expected = {{0, 0.3f, 0}, {0, 0, 0}, {1, 1, 1}}},
        {.name = "no beat reads as zero",
         .source = SCENE_SOURCE_BEAT,
         .target = SCENE_TARGET_POSITION_Y,
         .gain = 0.3f,
         .offset = 0.0f,
         .params = {.audio = {.beat = false}},
         .expected = {{0, 0, 0}, {0, 0, 0}, {1, 1, 1}}},
        {.name = "time keeps turning",
         .source = SCENE_SOURCE_SECONDS,
         .target = SCENE_TARGET_ROTATION_Y,
         .gain = 0.5f,
         .offset = 0.0f,
         .params = {.seconds = 4.0f},
         .expected = {{0, 0, 0}, {0, 2.0f, 0}, {1, 1, 1}}},
    };
    static const CameraCase cameras[] = {
        {.name = "bass pulls the camera back",
         .target = SCENE_CAMERA_DISTANCE,
         .gain = 4.0f,
         .offset = 6.0f,
         .params = {.audio = {.bass = 0.5f}}},
        {.name = "a beat widens the lens",
         .target = SCENE_CAMERA_FIELD_OF_VIEW,
         .gain = 0.3f,
         .offset = 1.0f,
         .params = {.audio = {.beat = true}}},
        {.name = "bass tilts the view",
         .target = SCENE_CAMERA_TILT,
         .gain = 0.5f,
         .offset = 0.2f,
         .params = {.audio = {.bass = 0.4f}}},
    };

    CHECK_RUN(should_keep_the_resting_pose_without_bindings);
    CHECK_RUN(should_compose_scale_rotation_and_translation);
    CHECK_EACH_CASE(bindings, should_apply_a_binding);
    CHECK_RUN(should_apply_bindings_in_order);
    CHECK_RUN(should_run_the_callback_after_the_bindings);
    CHECK_RUN(should_draw_a_surface_node);
    CHECK_RUN(should_pass_the_parent_transform_to_children);
    CHECK_RUN(should_draw_nothing_for_an_empty_group);
    CHECK_RUN(should_be_repeatable);
    CHECK_RUN(should_let_the_music_reshape_a_surface);
    CHECK_RUN(should_abort_on_a_malformed_node);
    CHECK_EACH_CASE(cameras, should_bind_the_camera);
    return CHECK_RESULT();
}
