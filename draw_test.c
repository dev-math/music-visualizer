#include "draw.h"
#include "framebuffer.h"
#include "ppm.h"
#include "tests/check.h"
#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

enum { TEST_WIDTH = 16, TEST_HEIGHT = 12 };

static const Color RED = 0xFF0000;

static Color pixel_at(const Framebuffer *fb, int x, int y) {
    return fb->pixels[y * fb->width + x];
}

static int count_pixels_with_color(const Framebuffer *fb, Color color) {
    int count = 0;
    for (int index = 0; index < fb->width * fb->height; index++) {
        if (fb->pixels[index] == color)
            count++;
    }
    return count;
}

// With CHECK_IMAGES_DIR set (make test IMAGES=1), writes fb scaled up as
// <dir>/[FAIL-]<test>-<case>.ppm so the drawn line can be looked at.
enum { DUMP_SCALE = 20 };

static void dump_image(const Framebuffer *fb) {
    const char *dir = getenv("CHECK_IMAGES_DIR");
    if (dir == NULL)
        return;

    char case_name[64] = "";
    const char *name = check_case_name != NULL ? check_case_name : "";
    size_t length = 0;
    for (; name[length] != '\0' && length < sizeof case_name - 1; length++)
        case_name[length] =
            isalnum((unsigned char)name[length]) ? name[length] : '-';
    case_name[length] = '\0';

    char path[256];
    snprintf(path, sizeof path, "%s/%s%s-%s.ppm", dir,
             CHECK_CASE_FAILED() ? "FAIL-" : "", check_test_name, case_name);

    Framebuffer *scaled =
        framebuffer_create(fb->width * DUMP_SCALE, fb->height * DUMP_SCALE);
    if (scaled == NULL)
        return;
    for (int y = 0; y < scaled->height; y++)
        for (int x = 0; x < scaled->width; x++)
            framebuffer_put_pixel(
                scaled, x, y,
                fb->pixels[(y / DUMP_SCALE) * fb->width + x / DUMP_SCALE]);

    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        perror(path);
    } else {
        int write_failed = ppm_write(scaled, file) != 0;
        if (fclose(file) != 0 || write_failed)
            perror(path);
    }
    framebuffer_destroy(scaled);
}

static int max_int(int a, int b) { return a > b ? a : b; }
static int min_int(int a, int b) { return a < b ? a : b; }

// Lines with only one right answer: exactly these pixels, nothing else.
typedef struct {
    const char *name;
    Point from;
    Point to;
    int expected_count;
    Point expected[TEST_WIDTH];
} exactLineTestCases;

static int should_draw_exact_pixels(const exactLineTestCases *tc) {
    Framebuffer *fb = framebuffer_create(TEST_WIDTH, TEST_HEIGHT);
    CHECK_AND_FAIL(fb != NULL);
    draw_line(fb, tc->from, tc->to, RED);

    for (int i = 0; i < tc->expected_count; i++) {
        CHECK(pixel_at(fb, tc->expected[i].x, tc->expected[i].y) == RED);
    }
    CHECK(count_pixels_with_color(fb, RED) == tc->expected_count);
    CHECK(count_pixels_with_color(fb, BLACK) ==
          TEST_WIDTH * TEST_HEIGHT - tc->expected_count);

    dump_image(fb);
    framebuffer_destroy(fb);
    return CHECK_RESULT();
}

// Lines where several pixel choices are acceptable: check the properties any
// correct thin line has instead of exact pixels.
typedef struct {
    const char *name;
    Point from;
    Point to;
} lineShapeTestCases;

