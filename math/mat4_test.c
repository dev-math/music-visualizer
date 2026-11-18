#include "math/mat4.h"
#include "tests/check.h"
#include <math.h>

// Rotations and the perspective divide go through sinf/cosf and a division,
// so results are compared with a tolerance rather than for equality.
static const float TOLERANCE = 1e-5f;

// M_PI is not exposed under -std=c17 with only _POSIX_C_SOURCE defined, and
// the case tables below need a constant expression.
#define PI_F 3.14159265358979323846f
#define QUARTER_TURN (PI_F / 2.0f)

static int near_enough(float actual, float expected) {
    return fabsf(actual - expected) <= TOLERANCE;
}

static int same_point(Vector3f actual, Vector3f expected) {
    return near_enough(actual.x, expected.x) &&
           near_enough(actual.y, expected.y) &&
           near_enough(actual.z, expected.z);
}

static float length(Vector3f v) {
    return sqrtf(v.x * v.x + v.y * v.y + v.z * v.z);
}

typedef struct {
    const char *name;
    Vector3f point;
} pointTestCases;

static int should_leave_point_unchanged(const pointTestCases *testCase) {
    Vector3f result = Mat4_TransformPoint(Mat4_Identity(), testCase->point);
    CHECK(same_point(result, testCase->point));
    return CHECK_RESULT();
}

typedef struct {
    const char *name;
    Mat4 (*build)(float, float, float);
    float a, b, c;
    Vector3f point;
    Vector3f expected;
} affineTestCases;

static int should_map_point(const affineTestCases *testCase) {
    Mat4 transform = testCase->build(testCase->a, testCase->b, testCase->c);
    Vector3f result = Mat4_TransformPoint(transform, testCase->point);
    CHECK(same_point(result, testCase->expected));
    return CHECK_RESULT();
}

typedef struct {
    const char *name;
    Mat4 (*build)(float);
    float radians;
    Vector3f point;
    Vector3f expected;
} rotationTestCases;

// A quarter turn about one axis leaves that axis alone and swaps the other
// two, so the expected point can be written down without redoing the matrix.
static int should_rotate_point(const rotationTestCases *testCase) {
    Mat4 rotation = testCase->build(testCase->radians);
    Vector3f result = Mat4_TransformPoint(rotation, testCase->point);
    CHECK(same_point(result, testCase->expected));
    return CHECK_RESULT();
}

static int should_keep_distance_from_origin(const rotationTestCases *testCase) {
    Vector3f point = {0.3f, -1.7f, 2.5f};
    Mat4 rotation = testCase->build(testCase->radians);
    Vector3f result = Mat4_TransformPoint(rotation, point);
    CHECK(near_enough(length(result), length(point)));
    return CHECK_RESULT();
}

static int should_undo_rotation_with_opposite_angle(void) {
    Vector3f point = {1.0f, 2.0f, 3.0f};
    Mat4 there = Mat4_RotationY(0.7f);
    Mat4 back = Mat4_RotationY(-0.7f);
    Vector3f result = Mat4_TransformPoint(Mat4_Multiply(back, there), point);
    CHECK(same_point(result, point));
    return CHECK_RESULT();
}

static int should_apply_the_inner_transform_first(void) {
    Mat4 scale = Mat4_Scale(2, 2, 2);
    Mat4 translate = Mat4_Translation(10, 0, 0);
    Vector3f point = {1, 0, 0};

    // Scale first, then translate: (1,0,0) -> (2,0,0) -> (12,0,0).
    Vector3f scaledThenMoved =
        Mat4_TransformPoint(Mat4_Multiply(translate, scale), point);
    CHECK(same_point(scaledThenMoved, (Vector3f){12, 0, 0}));

    // Translate first, then scale: (1,0,0) -> (11,0,0) -> (22,0,0).
    Vector3f movedThenScaled =
        Mat4_TransformPoint(Mat4_Multiply(scale, translate), point);
    CHECK(same_point(movedThenScaled, (Vector3f){22, 0, 0}));
    return CHECK_RESULT();
}

static int should_leave_matrix_unchanged_when_multiplied_by_identity(void) {
    Mat4 rotation = Mat4_RotationZ(0.42f);
    Mat4 left = Mat4_Multiply(Mat4_Identity(), rotation);
    Mat4 right = Mat4_Multiply(rotation, Mat4_Identity());
    for (int row = 0; row < 4; row++) {
        for (int column = 0; column < 4; column++) {
            CHECK(near_enough(left.m[row][column], rotation.m[row][column]));
            CHECK(near_enough(right.m[row][column], rotation.m[row][column]));
        }
    }
    return CHECK_RESULT();
}

