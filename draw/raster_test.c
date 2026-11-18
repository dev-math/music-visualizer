#include "draw/framebuffer_internal.h"
#include "draw/ppm.h"
#include "draw/raster.h"
#include "tests/check.h"
#include <ctype.h>
#include <limits.h>
#include <math.h>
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
        Framebuffer_Create(fb->width * DUMP_SCALE, fb->height * DUMP_SCALE);
    if (scaled == NULL)
        return;
    for (int y = 0; y < scaled->height; y++)
        for (int x = 0; x < scaled->width; x++)
            Framebuffer_PutPixel(
                scaled, (Pixel){x, y},
                fb->pixels[(y / DUMP_SCALE) * fb->width + x / DUMP_SCALE]);

    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        perror(path);
    } else {
        int write_failed = PPM_Write(scaled, file) != 0;
        if (fclose(file) != 0 || write_failed)
            perror(path);
    }
    Framebuffer_Destroy(scaled);
}

static int max_int(int a, int b) { return a > b ? a : b; }
static int min_int(int a, int b) { return a < b ? a : b; }

// Lines with only one right answer: exactly these pixels, nothing else.
typedef struct {
    const char *name;
    Pixel from;
    Pixel to;
    int expected_count;
    Pixel expected[TEST_WIDTH];
} exactLineTestCases;