// Its CHECK_AND_FAILs return from here only, so the caller still frees fb.
static int check_line_shape_properties(const Framebuffer *fb,
                                       const lineShapeTestCases *tc) {
    int dx = abs(tc->to.x - tc->from.x);
    int dy = abs(tc->to.y - tc->from.y);
    int min_x = min_int(tc->from.x, tc->to.x);
    int max_x = max_int(tc->from.x, tc->to.x);
    int min_y = min_int(tc->from.y, tc->to.y);
    int max_y = max_int(tc->from.y, tc->to.y);

    // Both endpoints are part of the line.
    CHECK(pixel_at(fb, tc->from.x, tc->from.y) == RED);
    CHECK(pixel_at(fb, tc->to.x, tc->to.y) == RED);

    // One pixel per step along the longer axis: no gaps, no doubled pixels.
    CHECK(count_pixels_with_color(fb, RED) == max_int(dx, dy) + 1);

    // Nothing outside the box spanned by the endpoints.
    for (int y = 0; y < TEST_HEIGHT; y++) {
        for (int x = 0; x < TEST_WIDTH; x++) {
            int inside = x >= min_x && x <= max_x && y >= min_y && y <= max_y;
            CHECK_AND_FAIL(inside || pixel_at(fb, x, y) == BLACK);
        }
    }

    // Exactly one pixel in each column (shallow) or row (steep) it crosses.
    if (dx >= dy) {
        for (int x = min_x; x <= max_x; x++) {
            int in_column = 0;
            for (int y = min_y; y <= max_y; y++)
                in_column += pixel_at(fb, x, y) == RED;
            CHECK_AND_FAIL(in_column == 1);
        }
    } else {
        for (int y = min_y; y <= max_y; y++) {
            int in_row = 0;
            for (int x = min_x; x <= max_x; x++)
                in_row += pixel_at(fb, x, y) == RED;
            CHECK_AND_FAIL(in_row == 1);
        }
    }
    return CHECK_RESULT();
}

static int should_draw_line_shape(const lineShapeTestCases *tc) {
    Framebuffer *fb = framebuffer_create(TEST_WIDTH, TEST_HEIGHT);
    CHECK_AND_FAIL(fb != NULL);
    draw_line(fb, tc->from, tc->to, RED);
    (void)check_line_shape_properties(fb, tc);
    dump_image(fb);
    framebuffer_destroy(fb);
    return CHECK_RESULT();
}

// An endpoint outside the framebuffer is a caller bug: draw_line asserts
// before drawing anything.
static int should_abort_line_outside(const lineShapeTestCases *tc) {
    Framebuffer *fb = framebuffer_create(TEST_WIDTH, TEST_HEIGHT);
    CHECK_AND_FAIL(fb != NULL);
    CHECK_ABORTS(draw_line(fb, tc->from, tc->to, RED));
    framebuffer_destroy(fb);
    return CHECK_RESULT();
}

// Triangle outlines with only one right answer: the three edges are
// horizontal, vertical or 45° lines, so every pixel is fixed.
typedef struct {
    const char *name;
    Point p0, p1, p2;
    int expected_count;
    Point expected[3 * TEST_WIDTH];
} exactPerimeterTestCases;

static int should_draw_exact_perimeter(const exactPerimeterTestCases *tc) {
    Framebuffer *fb = framebuffer_create(TEST_WIDTH, TEST_HEIGHT);
    CHECK_AND_FAIL(fb != NULL);
    Draw_TrianglePerimeter(fb, tc->p0, tc->p1, tc->p2, RED);

    for (int i = 0; i < tc->expected_count; i++) {
        CHECK(pixel_at(fb, tc->expected[i].x, tc->expected[i].y) == RED);
    }
    CHECK(count_pixels_with_color(fb, RED) == tc->expected_count);
    CHECK(count_pixels_with_color(fb, BLACK) ==
          TEST_WIDTH * TEST_HEIGHT - tc->expected_count);

    dump_image(fb);
    framebuffer_destroy(fb);
    return CHECK_RESULT();
}

typedef struct {
    const char *name;
    Point p0, p1, p2;
} triangleTestCases;

// Nothing outside the box spanned by the three vertices. Its CHECK_AND_FAIL
// returns from here only, so the caller still frees fb.
static int check_inside_bounding_box(const Framebuffer *fb,
                                     const triangleTestCases *tc) {
    int min_x = min_int(tc->p0.x, min_int(tc->p1.x, tc->p2.x));
    int max_x = max_int(tc->p0.x, max_int(tc->p1.x, tc->p2.x));
    int min_y = min_int(tc->p0.y, min_int(tc->p1.y, tc->p2.y));
    int max_y = max_int(tc->p0.y, max_int(tc->p1.y, tc->p2.y));
    for (int y = 0; y < TEST_HEIGHT; y++) {
        for (int x = 0; x < TEST_WIDTH; x++) {
            int inside = x >= min_x && x <= max_x && y >= min_y && y <= max_y;
            CHECK_AND_FAIL(inside || pixel_at(fb, x, y) == BLACK);
        }
    }
    return CHECK_RESULT();
}