// The whole point of the perspective divide: the same object further from the
// camera has to land closer to the centre of the screen.
static int should_shrink_with_distance(void) {
    Mat4 projection = Mat4_Perspective(1.0f, 4.0f / 3.0f, 0.1f, 100.0f);
    Vector3f near = Mat4_TransformPoint(projection, (Vector3f){1, 1, -2});
    Vector3f far = Mat4_TransformPoint(projection, (Vector3f){1, 1, -20});
    CHECK(fabsf(far.x) < fabsf(near.x));
    CHECK(fabsf(far.y) < fabsf(near.y));
    return CHECK_RESULT();
}

// Depth has to grow with distance, or the z-buffer would keep the far face.
static int should_order_depth_by_distance(void) {
    Mat4 projection = Mat4_Perspective(1.0f, 1.0f, 1.0f, 50.0f);
    Vector3f near = Mat4_TransformPoint(projection, (Vector3f){0, 0, -2});
    Vector3f far = Mat4_TransformPoint(projection, (Vector3f){0, 0, -40});
    CHECK(near.z < far.z);
    return CHECK_RESULT();
}

static int should_keep_a_point_on_the_view_axis_centred(void) {
    Mat4 projection = Mat4_Perspective(1.2f, 16.0f / 9.0f, 0.5f, 500.0f);
    Vector3f result = Mat4_TransformPoint(projection, (Vector3f){0, 0, -7});
    CHECK(near_enough(result.x, 0));
    CHECK(near_enough(result.y, 0));
    return CHECK_RESULT();
}

typedef struct {
    const char *name;
    float fov, aspect, near, far;
} frustumTestCases;

static int should_abort_on_invalid_frustum(const frustumTestCases *testCase) {
    CHECK_ABORTS(Mat4_Perspective(testCase->fov, testCase->aspect,
                                  testCase->near, testCase->far));
    return CHECK_RESULT();
}

// A direction is not a point: it must not pick up the translation. A normal
// that did would point somewhere else entirely as soon as the model moved.
static int should_ignore_translation_for_a_direction(void) {
    Mat4 moved = Mat4_Translation(10.0f, -4.0f, 7.0f);
    Vector3f up = {0, 1, 0};

    Vector3f direction = Mat4_TransformDirection(moved, up);
    CHECK(same_point(direction, up));

    // The same matrix does move a point, so the difference is the w, not the
    // matrix being empty.
    Vector3f point = Mat4_TransformPoint(moved, up);
    CHECK(!same_point(point, up));
    return CHECK_RESULT();
}

// A rotation does turn a direction, and cannot stretch it.
static int should_rotate_a_direction_without_stretching_it(void) {
    Mat4 quarter = Mat4_RotationZ(QUARTER_TURN);
    Vector3f along_x = {1, 0, 0};

    Vector3f turned = Mat4_TransformDirection(quarter, along_x);
    CHECK(same_point(turned, (Vector3f){0, 1, 0}));
    CHECK(near_enough(length(turned), 1.0f));
    return CHECK_RESULT();
}

// Under a perspective matrix w is how far in front of the camera a point
// is, which is the one number the divided result cannot tell you.
static int should_report_the_w_a_point_lands_on(void) {
    Mat4 projection = Mat4_Perspective(1.0f, 1.33f, 0.1f, 100.0f);

    float w = 0.0f;
    Mat4_TransformPointHomogeneous(projection, (Vector3f){0, 0, -5}, &w);

    CHECK(fabsf(w - 5.0f) < 0.001f);
    return CHECK_RESULT();
}

// The case that matters: behind the camera, w goes negative. The divide
// would cancel that sign against the negated x and y and hand back a point
// that looks perfectly ordinary, which is how geometry behind the camera
// ends up drawn mirrored into the frame.
static int should_report_a_negative_w_behind_the_camera(void) {
    Mat4 projection = Mat4_Perspective(1.0f, 1.33f, 0.1f, 100.0f);
    Vector3f behind = {1, 1, 4};

    float w = 0.0f;
    Mat4_TransformPointHomogeneous(projection, behind, &w);
    CHECK(w < 0.0f);

    // And the divided result gives no sign of it.
    Vector3f divided = Mat4_TransformPoint(projection, behind);
    CHECK(fabsf(divided.x) < 10.0f && fabsf(divided.y) < 10.0f);
    return CHECK_RESULT();
}