static int should_draw_exact_pixels(const exactLineTestCases *tc) {
    Framebuffer *fb = Framebuffer_Create(TEST_WIDTH, TEST_HEIGHT);
    CHECK_AND_FAIL(fb != NULL);
    Draw_Line(fb, tc->from, tc->to, RED);

    for (int i = 0; i < tc->expected_count; i++) {
        CHECK(pixel_at(fb, tc->expected[i].x, tc->expected[i].y) == RED);
    }
    CHECK(count_pixels_with_color(fb, RED) == tc->expected_count);
    CHECK(count_pixels_with_color(fb, BLACK) ==
          TEST_WIDTH * TEST_HEIGHT - tc->expected_count);

    dump_image(fb);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// Lines where several pixel choices are acceptable: check the properties any
// correct thin line has instead of exact pixels.
typedef struct {
    const char *name;
    Pixel from;
    Pixel to;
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
    Framebuffer *fb = Framebuffer_Create(TEST_WIDTH, TEST_HEIGHT);
    CHECK_AND_FAIL(fb != NULL);
    Draw_Line(fb, tc->from, tc->to, RED);
    (void)check_line_shape_properties(fb, tc);
    dump_image(fb);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// An endpoint outside the framebuffer is a caller bug: Draw_Line asserts
// before drawing anything.
static int should_abort_line_outside(const lineShapeTestCases *tc) {
    Framebuffer *fb = Framebuffer_Create(TEST_WIDTH, TEST_HEIGHT);
    CHECK_AND_FAIL(fb != NULL);
    CHECK_ABORTS(Draw_Line(fb, tc->from, tc->to, RED));
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// Triangle outlines with only one right answer: the three edges are
// horizontal, vertical or 45° lines, so every pixel is fixed.
typedef struct {
    const char *name;
    Pixel p0, p1, p2;
    int expected_count;
    Pixel expected[3 * TEST_WIDTH];
} exactPerimeterTestCases;

static int should_draw_exact_perimeter(const exactPerimeterTestCases *tc) {
    Framebuffer *fb = Framebuffer_Create(TEST_WIDTH, TEST_HEIGHT);
    CHECK_AND_FAIL(fb != NULL);
    Draw_TrianglePerimeter(fb, tc->p0, tc->p1, tc->p2, RED);

    for (int i = 0; i < tc->expected_count; i++) {
        CHECK(pixel_at(fb, tc->expected[i].x, tc->expected[i].y) == RED);
    }
    CHECK(count_pixels_with_color(fb, RED) == tc->expected_count);
    CHECK(count_pixels_with_color(fb, BLACK) ==
          TEST_WIDTH * TEST_HEIGHT - tc->expected_count);

    dump_image(fb);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

typedef struct {
    const char *name;
    Pixel p0, p1, p2;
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
    Framebuffer *fb = Framebuffer_Create(TEST_WIDTH, TEST_HEIGHT);
    CHECK_AND_FAIL(fb != NULL);
    Draw_TrianglePerimeter(fb, tc->p0, tc->p1, tc->p2, RED);

    CHECK(pixel_at(fb, tc->p0.x, tc->p0.y) == RED);
    CHECK(pixel_at(fb, tc->p1.x, tc->p1.y) == RED);
    CHECK(pixel_at(fb, tc->p2.x, tc->p2.y) == RED);
    (void)check_inside_bounding_box(fb, tc);

    dump_image(fb);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

static int should_abort_perimeter_outside(const triangleTestCases *tc) {
    Framebuffer *fb = Framebuffer_Create(TEST_WIDTH, TEST_HEIGHT);
    CHECK_AND_FAIL(fb != NULL);
    CHECK_ABORTS(Draw_TrianglePerimeter(fb, tc->p0, tc->p1, tc->p2, RED));
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// Filled triangles: pixels right on an edge depend on the fill rule, so these
// cases only name pixels at least 1.5 px away from every edge (inside must be
// filled, outside must stay black), which holds for any rule and for pixel
// centers at either integer or +0.5 coordinates.
enum { MAX_PROBES = 8 };

typedef struct {
    const char *name;
    Pixel p0, p1, p2;
    int inside_count;
    Pixel inside[MAX_PROBES];
    int outside_count;
    Pixel outside[MAX_PROBES];
} filledTriangleTestCases;

static int should_fill_triangle(const filledTriangleTestCases *tc) {
    Framebuffer *fb = Framebuffer_Create(TEST_WIDTH, TEST_HEIGHT);
    CHECK_AND_FAIL(fb != NULL);
    Draw_FilledTriangle(fb, tc->p0, tc->p1, tc->p2, RED);

    for (int i = 0; i < tc->inside_count; i++) {
        CHECK(pixel_at(fb, tc->inside[i].x, tc->inside[i].y) == RED);
    }
    for (int i = 0; i < tc->outside_count; i++) {
        CHECK(pixel_at(fb, tc->outside[i].x, tc->outside[i].y) == BLACK);
    }
    CHECK(count_pixels_with_color(fb, RED) > 0);
    triangleTestCases box = {tc->name, tc->p0, tc->p1, tc->p2};
    (void)check_inside_bounding_box(fb, &box);

    dump_image(fb);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// The same triangle must cover the same pixels whichever vertex comes first
// and whether it winds clockwise or counter-clockwise.
static int
should_fill_same_pixels_in_any_vertex_order(const triangleTestCases *tc) {
    const Pixel v[3] = {tc->p0, tc->p1, tc->p2};
    static const int orders[6][3] = {{0, 1, 2}, {0, 2, 1}, {1, 0, 2},
                                     {1, 2, 0}, {2, 0, 1}, {2, 1, 0}};

    Framebuffer *reference = Framebuffer_Create(TEST_WIDTH, TEST_HEIGHT);
    Framebuffer *fb = Framebuffer_Create(TEST_WIDTH, TEST_HEIGHT);
    if (reference == NULL || fb == NULL) {
        if (reference != NULL)
            Framebuffer_Destroy(reference);
        if (fb != NULL)
            Framebuffer_Destroy(fb);
        CHECK_AND_FAIL(reference != NULL && fb != NULL);
    }
    Draw_FilledTriangle(reference, v[0], v[1], v[2], RED);

    for (int o = 1; o < 6; o++) {
        for (int i = 0; i < TEST_WIDTH * TEST_HEIGHT; i++)
            fb->pixels[i] = BLACK;
        Draw_FilledTriangle(fb, v[orders[o][0]], v[orders[o][1]],
                            v[orders[o][2]], RED);
        int same = 1;
        for (int i = 0; i < TEST_WIDTH * TEST_HEIGHT; i++)
            same = same && fb->pixels[i] == reference->pixels[i];
        if (!same)
            fprintf(stderr, "    vertex order %d %d %d differs from 0 1 2\n",
                    orders[o][0], orders[o][1], orders[o][2]);
        CHECK(same);
    }

    dump_image(reference);
    Framebuffer_Destroy(reference);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// Two triangles splitting a rectangle along its diagonal leave no gap: every
// pixel strictly inside the rectangle is filled by at least one of them. (A
// fill rule decides who owns the diagonal; this only checks nobody drops it.)
typedef struct {
    const char *name;
    Pixel top_left, bottom_right;
} sharedEdgeTestCases;

static int should_leave_no_gap_on_shared_edge(const sharedEdgeTestCases *tc) {
    Framebuffer *fb = Framebuffer_Create(TEST_WIDTH, TEST_HEIGHT);
    CHECK_AND_FAIL(fb != NULL);
    Pixel tl = tc->top_left, br = tc->bottom_right;
    Pixel tr = {br.x, tl.y}, bl = {tl.x, br.y};
    Draw_FilledTriangle(fb, tl, tr, br, RED);
    Draw_FilledTriangle(fb, tl, br, bl, RED);

    int gaps = 0;
    for (int y = tl.y + 1; y < br.y; y++)
        for (int x = tl.x + 1; x < br.x; x++)
            gaps += pixel_at(fb, x, y) != RED;
    CHECK(gaps == 0);

    dump_image(fb);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// Zero-area triangles (all vertices on one line or on one pixel) must not
// crash or draw outside their bounding box.
static int
should_handle_degenerate_filled_triangle(const triangleTestCases *tc) {
    Framebuffer *fb = Framebuffer_Create(TEST_WIDTH, TEST_HEIGHT);
    CHECK_AND_FAIL(fb != NULL);
    Draw_FilledTriangle(fb, tc->p0, tc->p1, tc->p2, RED);
    (void)check_inside_bounding_box(fb, tc);
    dump_image(fb);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

static int should_abort_filled_triangle_outside(const triangleTestCases *tc) {
    Framebuffer *fb = Framebuffer_Create(TEST_WIDTH, TEST_HEIGHT);
    CHECK_AND_FAIL(fb != NULL);
    CHECK_ABORTS(Draw_FilledTriangle(fb, tc->p0, tc->p1, tc->p2, RED));
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

static const Color GREEN = 0x00FF00;

static Vertex at_depth(Pixel p, float depth) {
    Vertex v = {p, depth, VERTEX_UNSHADED};
    return v;
}

// The whole point of the z-buffer: whichever surface is nearer wins, no
// matter which one was drawn first.
static int should_keep_the_nearest_surface(const triangleTestCases *tc) {
    Framebuffer *near = Framebuffer_Create(TEST_WIDTH, TEST_HEIGHT);
    Framebuffer *far = Framebuffer_Create(TEST_WIDTH, TEST_HEIGHT);
    CHECK_AND_FAIL(near != NULL && far != NULL);

    // Same two overlapping triangles, drawn in opposite orders.
    Draw_FilledTriangleDepth(near, at_depth(tc->p0, 0.2f),
                             at_depth(tc->p1, 0.2f), at_depth(tc->p2, 0.2f),
                             RED);
    Draw_FilledTriangleDepth(near, at_depth(tc->p0, 0.8f),
                             at_depth(tc->p1, 0.8f), at_depth(tc->p2, 0.8f),
                             GREEN);

    Draw_FilledTriangleDepth(far, at_depth(tc->p0, 0.8f),
                             at_depth(tc->p1, 0.8f), at_depth(tc->p2, 0.8f),
                             GREEN);
    Draw_FilledTriangleDepth(far, at_depth(tc->p0, 0.2f),
                             at_depth(tc->p1, 0.2f), at_depth(tc->p2, 0.2f),
                             RED);

    CHECK(count_pixels_with_color(near, GREEN) == 0);
    CHECK(count_pixels_with_color(far, GREEN) == 0);
    CHECK(count_pixels_with_color(near, RED) > 0);
    CHECK(count_pixels_with_color(near, RED) ==
          count_pixels_with_color(far, RED));

    Framebuffer_Destroy(near);
    Framebuffer_Destroy(far);
    return CHECK_RESULT();
}

static int
should_fill_the_same_pixels_in_any_winding(const triangleTestCases *tc) {
    Framebuffer *clockwise = Framebuffer_Create(TEST_WIDTH, TEST_HEIGHT);
    Framebuffer *counter = Framebuffer_Create(TEST_WIDTH, TEST_HEIGHT);
    CHECK_AND_FAIL(clockwise != NULL && counter != NULL);

    Draw_FilledTriangleDepth(clockwise, at_depth(tc->p0, 0.5f),
                             at_depth(tc->p1, 0.5f), at_depth(tc->p2, 0.5f),
                             RED);
    Draw_FilledTriangleDepth(counter, at_depth(tc->p2, 0.5f),
                             at_depth(tc->p1, 0.5f), at_depth(tc->p0, 0.5f),
                             RED);

    for (int index = 0; index < TEST_WIDTH * TEST_HEIGHT; index++)
        CHECK_AND_FAIL(clockwise->pixels[index] == counter->pixels[index]);

    Framebuffer_Destroy(clockwise);
    Framebuffer_Destroy(counter);
    return CHECK_RESULT();
}

static int
should_draw_nothing_for_a_degenerate_triangle(const triangleTestCases *tc) {
    Framebuffer *fb = Framebuffer_Create(TEST_WIDTH, TEST_HEIGHT);
    CHECK_AND_FAIL(fb != NULL);
    Draw_FilledTriangleDepth(fb, at_depth(tc->p0, 0.5f), at_depth(tc->p1, 0.5f),
                             at_depth(tc->p2, 0.5f), RED);
    CHECK(count_pixels_with_color(fb, RED) == 0);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// A triangle tilted in depth: the stored depth has to rise from the near
// corner towards the far one instead of being constant.
static int should_interpolate_depth_across_the_triangle(void) {
    Framebuffer *fb = Framebuffer_Create(TEST_WIDTH, TEST_HEIGHT);
    CHECK_AND_FAIL(fb != NULL);

    Pixel nearCorner = {1, 1}, farCorner = {14, 1}, third = {1, 10};
    Draw_FilledTriangleDepth(fb, at_depth(nearCorner, 0.1f),
                             at_depth(farCorner, 0.9f), at_depth(third, 0.1f),
                             RED);

    float atNear = fb->depth[nearCorner.y * fb->width + nearCorner.x];
    float atFar = fb->depth[farCorner.y * fb->width + farCorner.x];
    float atMiddle = fb->depth[1 * fb->width + 7];

    CHECK(atNear < atMiddle);
    CHECK(atMiddle < atFar);
    CHECK(fabsf(atNear - 0.1f) < 0.05f);
    CHECK(fabsf(atFar - 0.9f) < 0.05f);

    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// Inside the frame the clipped perimeter owes exactly what the asserting
// one draws; outside it, it must draw the visible part rather than abort.
static int should_draw_the_same_perimeter_as_the_unclipped_one(void) {
    Framebuffer *clipped = Framebuffer_Create(TEST_WIDTH, TEST_HEIGHT);
    Framebuffer *plain = Framebuffer_Create(TEST_WIDTH, TEST_HEIGHT);
    CHECK_AND_FAIL(clipped != NULL && plain != NULL);

    Pixel p0 = {2, 1}, p1 = {13, 4}, p2 = {5, 10};
    Draw_TrianglePerimeterClipped(clipped, p0, p1, p2, RED);
    Draw_TrianglePerimeter(plain, p0, p1, p2, RED);

    for (int index = 0; index < TEST_WIDTH * TEST_HEIGHT; index++)
        CHECK_AND_FAIL(clipped->pixels[index] == plain->pixels[index]);

    Framebuffer_Destroy(plain);
    Framebuffer_Destroy(clipped);
    return CHECK_RESULT();
}

static int
should_clip_a_perimeter_that_leaves_the_frame(const triangleTestCases *tc) {
    Framebuffer *fb = Framebuffer_Create(TEST_WIDTH, TEST_HEIGHT);
    CHECK_AND_FAIL(fb != NULL);

    Draw_TrianglePerimeterClipped(fb, tc->p0, tc->p1, tc->p2, RED);

    CHECK(count_pixels_with_color(fb, RED) > 0);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

static Vertex lit(Pixel p, float shade) {
    Vertex v = {p, 0.5f, shade};
    return v;
}

// Gouraud shading: the brightness is worked out per corner and blended
// across the face. Each corner has to come out at its own shade and the
// middle at the average of the three -- a flat tone per triangle, which is
// what the renderer did before, would pass a test that only looked at one
// pixel.
static int should_blend_the_shade_across_the_triangle(void) {
    Framebuffer *fb = Framebuffer_Create(TEST_WIDTH, TEST_HEIGHT);
    CHECK_AND_FAIL(fb != NULL);

    // A right-angled triangle with one corner dark and two at full.
    Pixel dark = {2, 2}, brightA = {13, 2}, brightB = {2, 10};
    Draw_FilledTriangleDepth(fb, lit(dark, 0.0f), lit(brightA, 1.0f),
                             lit(brightB, 1.0f), RED);
    dump_image(fb);

    // Each corner carries its own shade.
    CHECK(pixel_at(fb, dark.x, dark.y) == 0x000000);
    CHECK(pixel_at(fb, brightA.x, brightA.y) == RED);
    CHECK(pixel_at(fb, brightB.x, brightB.y) == RED);

    // And between them it is graded, not stepped: along the edge from the
    // dark corner to a bright one, red never falls as it goes.
    unsigned previous = 0;
    for (int x = dark.x; x <= brightA.x; x++) {
        unsigned red = (pixel_at(fb, x, dark.y) >> 16) & 0xFFu;
        CHECK_AND_FAIL(red >= previous);
        previous = red;
    }
    CHECK(previous == 0xFFu);

    // Something in the middle of that edge is genuinely in between, so the
    // gradient is not just two flat halves.
    unsigned middle =
        (pixel_at(fb, (dark.x + brightA.x) / 2, dark.y) >> 16) & 0xFFu;
    CHECK(middle > 0x20u && middle < 0xE0u);

    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// A triangle whose corners are all unshaded has to come out exactly as the
// colour it was given: that is the path surfaces and waveforms take, and it
// skips the per-pixel shading altogether.
static int should_leave_an_unshaded_triangle_at_full_colour(void) {
    Framebuffer *fb = Framebuffer_Create(TEST_WIDTH, TEST_HEIGHT);
    CHECK_AND_FAIL(fb != NULL);

    Draw_FilledTriangleDepth(fb, at_depth((Pixel){2, 2}, 0.5f),
                             at_depth((Pixel){13, 2}, 0.5f),
                             at_depth((Pixel){2, 10}, 0.5f), RED);

    CHECK(count_pixels_with_color(fb, RED) > 0);
    for (int index = 0; index < TEST_WIDTH * TEST_HEIGHT; index++)
        CHECK_AND_FAIL(fb->pixels[index] == RED || fb->pixels[index] == BLACK);

    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// How far outside the frame the clipping cases below reach. The reference
// framebuffer is padded by this much on every side, so a triangle that
// leaves the frame still lands inside the reference.
enum { CLIP_PAD = 24 };

static Pixel shifted(Pixel p) {
    Pixel moved = {p.x + CLIP_PAD, p.y + CLIP_PAD};
    return moved;
}

// A triangle with corners off screen must paint exactly the pixels it would
// have painted with no edges in the way. The reference is the rasteriser
// itself, drawing the same triangle moved into a framebuffer big enough to
// hold all of it: translating a triangle translates its coverage, so the
// frame-sized window of the reference is what the clipped draw owes us.
// Checking a count instead would pass for a triangle clipped to the wrong
// pixels, and recomputing the coverage here would just repeat the code.
static int
should_clip_a_depth_triangle_to_the_frame(const triangleTestCases *tc) {
    Framebuffer *fb = Framebuffer_Create(TEST_WIDTH, TEST_HEIGHT);
    Framebuffer *reference = Framebuffer_Create(TEST_WIDTH + 2 * CLIP_PAD,
                                                TEST_HEIGHT + 2 * CLIP_PAD);
    CHECK_AND_FAIL(fb != NULL && reference != NULL);

    Draw_FilledTriangleDepth(fb, at_depth(tc->p0, 0.5f), at_depth(tc->p1, 0.5f),
                             at_depth(tc->p2, 0.5f), RED);
    Draw_FilledTriangleDepth(reference, at_depth(shifted(tc->p0), 0.5f),
                             at_depth(shifted(tc->p1), 0.5f),
                             at_depth(shifted(tc->p2), 0.5f), RED);
    dump_image(fb);

    for (int y = 0; y < TEST_HEIGHT; y++) {
        for (int x = 0; x < TEST_WIDTH; x++)
            CHECK_AND_FAIL(pixel_at(fb, x, y) ==
                           pixel_at(reference, x + CLIP_PAD, y + CLIP_PAD));
    }

    Framebuffer_Destroy(reference);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

static int
should_draw_nothing_for_a_depth_triangle_outside(const triangleTestCases *tc) {
    Framebuffer *fb = Framebuffer_Create(TEST_WIDTH, TEST_HEIGHT);
    CHECK_AND_FAIL(fb != NULL);
    Draw_FilledTriangleDepth(fb, at_depth(tc->p0, 0.5f), at_depth(tc->p1, 0.5f),
                             at_depth(tc->p2, 0.5f), RED);
    CHECK(count_pixels_with_color(fb, RED) == 0);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// Clipped drawing, for the things that are meant to leave the frame: a
// waveform wider than the screen, a spark drifting off the edge. The
// uncompromising Draw_Line asserts on those, which is right for geometry
// that should have been clipped earlier and wrong for these.
typedef struct {
    const char *name;
    Pixel from;
    Pixel to;
    int expectedCount; // pixels of RED left in the frame
} clippedLineTestCases;

static int should_clip_a_line_to_the_frame(const clippedLineTestCases *tc) {
    Framebuffer *fb = Framebuffer_Create(TEST_WIDTH, TEST_HEIGHT);
    CHECK_AND_FAIL(fb != NULL);

    Draw_LineClipped(fb, tc->from, tc->to, RED, DRAW_REPLACE);
    CHECK(count_pixels_with_color(fb, RED) == tc->expectedCount);

    dump_image(fb);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// Inside the frame it has to be the same line as the unclipped one, or the
// waveform would wobble as it crossed the border.
static int should_draw_the_same_pixels_as_an_unclipped_line(void) {
    Framebuffer *clipped = Framebuffer_Create(TEST_WIDTH, TEST_HEIGHT);
    Framebuffer *plain = Framebuffer_Create(TEST_WIDTH, TEST_HEIGHT);
    CHECK_AND_FAIL(clipped != NULL && plain != NULL);

    Pixel from = {1, 2};
    Pixel to = {13, 9};
    Draw_LineClipped(clipped, from, to, RED, DRAW_REPLACE);
    Draw_Line(plain, from, to, RED);

    for (int y = 0; y < TEST_HEIGHT; y++)
        for (int x = 0; x < TEST_WIDTH; x++)
            CHECK_AND_FAIL(pixel_at(clipped, x, y) == pixel_at(plain, x, y));

    Framebuffer_Destroy(clipped);
    Framebuffer_Destroy(plain);
    return CHECK_RESULT();
}

static int should_add_light_along_a_clipped_line(void) {
    Framebuffer *fb = Framebuffer_Create(TEST_WIDTH, TEST_HEIGHT);
    CHECK_AND_FAIL(fb != NULL);

    Pixel from = {0, 5};
    Pixel to = {TEST_WIDTH - 1, 5};
    Draw_LineClipped(fb, from, to, 0x404040, DRAW_ADD);
    Draw_LineClipped(fb, from, to, 0x404040, DRAW_ADD);

    CHECK(count_pixels_with_color(fb, 0x808080) == TEST_WIDTH);
    dump_image(fb);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

typedef struct {
    const char *name;
    Pixel centre;
    int size;
    int expectedCount;
} dotTestCases;

static int should_draw_a_dot(const dotTestCases *tc) {
    Framebuffer *fb = Framebuffer_Create(TEST_WIDTH, TEST_HEIGHT);
    CHECK_AND_FAIL(fb != NULL);

    Draw_Dot(fb, tc->centre, tc->size, RED, DRAW_REPLACE);
    CHECK(count_pixels_with_color(fb, RED) == tc->expectedCount);

    dump_image(fb);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// A dot of one pixel is one pixel, at the place it was asked for.
static int should_put_a_single_dot_where_it_was_asked(void) {
    Framebuffer *fb = Framebuffer_Create(TEST_WIDTH, TEST_HEIGHT);
    CHECK_AND_FAIL(fb != NULL);

    Draw_Dot(fb, (Pixel){7, 4}, 1, RED, DRAW_REPLACE);
    CHECK(pixel_at(fb, 7, 4) == RED);
    CHECK(count_pixels_with_color(fb, RED) == 1);

    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

int main(void) {
    static const exactLineTestCases exact_cases[] = {
        {"horizontal left to right",
         {2, 5},
         {6, 5},
         5,
         {{2, 5}, {3, 5}, {4, 5}, {5, 5}, {6, 5}}},
        {"horizontal right to left",
         {6, 5},
         {2, 5},
         5,
         {{2, 5}, {3, 5}, {4, 5}, {5, 5}, {6, 5}}},
        {"vertical top to bottom",
         {7, 1},
         {7, 4},
         4,
         {{7, 1}, {7, 2}, {7, 3}, {7, 4}}},
        {"vertical bottom to top",
         {7, 4},
         {7, 1},
         4,
         {{7, 1}, {7, 2}, {7, 3}, {7, 4}}},
        {"diagonal down-right",
         {1, 1},
         {4, 4},
         4,
         {{1, 1}, {2, 2}, {3, 3}, {4, 4}}},
        {"diagonal up-right",
         {1, 4},
         {4, 1},
         4,
         {{1, 4}, {2, 3}, {3, 2}, {4, 1}}},
        {"diagonal up-left",
         {4, 4},
         {1, 1},
         4,
         {{1, 1}, {2, 2}, {3, 3}, {4, 4}}},
        // A zero-length line (both endpoints equal) draws a single point.
        {"single point", {3, 4}, {3, 4}, 1, {{3, 4}}},
        {"single point at the top-left corner", {0, 0}, {0, 0}, 1, {{0, 0}}},
        {"single point at the bottom-right corner",
         {TEST_WIDTH - 1, TEST_HEIGHT - 1},
         {TEST_WIDTH - 1, TEST_HEIGHT - 1},
         1,
         {{TEST_WIDTH - 1, TEST_HEIGHT - 1}}},
        {"full first row",
         {0, 0},
         {15, 0},
         16,
         {{0, 0},
          {1, 0},
          {2, 0},
          {3, 0},
          {4, 0},
          {5, 0},
          {6, 0},
          {7, 0},
          {8, 0},
          {9, 0},
          {10, 0},
          {11, 0},
          {12, 0},
          {13, 0},
          {14, 0},
          {15, 0}}},
    };
    CHECK_EACH_CASE(exact_cases, should_draw_exact_pixels);

    static const lineShapeTestCases shape_cases[] = {
        {"shallow down-right", {0, 0}, {10, 3}},
        {"shallow up-left", {10, 3}, {0, 0}},
        {"shallow up-right", {0, 7}, {12, 2}},
        {"shallow down-left", {12, 2}, {0, 7}},
        {"steep down-right", {2, 0}, {5, 11}},
        {"steep up-left", {5, 11}, {2, 0}},
        {"steep up-right", {3, 11}, {7, 1}},
        {"steep down-left", {7, 1}, {3, 11}},
        {"corner to corner", {0, 0}, {15, 11}},
        {"one step off horizontal", {0, 6}, {15, 7}},
        {"one step off vertical", {8, 0}, {9, 11}},
    };
    CHECK_EACH_CASE(shape_cases, should_draw_line_shape);

    static const lineShapeTestCases outside_cases[] = {
        {"from x = -1", {-1, 5}, {6, 5}},
        {"from y = -1", {3, -1}, {3, 8}},
        {"from x = width", {TEST_WIDTH, 5}, {6, 5}},
        {"from y = height", {3, TEST_HEIGHT}, {3, 8}},
        {"to x = -1", {6, 5}, {-1, 5}},
        {"to y = height", {3, 8}, {3, TEST_HEIGHT}},
        {"both outside, crossing the screen", {-5, 3}, {20, 3}},
        {"both far away", {INT_MIN, INT_MIN}, {INT_MAX, INT_MAX}},
    };
    CHECK_EACH_CASE(outside_cases, should_abort_line_outside);

    static const exactPerimeterTestCases exact_perimeter_cases[] = {
        // Legs along row 2 and column 2, hypotenuse at 45°; the three corners
        // are shared by two edges each, so 7 + 7 + 7 - 3 pixels.
        {"right angle at the top-left",
         {2, 2},
         {8, 2},
         {2, 8},
         18,
         {{2, 2},
          {3, 2},
          {4, 2},
          {5, 2},
          {6, 2},
          {7, 2},
          {8, 2},
          {2, 3},
          {2, 4},
          {2, 5},
          {2, 6},
          {2, 7},
          {2, 8},
          {7, 3},
          {6, 4},
          {5, 5},
          {4, 6},
          {3, 7}}},
        {"all vertices on one pixel", {5, 5}, {5, 5}, {5, 5}, 1, {{5, 5}}},
        {"all vertices on one row",
         {2, 5},
         {9, 5},
         {5, 5},
         8,
         {{2, 5}, {3, 5}, {4, 5}, {5, 5}, {6, 5}, {7, 5}, {8, 5}, {9, 5}}},
    };
    CHECK_EACH_CASE(exact_perimeter_cases, should_draw_exact_perimeter);

    static const triangleTestCases perimeter_shape_cases[] = {
        {"obtuse", {0, 0}, {15, 4}, {4, 11}},
        {"thin", {1, 2}, {14, 9}, {2, 5}},
        {"filling the framebuffer",
         {0, 0},
         {TEST_WIDTH - 1, 0},
         {0, TEST_HEIGHT - 1}},
    };
    CHECK_EACH_CASE(perimeter_shape_cases, should_draw_perimeter_shape);

    static const triangleTestCases triangle_outside_cases[] = {
        {"first vertex at x = -1", {-1, 0}, {5, 0}, {0, 5}},
        {"second vertex at y = height", {0, 0}, {5, TEST_HEIGHT}, {0, 5}},
        {"third vertex at x = width", {0, 0}, {5, 0}, {TEST_WIDTH, 5}},
    };
    CHECK_EACH_CASE(triangle_outside_cases, should_abort_perimeter_outside);

    static const filledTriangleTestCases filled_cases[] = {
        {"right angle at the top-left",
         {1, 1},
         {14, 1},
         {1, 10},
         4,
         {{3, 3}, {7, 3}, {5, 4}, {3, 5}},
         4,
         {{14, 4}, {14, 3}, {12, 10}, {13, 10}}},
        {"obtuse",
         {0, 0},
         {15, 4},
         {4, 11},
         4,
         {{3, 3}, {9, 4}, {6, 5}, {4, 5}},
         4,
         {{8, 0}, {10, 0}, {13, 11}, {15, 11}}},
        // Too thin for any pixel to be 1.5 px inside, but it has area 16, so
        // it still fills something.
        {"thin",
         {1, 2},
         {14, 9},
         {2, 5},
         0,
         {{0, 0}},
         3,
         {{5, 2}, {7, 2}, {7, 9}}},
    };
    CHECK_EACH_CASE(filled_cases, should_fill_triangle);

    static const triangleTestCases vertex_order_cases[] = {
        {"right angle", {1, 1}, {14, 1}, {1, 10}},
        {"obtuse", {0, 0}, {15, 4}, {4, 11}},
        {"flat top", {2, 2}, {13, 2}, {7, 10}},
        {"flat bottom", {7, 1}, {2, 10}, {13, 10}},
    };
    CHECK_EACH_CASE(vertex_order_cases,
                    should_fill_same_pixels_in_any_vertex_order);

    static const sharedEdgeTestCases shared_edge_cases[] = {
        {"shallow diagonal", {2, 2}, {13, 8}},
        {"steep diagonal", {5, 0}, {9, 11}},
        {"45° diagonal", {3, 1}, {12, 10}},
    };
    CHECK_EACH_CASE(shared_edge_cases, should_leave_no_gap_on_shared_edge);

    static const triangleTestCases degenerate_cases[] = {
        {"all vertices on one pixel", {5, 5}, {5, 5}, {5, 5}},
        {"all vertices on one row", {2, 5}, {9, 5}, {5, 5}},
        {"all vertices on one column", {4, 1}, {4, 9}, {4, 6}},
        {"all vertices on a diagonal", {1, 1}, {7, 7}, {4, 4}},
        {"two vertices equal", {2, 2}, {2, 2}, {10, 8}},
    };
    CHECK_EACH_CASE(degenerate_cases, should_handle_degenerate_filled_triangle);

    CHECK_EACH_CASE(triangle_outside_cases,
                    should_abort_filled_triangle_outside);

    static const triangleTestCases depth_triangles[] = {
        {"right angle", {1, 1}, {14, 1}, {1, 10}},
        {"obtuse", {0, 0}, {15, 4}, {4, 11}},
        {"flat top", {2, 2}, {13, 2}, {7, 10}},
        {"flat bottom", {7, 1}, {2, 10}, {13, 10}},
        {"thin sliver", {1, 5}, {14, 5}, {8, 6}},
    };
    CHECK_EACH_CASE(depth_triangles, should_keep_the_nearest_surface);
    CHECK_EACH_CASE(depth_triangles,
                    should_fill_the_same_pixels_in_any_winding);

    CHECK_EACH_CASE(degenerate_cases,
                    should_draw_nothing_for_a_degenerate_triangle);

    CHECK_RUN(should_draw_the_same_perimeter_as_the_unclipped_one);
    CHECK_EACH_CASE(triangle_outside_cases,
                    should_clip_a_perimeter_that_leaves_the_frame);

    static const triangleTestCases clipped_triangles[] = {
        {"first corner off the left", {-6, 4}, {12, 1}, {10, 10}},
        {"one corner below the frame", {2, 2}, {13, 3}, {6, TEST_HEIGHT + 7}},
        {"one corner past the right edge", {1, 1}, {TEST_WIDTH + 8, 5}, {3, 9}},
        {"off the top left corner", {-9, -5}, {9, 2}, {2, 9}},
        {"every corner outside, covering the frame",
         {-12, -8},
         {TEST_WIDTH + 12, -8},
         {TEST_WIDTH / 2, TEST_HEIGHT + 14}},
        {"straddling two opposite edges", {-7, 3}, {TEST_WIDTH + 7, 4}, {8, 9}},
    };
    CHECK_EACH_CASE(clipped_triangles,
                    should_clip_a_depth_triangle_to_the_frame);

    static const triangleTestCases outside_triangles[] = {
        {"entirely off the left", {-9, 2}, {-3, 1}, {-5, 9}},
        {"entirely above", {2, -8}, {9, -3}, {5, -1}},
        {"entirely past the right edge",
         {TEST_WIDTH + 1, 2},
         {TEST_WIDTH + 9, 3},
         {TEST_WIDTH + 4, 9}},
        {"entirely below",
         {2, TEST_HEIGHT + 1},
         {9, TEST_HEIGHT + 6},
         {5, TEST_HEIGHT + 9}},
    };
    CHECK_EACH_CASE(outside_triangles,
                    should_draw_nothing_for_a_depth_triangle_outside);

    CHECK_RUN(should_interpolate_depth_across_the_triangle);
    CHECK_RUN(should_blend_the_shade_across_the_triangle);
    CHECK_RUN(should_leave_an_unshaded_triangle_at_full_colour);

    static const clippedLineTestCases clipped_lines[] = {
        {"wholly inside", {1, 1}, {5, 1}, 5},
        {"off the left edge", {-10, 5}, {5, 5}, 6},
        {"off the right edge", {10, 5}, {TEST_WIDTH + 10, 5}, TEST_WIDTH - 10},
        {"off the top", {3, -4}, {3, 2}, 3},
        {"off the bottom", {3, 9}, {3, TEST_HEIGHT + 4}, TEST_HEIGHT - 9},
        {"through the whole frame", {-5, 5}, {TEST_WIDTH + 5, 5}, TEST_WIDTH},
        {"entirely off the left", {-9, 5}, {-2, 5}, 0},
        {"entirely above", {4, -7}, {9, -1}, 0},
        {"entirely to the right", {TEST_WIDTH + 1, 2}, {TEST_WIDTH + 9, 7}, 0},
        {"a single pixel outside", {-1, -1}, {-1, -1}, 0},
    };
    CHECK_EACH_CASE(clipped_lines, should_clip_a_line_to_the_frame);
    CHECK_RUN(should_draw_the_same_pixels_as_an_unclipped_line);
    CHECK_RUN(should_add_light_along_a_clipped_line);

    static const dotTestCases dots[] = {
        {"one pixel", {7, 4}, 1, 1},
        {"two across", {7, 4}, 2, 4},
        {"three across", {7, 4}, 3, 9},
        {"clipped at the top left corner", {0, 0}, 3, 4},
        {"clipped at the bottom right corner",
         {TEST_WIDTH - 1, TEST_HEIGHT - 1},
         3,
         4},
        {"entirely outside", {-5, -5}, 2, 0},
    };
    CHECK_EACH_CASE(dots, should_draw_a_dot);
    CHECK_RUN(should_put_a_single_dot_where_it_was_asked);

    return CHECK_RESULT();
}