// Outlines of any shape: the vertices are drawn and nothing leaks outside
// the triangle's bounding box.
static int should_draw_perimeter_shape(const triangleTestCases *tc) {
    Framebuffer *fb = framebuffer_create(TEST_WIDTH, TEST_HEIGHT);
    CHECK_AND_FAIL(fb != NULL);
    Draw_TrianglePerimeter(fb, tc->p0, tc->p1, tc->p2, RED);

    CHECK(pixel_at(fb, tc->p0.x, tc->p0.y) == RED);
    CHECK(pixel_at(fb, tc->p1.x, tc->p1.y) == RED);
    CHECK(pixel_at(fb, tc->p2.x, tc->p2.y) == RED);
    (void)check_inside_bounding_box(fb, tc);

    dump_image(fb);
    framebuffer_destroy(fb);
    return CHECK_RESULT();
}

static int should_abort_perimeter_outside(const triangleTestCases *tc) {
    Framebuffer *fb = framebuffer_create(TEST_WIDTH, TEST_HEIGHT);
    CHECK_AND_FAIL(fb != NULL);
    CHECK_ABORTS(Draw_TrianglePerimeter(fb, tc->p0, tc->p1, tc->p2, RED));
    framebuffer_destroy(fb);
    return CHECK_RESULT();
}