static int should_divide_by_the_w_it_reports(void) {
    Mat4 projection = Mat4_Perspective(1.2f, 1.6f, 0.5f, 50.0f);
    Vector3f point = {2, -3, -7};

    float w = 0.0f;
    Vector3f raw = Mat4_TransformPointHomogeneous(projection, point, &w);
    Vector3f divided = Mat4_TransformPoint(projection, point);

    CHECK_AND_FAIL(w != 0.0f);
    CHECK(fabsf(raw.x / w - divided.x) < 0.0001f);
    CHECK(fabsf(raw.y / w - divided.y) < 0.0001f);
    CHECK(fabsf(raw.z / w - divided.z) < 0.0001f);
    return CHECK_RESULT();
}

int main(void) {
    static const pointTestCases identity_cases[] = {
        {"origin", {0, 0, 0}},
        {"unit x", {1, 0, 0}},
        {"negative coordinates", {-3.5f, -0.25f, -9}},
        {"mixed", {1.5f, -2.5f, 3.5f}},
    };
    CHECK_EACH_CASE(identity_cases, should_leave_point_unchanged);

    static const affineTestCases affine_cases[] = {
        {"uniform scale", Mat4_Scale, 2, 2, 2, {1, 2, 3}, {2, 4, 6}},
        {"scale per axis", Mat4_Scale, 2, 3, 4, {1, 1, 1}, {2, 3, 4}},
        {"scale leaves the origin", Mat4_Scale, 7, 7, 7, {0, 0, 0}, {0, 0, 0}},
        {"half scale", Mat4_Scale, 0.5f, 0.5f, 0.5f, {4, 8, 2}, {2, 4, 1}},
        {"translate", Mat4_Translation, 1, 2, 3, {0, 0, 0}, {1, 2, 3}},
        {"translate from a point",
         Mat4_Translation,
         -1,
         5,
         0,
         {2, 2, 2},
         {1, 7, 2}},
    };
    CHECK_EACH_CASE(affine_cases, should_map_point);

    static const rotationTestCases rotation_cases[] = {
        {"x axis: y -> z", Mat4_RotationX, QUARTER_TURN, {0, 1, 0}, {0, 0, 1}},
        {"x axis: keeps x", Mat4_RotationX, QUARTER_TURN, {1, 0, 0}, {1, 0, 0}},
        {"y axis: z -> x", Mat4_RotationY, QUARTER_TURN, {0, 0, 1}, {1, 0, 0}},
        {"y axis: keeps y", Mat4_RotationY, QUARTER_TURN, {0, 1, 0}, {0, 1, 0}},
        {"z axis: x -> y", Mat4_RotationZ, QUARTER_TURN, {1, 0, 0}, {0, 1, 0}},
        {"z axis: keeps z", Mat4_RotationZ, QUARTER_TURN, {0, 0, 1}, {0, 0, 1}},
        {"z axis: half turn", Mat4_RotationZ, PI_F, {1, 0, 0}, {-1, 0, 0}},
        {"full turn is a no-op",
         Mat4_RotationX,
         2.0f * PI_F,
         {1, 2, 3},
         {1, 2, 3}},
    };
    CHECK_EACH_CASE(rotation_cases, should_rotate_point);
    CHECK_EACH_CASE(rotation_cases, should_keep_distance_from_origin);

    CHECK_RUN(should_undo_rotation_with_opposite_angle);
    CHECK_RUN(should_apply_the_inner_transform_first);
    CHECK_RUN(should_leave_matrix_unchanged_when_multiplied_by_identity);
    CHECK_RUN(should_shrink_with_distance);
    CHECK_RUN(should_order_depth_by_distance);
    CHECK_RUN(should_keep_a_point_on_the_view_axis_centred);

    CHECK_RUN(should_ignore_translation_for_a_direction);
    CHECK_RUN(should_rotate_a_direction_without_stretching_it);
    CHECK_RUN(should_report_the_w_a_point_lands_on);
    CHECK_RUN(should_report_a_negative_w_behind_the_camera);
    CHECK_RUN(should_divide_by_the_w_it_reports);

    static const frustumTestCases invalid_frustums[] = {
        {"zero field of view", 0, 1.33f, 0.1f, 100},
        {"negative field of view", -1, 1.33f, 0.1f, 100},
        {"zero aspect", 1, 0, 0.1f, 100},
        {"zero near plane", 1, 1.33f, 0, 100},
        {"negative near plane", 1, 1.33f, -0.1f, 100},
        {"far behind near", 1, 1.33f, 10, 1},
        {"far equal to near", 1, 1.33f, 5, 5},
    };
    CHECK_EACH_CASE(invalid_frustums, should_abort_on_invalid_frustum);

    return CHECK_RESULT();
}
