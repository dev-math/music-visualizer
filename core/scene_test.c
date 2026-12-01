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
    // Counted as "not black", because alternate facets are drawn dimmer.
    int painted = WIDTH * HEIGHT - count_pixels(fb, BLACK);
    int expected = WIDTH * HEIGHT / 4;
    CHECK(painted > expected * 3 / 4);
    CHECK(painted < expected * 5 / 4);

    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// Geometry bigger than the viewport used to disappear entirely: every
// triangle had a corner off screen and the whole lot was dropped, so the
// bass swelling a model past the edge deleted it exactly when the music was
// loudest. Now the part that leaves is cut off and the rest is drawn, which
// for a quad four times the clip space means every pixel is covered.
//
// One cell, not a grid: with several cells the middle ones sit inside the
// viewport on their own and would be drawn either way, so the test would
// pass without the fix. A single cell has all four corners outside, which
// is exactly the case that used to be thrown away.
static int should_draw_geometry_bigger_than_the_viewport(void) {
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(fb != NULL);

    SceneNode node = {.name = "oversized quad",
                      .kind = SCENE_NODE_SURFACE,
                      .rest = {{0, 0, 0}, {0, 0, 0}, {4.0f, 4.0f, 1.0f}},
                      .surface = flat_quad,
                      .surfaceColumns = 1,
                      .surfaceRows = 1,
                      .color = RED};
    FrameParams params = {0};

    Framebuffer_Clear(fb, BLACK);
    Scene_Render(fb, &node, identity_view(), &params);

    CHECK(count_pixels(fb, BLACK) == 0);

    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// The one case clipping cannot rescue. Behind the camera the perspective
// divide negates x and y along with w, so the corner comes back looking
// like an ordinary point in front -- and the quad would be drawn mirrored
// into the frame. It has to be rejected on w, before the divide.
static int should_drop_geometry_behind_the_camera(void) {
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(fb != NULL);

    SceneNode node = {.name = "quad",
                      .kind = SCENE_NODE_SURFACE,
                      .rest = SCENE_POSE_REST,
                      .surface = flat_quad,
                      .surfaceColumns = 2,
                      .surfaceRows = 2,
                      .color = RED};
    FrameParams params = {0};

    // The camera looks down -z, so +z is behind it.
    Mat4 projection = Mat4_Perspective(1.0f, 1.0f, 0.1f, 100.0f);
    Mat4 behindTheCamera = Mat4_Translation(0.0f, 0.0f, 5.0f);

    Framebuffer_Clear(fb, BLACK);
    Scene_Render(fb, &node, Mat4_Multiply(projection, behindTheCamera),
                 &params);

    CHECK(count_pixels(fb, BLACK) == WIDTH * HEIGHT);

    // In front of it, the same quad is drawn: the rejection is about being
    // behind the camera, not about the projection failing in general.
    Mat4 inFront = Mat4_Translation(0.0f, 0.0f, -5.0f);
    Scene_Render(fb, &node, Mat4_Multiply(projection, inFront), &params);
    CHECK(count_pixels(fb, BLACK) < WIDTH * HEIGHT);

    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// The light stays where it is when the model turns. This is the property
// that tells the two possible designs apart, and it has to be checked on the
// brightness itself: lighting in the model's OWN space would be simpler and
// need no world matrix, but the light would turn with the model and a
// spinning object would never change tone. Comparing two rendered frames
// cannot catch that -- turning a model moves its vertices on screen, so the
// pixels differ either way. (Checked: the pixel comparison passed with
// object-space lighting deliberately wired in.)
static int should_keep_the_light_still_when_the_model_turns(void) {
    Vector3f normal = {0.0f, 0.0f, 1.0f};

    float facingTheViewer = Scene_ShadeFor(normal, Mat4_Identity());
    float turnedAway = Scene_ShadeFor(normal, Mat4_RotationY(QUARTER_TURN));
    float turnedBack = Scene_ShadeFor(normal, Mat4_RotationY(-QUARTER_TURN));

    // The same surface, three orientations, three different brightnesses.
    CHECK(fabsf(facingTheViewer - turnedAway) > 0.05f);
    CHECK(fabsf(facingTheViewer - turnedBack) > 0.05f);
    CHECK(fabsf(turnedAway - turnedBack) > 0.05f);

    // Never black and never over full: a facet facing away is dim, which
    // reads as shadow, where black reads as a hole in the model.
    Vector3f away = {0.0f, 0.0f, -1.0f};
    float darkest = Scene_ShadeFor(away, Mat4_Identity());
    CHECK(darkest > 0.0f);
    CHECK(facingTheViewer <= 1.0f);

    // And moving the model must not relight it: only its orientation counts.
    float moved = Scene_ShadeFor(normal, Mat4_Translation(5.0f, -3.0f, 2.0f));
    CHECK(fabsf(moved - facingTheViewer) < 1e-5f);
    return CHECK_RESULT();
}

// That the RENDERER hands the lighting the model's place in the world, and
// not the identity. The test above checks the lighting itself; this one
// checks the wiring, and needs a different trick to see it.
//
// A quarter turn is a symmetry of an octahedron: every facet lands exactly
// where another one was. Lit in world space, the facet that arrives at a
// given spot faces the way the one that left it did, so the frame comes out
// pixel for pixel identical. Lit in the model's own space, each facet
// carries its old brightness to its new place and the tones come out
// shuffled. Identical frames are therefore the proof -- the opposite of what
// a test like this usually asserts.
static int should_light_a_mesh_by_where_it_sits_in_the_world(void) {
    Model model;
    CHECK_AND_FAIL(Model_ParseWavefrontObj("tests/octahedron.obj", &model));

    SceneNode facing = {.name = "mesh",
                        .kind = SCENE_NODE_MODEL,
                        .rest = SCENE_POSE_REST,
                        .color = RED,
                        .model = &model};
    SceneNode turned = facing;
    turned.rest.rotation.y = QUARTER_TURN;

    Framebuffer *first = Framebuffer_Create(WIDTH, HEIGHT);
    Framebuffer *second = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(first != NULL && second != NULL);
    FrameParams params = {0};

    Framebuffer_Clear(first, BLACK);
    Framebuffer_Clear(second, BLACK);
    Scene_Render(first, &facing, identity_view(), &params);
    Scene_Render(second, &turned, identity_view(), &params);
    CHECK_AND_FAIL(count_pixels(first, BLACK) < WIDTH * HEIGHT);

    const Color *a = Framebuffer_Pixels(first);
    const Color *b = Framebuffer_Pixels(second);
    for (int i = 0; i < WIDTH * HEIGHT; i++)
        CHECK_AND_FAIL(a[i] == b[i]);

    Framebuffer_Destroy(second);
    Framebuffer_Destroy(first);
    Model_Destroy(&model);
    return CHECK_RESULT();
}

// Turning a lit mesh changes the picture. Weaker than the test above -- it
// would pass however the lighting is worked out -- but it is the one that
// proves the lighting reaches the framebuffer at all.
static int should_relight_a_mesh_as_it_turns(void) {
    Model model;
    CHECK_AND_FAIL(Model_ParseWavefrontObj("tests/octahedron.obj", &model));

    SceneNode facing = {.name = "mesh",
                        .kind = SCENE_NODE_MODEL,
                        .rest = SCENE_POSE_REST,
                        .color = RED,
                        .model = &model};
    // NOT a quarter turn: that is a symmetry of an octahedron, so its facets
    // simply swap places and carry their lighting with them, giving a
    // pixel-identical frame however the normals are worked out. The angle
    // has to be one the shape does not map onto itself under.
    SceneNode turned = facing;
    turned.rest.rotation.y = 0.4f;

    Framebuffer *first = Framebuffer_Create(WIDTH, HEIGHT);
    Framebuffer *second = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(first != NULL && second != NULL);
    FrameParams params = {0};

    Framebuffer_Clear(first, BLACK);
    Framebuffer_Clear(second, BLACK);
    Scene_Render(first, &facing, identity_view(), &params);
    Scene_Render(second, &turned, identity_view(), &params);

    // Both drew something, or the comparison below proves nothing.
    CHECK_AND_FAIL(count_pixels(first, BLACK) < WIDTH * HEIGHT);
    CHECK_AND_FAIL(count_pixels(second, BLACK) < WIDTH * HEIGHT);

    bool differs = false;
    const Color *a = Framebuffer_Pixels(first);
    const Color *b = Framebuffer_Pixels(second);
    for (int i = 0; i < WIDTH * HEIGHT && !differs; i++)
        differs = a[i] != b[i];
    CHECK(differs);

    Framebuffer_Destroy(second);
    Framebuffer_Destroy(first);
    Model_Destroy(&model);
    return CHECK_RESULT();
}

// And the shading has to be a gradient, not one tone for the whole mesh:
// several distinct brightnesses of the node's colour, all of them that
// colour rather than some other hue.
static int should_shade_a_mesh_in_more_than_one_tone(void) {
    Model model;
    CHECK_AND_FAIL(Model_ParseWavefrontObj("tests/octahedron.obj", &model));

    SceneNode node = {.name = "mesh",
                      .kind = SCENE_NODE_MODEL,
                      .rest = SCENE_POSE_REST,
                      .color = RED,
                      .model = &model};
    FrameParams params = {0};

    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(fb != NULL);
    Framebuffer_Clear(fb, BLACK);
    Scene_Render(fb, &node, identity_view(), &params);

    int tones = 0;
    bool seen[256] = {false};
    const Color *pixels = Framebuffer_Pixels(fb);
    for (int i = 0; i < WIDTH * HEIGHT; i++) {
        if (pixels[i] == BLACK)
            continue;
        // The node's colour is pure red, so dimming it must not introduce
        // green or blue: green and blue stay at zero whatever the shade.
        CHECK_AND_FAIL((pixels[i] & 0x0000FFFFu) == 0);
        unsigned red = (pixels[i] >> 16) & 0xFFu;
        if (!seen[red]) {
            seen[red] = true;
            tones++;
        }
    }
    CHECK(tones >= 3);

    Framebuffer_Destroy(fb);
    Model_Destroy(&model);
    return CHECK_RESULT();
}

// A surface of one flat colour has no shape to it; every other cell is
// dimmed so the facets are visible. Both shades must be there, and both must
// be the node's colour rather than some other hue.
static int should_shade_alternate_facets(void) {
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

    int full = count_pixels(fb, RED);
    int dimmed = 0;
    const Color *pixels = Framebuffer_Pixels(fb);
    for (int i = 0; i < WIDTH * HEIGHT; i++) {
        Color colour = pixels[i];
        // Still pure red, just less of it: dimming must not tint.
        dimmed += colour != BLACK && colour != RED &&
                  (colour & 0x00FFFF) == 0 && (colour >> 16) < 0xFF;
    }

    CHECK(full > 0);
    CHECK(dimmed > 0);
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

// A waveform stretched across the middle of clip space: t runs the full
// width and the value is ignored, so the strip lands on one known row.
static Vector3f flat_ribbon(float t, float value, const FrameParams *params) {
    (void)value;
    (void)params;
    return (Vector3f){t * 2.0f - 1.0f, 0.0f, 0.0f};
}

// The same, but the value decides the height: this is what makes it a
// picture of the sound.
static Vector3f sounding_ribbon(float t, float value,
                                const FrameParams *params) {
    (void)params;
    return (Vector3f){t * 2.0f - 1.0f, value, 0.0f};
}

// Twice as wide as clip space, so most of it is off the frame.
static Vector3f overhanging_ribbon(float t, float value,
                                   const FrameParams *params) {
    (void)value;
    (void)params;
    return (Vector3f){t * 4.0f - 2.0f, 0.0f, 0.0f};
}

static SceneNode waveform_node(WaveFunction wave, int points) {
    return (SceneNode){.name = "wave",
                       .kind = SCENE_NODE_WAVEFORM,
                       .rest = SCENE_POSE_REST,
                       .wave = wave,
                       .wavePoints = points,
                       .color = RED};
}

static int should_draw_a_waveform_across_the_frame(void) {
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(fb != NULL);

    float samples[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    FrameParams params = {.samples = samples, .sampleCount = 4};
    SceneNode node = waveform_node(flat_ribbon, 2);

    Framebuffer_Clear(fb, BLACK);
    Scene_Render(fb, &node, identity_view(), &params);

    // One unbroken row, and nothing anywhere else. The row is where the
    // projection puts y = 0, which is (HEIGHT - 1) / 2 rounded down.
    int row = (int)((HEIGHT - 1) / 2.0f);
    int onRow = 0;
    for (int x = 0; x < WIDTH; x++)
        onRow += Framebuffer_Pixels(fb)[row * WIDTH + x] == RED;

    CHECK(onRow == WIDTH);
    CHECK(count_pixels(fb, RED) == WIDTH);

    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// With no track there is no window of samples: the node draws nothing
// instead of reading from a null pointer.
static int should_draw_nothing_without_music(void) {
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(fb != NULL);

    FrameParams params = {0};
    SceneNode node = waveform_node(flat_ribbon, 8);

    Framebuffer_Clear(fb, BLACK);
    Scene_Render(fb, &node, identity_view(), &params);
    CHECK(count_pixels(fb, RED) == 0);

    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// Samples and spectrum are different numbers, and a node asking for one must
// not get the other: here they would land on different rows.
static int should_walk_the_source_it_was_asked_for(void) {
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(fb != NULL);

    float samples[4] = {-0.5f, -0.5f, -0.5f, -0.5f};
    float spectrum[4] = {0.5f, 0.5f, 0.5f, 0.5f};
    FrameParams params = {.samples = samples,
                          .sampleCount = 4,
                          .spectrum = spectrum,
                          .spectrumCount = 4};

    int rowOfHalfUp = (int)((1.0f - 0.5f) * (HEIGHT - 1) / 2.0f);
    int rowOfHalfDown = (int)((1.0f + 0.5f) * (HEIGHT - 1) / 2.0f);

    SceneNode node = waveform_node(sounding_ribbon, 2);
    node.waveSource = SCENE_WAVE_SPECTRUM;
    Framebuffer_Clear(fb, BLACK);
    Scene_Render(fb, &node, identity_view(), &params);
    CHECK(Framebuffer_Pixels(fb)[rowOfHalfUp * WIDTH + WIDTH / 2] == RED);

    node.waveSource = SCENE_WAVE_SAMPLES;
    Framebuffer_Clear(fb, BLACK);
    Scene_Render(fb, &node, identity_view(), &params);
    CHECK(Framebuffer_Pixels(fb)[rowOfHalfDown * WIDTH + WIDTH / 2] == RED);

    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// Dots instead of a line: one pixel per point, not a joined strip.
static int should_draw_dots_when_asked(void) {
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(fb != NULL);

    float samples[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    FrameParams params = {.samples = samples, .sampleCount = 4};
    SceneNode node = waveform_node(flat_ribbon, 4);
    node.dotSize = 1;

    Framebuffer_Clear(fb, BLACK);
    Scene_Render(fb, &node, identity_view(), &params);
    CHECK(count_pixels(fb, RED) == 4);

    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// Drawn additively, a waveform crossing itself gets brighter rather than one
// pass simply replacing the other.
static int should_add_light_along_a_waveform(void) {
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(fb != NULL);

    float samples[2] = {0.0f, 0.0f};
    FrameParams params = {.samples = samples, .sampleCount = 2};
    SceneNode node = waveform_node(flat_ribbon, 2);
    node.color = 0x404040;
    node.blend = DRAW_ADD;

    Framebuffer_Clear(fb, BLACK);
    Scene_Render(fb, &node, identity_view(), &params);
    Scene_Render(fb, &node, identity_view(), &params);
    CHECK(count_pixels(fb, 0x808080) == WIDTH);

    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// A waveform wider than the frame is normal -- Milkdrop's waves run off the
// edge -- so it is clipped, not dropped the way a triangle would be.
static int should_let_a_waveform_leave_the_frame(void) {
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(fb != NULL);

    float samples[2] = {0.0f, 0.0f};
    FrameParams params = {.samples = samples, .sampleCount = 2};
    SceneNode node = waveform_node(overhanging_ribbon, 2);

    Framebuffer_Clear(fb, BLACK);
    Scene_Render(fb, &node, identity_view(), &params);
    CHECK(count_pixels(fb, RED) == WIDTH);

    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

static int should_hand_the_scene_the_music_it_measured(void) {
    float window[FEATURES_WINDOW];
    for (int i = 0; i < FEATURES_WINDOW; i++)
        window[i] = 0.1f;

    FeatureTracker tracker;
    FeatureTracker_Init(&tracker);
    FeatureTracker_Update(&tracker, window, FEATURES_WINDOW, 44100);

    FrameParams params = {0};
    FrameParams_SetMusic(&params, &tracker);

    // The tracker's own copy, not the caller's buffer: the scene draws these
    // a stage later, and in mpd follow mode the track that supplied them may
    // have been freed by then.
    int samples = 0;
    CHECK(params.samples == FeatureTracker_Window(&tracker, &samples));
    CHECK(params.samples != window);
    CHECK(params.sampleCount == FEATURES_WINDOW);
    CHECK_AND_FAIL(params.samples != NULL);
    CHECK(params.samples[0] == window[0]);
    CHECK(params.spectrumCount == FEATURES_WINDOW / 2);

    int bins = 0;
    CHECK(params.spectrum == FeatureTracker_Spectrum(&tracker, &bins));
    return CHECK_RESULT();
}

// The cover's colours are COPIED in, not borrowed: the track that supplied
// them is freed the moment mpd moves on, and the frame is coloured with them
// a stage later.
static int should_hand_the_scene_the_covers_colours(void) {
    ImagePalette cover = {.colours = {0xFF0000, 0x0000FF}, .count = 2};

    FrameParams params = {0};
    FrameParams_SetPalette(&params, &cover);
    CHECK(params.palette.count == 2);
    CHECK(params.palette.colours[0] == 0xFF0000);
    CHECK(params.palette.colours[1] == 0x0000FF);

    cover.colours[0] = 0x00FF00;
    CHECK(params.palette.colours[0] == 0xFF0000);
    return CHECK_RESULT();
}

// A count the palette cannot hold is a caller that built one wrongly, and it
// fails here rather than being read as colours by an effect.
static int should_refuse_a_palette_that_cannot_be(void) {
    FrameParams params = {0};
    ImagePalette tooMany = {.count = IMAGE_PALETTE_SIZE + 1};
    ImagePalette negative = {.count = -1};

    CHECK_ABORTS(FrameParams_SetPalette(&params, &tooMany));
    CHECK_ABORTS(FrameParams_SetPalette(&params, &negative));
    CHECK_ABORTS(FrameParams_SetPalette(&params, NULL));
    CHECK_ABORTS(FrameParams_SetPalette(NULL, &tooMany));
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
    CHECK_RUN(should_draw_geometry_bigger_than_the_viewport);
    CHECK_RUN(should_drop_geometry_behind_the_camera);
    CHECK_RUN(should_keep_the_light_still_when_the_model_turns);
    CHECK_RUN(should_light_a_mesh_by_where_it_sits_in_the_world);
    CHECK_RUN(should_relight_a_mesh_as_it_turns);
    CHECK_RUN(should_shade_a_mesh_in_more_than_one_tone);
    CHECK_RUN(should_shade_alternate_facets);
    CHECK_RUN(should_hand_the_scene_the_music_it_measured);
    CHECK_RUN(should_hand_the_scene_the_covers_colours);
    CHECK_RUN(should_refuse_a_palette_that_cannot_be);
    CHECK_RUN(should_draw_a_waveform_across_the_frame);
    CHECK_RUN(should_draw_nothing_without_music);
    CHECK_RUN(should_walk_the_source_it_was_asked_for);
    CHECK_RUN(should_draw_dots_when_asked);
    CHECK_RUN(should_add_light_along_a_waveform);
    CHECK_RUN(should_let_a_waveform_leave_the_frame);

    return CHECK_RESULT();
}
