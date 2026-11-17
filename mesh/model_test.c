#include "mesh/model.h"
#include "tests/check.h"
#include <math.h>
#include <stdlib.h>

static const float TOLERANCE = 1e-5f;

typedef struct {
    const char *name;
    int count;
    Vector3f points[8];
} fitTestCases;

// Builds a mesh out of the case's points. Faces are irrelevant here: fitting
// only moves vertices, so one dummy triangle keeps the model well formed.
static bool build_model(const fitTestCases *testCase, Model *outModel) {
    Vector3f *vertices = malloc(sizeof(Vector3f) * testCase->count);
    Face *faces = malloc(sizeof(Face));
    if (vertices == NULL || faces == NULL) {
        free(vertices);
        free(faces);
        return false;
    }
    for (int index = 0; index < testCase->count; index++)
        vertices[index] = testCase->points[index];
    faces[0] = (Face){.edges = {{0}, {0}, {0}}};
    *outModel = (Model){vertices, testCase->count, faces, 1};
    return true;
}

static void bounds(const Model *model, Vector3f *outLowest,
                   Vector3f *outHighest) {
    *outLowest = model->vertices[0];
    *outHighest = model->vertices[0];
    for (int index = 1; index < model->verticesSize; index++) {
        Vector3f v = model->vertices[index];
        outLowest->x = fminf(outLowest->x, v.x);
        outLowest->y = fminf(outLowest->y, v.y);
        outLowest->z = fminf(outLowest->z, v.z);
        outHighest->x = fmaxf(outHighest->x, v.x);
        outHighest->y = fmaxf(outHighest->y, v.y);
        outHighest->z = fmaxf(outHighest->z, v.z);
    }
}

static int should_fit_inside_the_unit_box(const fitTestCases *testCase) {
    Model model;
    CHECK_AND_FAIL(build_model(testCase, &model));
    Model_FitToUnitBox(&model);

    for (int index = 0; index < model.verticesSize; index++) {
        Vector3f v = model.vertices[index];
        CHECK(fabsf(v.x) <= 1 + TOLERANCE);
        CHECK(fabsf(v.y) <= 1 + TOLERANCE);
        CHECK(fabsf(v.z) <= 1 + TOLERANCE);
    }

    Model_Destroy(&model);
    return CHECK_RESULT();
}

static int should_centre_on_the_origin(const fitTestCases *testCase) {
    Model model;
    CHECK_AND_FAIL(build_model(testCase, &model));
    Model_FitToUnitBox(&model);

    Vector3f lowest, highest;
    bounds(&model, &lowest, &highest);
    CHECK(fabsf(lowest.x + highest.x) <= TOLERANCE);
    CHECK(fabsf(lowest.y + highest.y) <= TOLERANCE);
    CHECK(fabsf(lowest.z + highest.z) <= TOLERANCE);

    Model_Destroy(&model);
    return CHECK_RESULT();
}

static int should_span_two_on_the_longest_axis(const fitTestCases *testCase) {
    Model model;
    CHECK_AND_FAIL(build_model(testCase, &model));
    Model_FitToUnitBox(&model);

    Vector3f lowest, highest;
    bounds(&model, &lowest, &highest);
    float longest = fmaxf(highest.x - lowest.x,
                          fmaxf(highest.y - lowest.y, highest.z - lowest.z));
    CHECK(fabsf(longest - 2.0f) <= TOLERANCE);

    Model_Destroy(&model);
    return CHECK_RESULT();
}

// Uniform scaling: the shape must not be stretched to fill the box.
static int should_keep_the_proportions(void) {
    static const fitTestCases boxCase = {
        "4 x 2 x 1 box", 2, {{0, 0, 0}, {4, 2, 1}}};
    Model model;
    CHECK_AND_FAIL(build_model(&boxCase, &model));
    Model_FitToUnitBox(&model);

    Vector3f lowest, highest;
    bounds(&model, &lowest, &highest);
    CHECK(fabsf((highest.x - lowest.x) - 2.0f) <= TOLERANCE);
    CHECK(fabsf((highest.y - lowest.y) - 1.0f) <= TOLERANCE);
    CHECK(fabsf((highest.z - lowest.z) - 0.5f) <= TOLERANCE);

    Model_Destroy(&model);
    return CHECK_RESULT();
}

static int should_leave_a_model_with_no_extent_alone(void) {
    static const fitTestCases pointCase = {
        "every vertex in one spot", 3, {{7, 7, 7}, {7, 7, 7}, {7, 7, 7}}};
    Model model;
    CHECK_AND_FAIL(build_model(&pointCase, &model));
    Model_FitToUnitBox(&model);

    for (int index = 0; index < model.verticesSize; index++) {
        CHECK(model.vertices[index].x == 7);
        CHECK(model.vertices[index].y == 7);
        CHECK(model.vertices[index].z == 7);
    }

    Model_Destroy(&model);
    return CHECK_RESULT();
}

static int should_read_the_octahedron_from_disk(void) {
    Model model;
    CHECK_AND_FAIL(Model_ParseWavefrontObj("tests/octahedron.obj", &model));
    CHECK(model.verticesSize == 6);
    CHECK(model.facesSize == 8);

    Model_FitToUnitBox(&model);
    for (int index = 0; index < model.verticesSize; index++) {
        CHECK(fabsf(model.vertices[index].x) <= 1 + TOLERANCE);
        CHECK(fabsf(model.vertices[index].y) <= 1 + TOLERANCE);
        CHECK(fabsf(model.vertices[index].z) <= 1 + TOLERANCE);
    }

    Model_Destroy(&model);
    return CHECK_RESULT();
}

static int should_reject_a_missing_file(void) {
    Model model;
    CHECK(!Model_ParseWavefrontObj("tests/does_not_exist.obj", &model));
    CHECK(model.vertices == NULL);
    CHECK(model.faces == NULL);
    CHECK(model.verticesSize == 0);
    CHECK(model.facesSize == 0);
    return CHECK_RESULT();
}

int main(void) {
    static const fitTestCases fit_cases[] = {
        {"already inside the box", 2, {{-1, -1, -1}, {1, 1, 1}}},
        {"huge model", 2, {{-500, -200, -100}, {500, 200, 100}}},
        {"tiny model",
         2,
         {{-0.001f, -0.002f, -0.001f}, {0.001f, 0.002f, 0.001f}}},
        {"far from the origin", 2, {{100, 200, 300}, {104, 202, 301}}},
        {"flat in z", 3, {{0, 0, 5}, {4, 0, 5}, {0, 3, 5}}},
    };
    CHECK_EACH_CASE(fit_cases, should_fit_inside_the_unit_box);
    CHECK_EACH_CASE(fit_cases, should_centre_on_the_origin);
    CHECK_EACH_CASE(fit_cases, should_span_two_on_the_longest_axis);

    CHECK_RUN(should_keep_the_proportions);
    CHECK_RUN(should_leave_a_model_with_no_extent_alone);
    CHECK_RUN(should_read_the_octahedron_from_disk);
    CHECK_RUN(should_reject_a_missing_file);

    return CHECK_RESULT();
}