int main(void) {
    static const exactLineTestCases exact_cases[] = {
        {"horizontal left to right",
         {2, 5, 0},
         {6, 5, 0},
         5,
         {{2, 5, 0}, {3, 5, 0}, {4, 5, 0}, {5, 5, 0}, {6, 5, 0}}},
        {"horizontal right to left",
         {6, 5, 0},
         {2, 5, 0},
         5,
         {{2, 5, 0}, {3, 5, 0}, {4, 5, 0}, {5, 5, 0}, {6, 5, 0}}},
        {"vertical top to bottom",
         {7, 1, 0},
         {7, 4, 0},
         4,
         {{7, 1, 0}, {7, 2, 0}, {7, 3, 0}, {7, 4, 0}}},
        {"vertical bottom to top",
         {7, 4, 0},
         {7, 1, 0},
         4,
         {{7, 1, 0}, {7, 2, 0}, {7, 3, 0}, {7, 4, 0}}},
        {"diagonal down-right",
         {1, 1, 0},
         {4, 4, 0},
         4,
         {{1, 1, 0}, {2, 2, 0}, {3, 3, 0}, {4, 4, 0}}},
        {"diagonal up-right",
         {1, 4, 0},
         {4, 1, 0},
         4,
         {{1, 4, 0}, {2, 3, 0}, {3, 2, 0}, {4, 1, 0}}},
        {"diagonal up-left",
         {4, 4, 0},
         {1, 1, 0},
         4,
         {{1, 1, 0}, {2, 2, 0}, {3, 3, 0}, {4, 4, 0}}},
        // A zero-length line (both endpoints equal) draws a single point.
        {"single point", {3, 4, 0}, {3, 4, 0}, 1, {{3, 4, 0}}},
        {"single point at the top-left corner",
         {0, 0, 0},
         {0, 0, 0},
         1,
         {{0, 0, 0}}},
        {"single point at the bottom-right corner",
         {TEST_WIDTH - 1, TEST_HEIGHT - 1, 0},
         {TEST_WIDTH - 1, TEST_HEIGHT - 1, 0},
         1,
         {{TEST_WIDTH - 1, TEST_HEIGHT - 1, 0}}},
        {"full first row",
         {0, 0, 0},
         {15, 0, 0},
         16,
         {{0, 0, 0},
          {1, 0, 0},
          {2, 0, 0},
          {3, 0, 0},
          {4, 0, 0},
          {5, 0, 0},
          {6, 0, 0},
          {7, 0, 0},
          {8, 0, 0},
          {9, 0, 0},
          {10, 0, 0},
          {11, 0, 0},
          {12, 0, 0},
          {13, 0, 0},
          {14, 0, 0},
          {15, 0, 0}}},
    };
    CHECK_EACH_CASE(exact_cases, should_draw_exact_pixels);

    static const lineShapeTestCases shape_cases[] = {
        {"shallow down-right", {0, 0, 0}, {10, 3, 0}},
        {"shallow up-left", {10, 3, 0}, {0, 0, 0}},
        {"shallow up-right", {0, 7, 0}, {12, 2, 0}},
        {"shallow down-left", {12, 2, 0}, {0, 7, 0}},
        {"steep down-right", {2, 0, 0}, {5, 11, 0}},
        {"steep up-left", {5, 11, 0}, {2, 0, 0}},
        {"steep up-right", {3, 11, 0}, {7, 1, 0}},
        {"steep down-left", {7, 1, 0}, {3, 11, 0}},
        {"corner to corner", {0, 0, 0}, {15, 11, 0}},
        {"one step off horizontal", {0, 6, 0}, {15, 7, 0}},
        {"one step off vertical", {8, 0, 0}, {9, 11, 0}},
    };
    CHECK_EACH_CASE(shape_cases, should_draw_line_shape);

    static const lineShapeTestCases outside_cases[] = {
        {"from x = -1", {-1, 5, 0}, {6, 5, 0}},
        {"from y = -1", {3, -1, 0}, {3, 8, 0}},
        {"from x = width", {TEST_WIDTH, 5, 0}, {6, 5, 0}},
        {"from y = height", {3, TEST_HEIGHT, 0}, {3, 8, 0}},
        {"to x = -1", {6, 5, 0}, {-1, 5, 0}},
        {"to y = height", {3, 8, 0}, {3, TEST_HEIGHT, 0}},
        {"both outside, crossing the screen", {-5, 3, 0}, {20, 3, 0}},
        {"both far away", {INT_MIN, INT_MIN, 0}, {INT_MAX, INT_MAX, 0}},
    };
    CHECK_EACH_CASE(outside_cases, should_abort_line_outside);

    static const exactPerimeterTestCases exact_perimeter_cases[] = {
        // Legs along row 2 and column 2, hypotenuse at 45°; the three corners
        // are shared by two edges each, so 7 + 7 + 7 - 3 pixels.
        {"right angle at the top-left",
         {2, 2, 0},
         {8, 2, 0},
         {2, 8, 0},
         18,
         {{2, 2, 0},
          {3, 2, 0},
          {4, 2, 0},
          {5, 2, 0},
          {6, 2, 0},
          {7, 2, 0},
          {8, 2, 0},
          {2, 3, 0},
          {2, 4, 0},
          {2, 5, 0},
          {2, 6, 0},
          {2, 7, 0},
          {2, 8, 0},
          {7, 3, 0},
          {6, 4, 0},
          {5, 5, 0},
          {4, 6, 0},
          {3, 7, 0}}},
        {"all vertices on one pixel",
         {5, 5, 0},
         {5, 5, 0},
         {5, 5, 0},
         1,
         {{5, 5, 0}}},
        {"all vertices on one row",
         {2, 5, 0},
         {9, 5, 0},
         {5, 5, 0},
         8,
         {{2, 5, 0},
          {3, 5, 0},
          {4, 5, 0},
          {5, 5, 0},
          {6, 5, 0},
          {7, 5, 0},
          {8, 5, 0},
          {9, 5, 0}}},
    };
    CHECK_EACH_CASE(exact_perimeter_cases, should_draw_exact_perimeter);

    static const triangleTestCases perimeter_shape_cases[] = {
        {"obtuse", {0, 0, 0}, {15, 4, 0}, {4, 11, 0}},
        {"thin", {1, 2, 0}, {14, 9, 0}, {2, 5, 0}},
        {"filling the framebuffer",
         {0, 0, 0},
         {TEST_WIDTH - 1, 0, 0},
         {0, TEST_HEIGHT - 1, 0}},
    };
    CHECK_EACH_CASE(perimeter_shape_cases, should_draw_perimeter_shape);

    static const triangleTestCases triangle_outside_cases[] = {
        {"first vertex at x = -1", {-1, 0, 0}, {5, 0, 0}, {0, 5, 0}},
        {"second vertex at y = height",
         {0, 0, 0},
         {5, TEST_HEIGHT, 0},
         {0, 5, 0}},
        {"third vertex at x = width", {0, 0, 0}, {5, 0, 0}, {TEST_WIDTH, 5, 0}},
    };
    CHECK_EACH_CASE(triangle_outside_cases, should_abort_perimeter_outside);

    return CHECK_RESULT();
}
