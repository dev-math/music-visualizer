#include "draw.h"
#include "framebuffer.h"
#include "tests/check.h"
#include <stdlib.h>
#include <time.h>

// Times the filled-triangle algorithms on shapes that favour one or the other.
// `make bench` builds it like the release (-O2, NDEBUG: no asserts, no
// sanitizers) and fills ~10M pixels per scenario; under `make test` it only
// does a small smoke run, whose timings mean nothing (-O0 + ASan). Usage:
// draw_filled_triangle_benchmark_test [pixels per scenario]. Compare runs by
// ns/pixel (fill rules may differ by a few edge pixels, so ns/triangle alone
// is not a fair comparison); take the best of several repeats, the rest is
// noise from the machine.

enum { BENCH_WIDTH = 1024, BENCH_HEIGHT = 768, BENCH_REPEATS = 5 };

static const Color RED = 0xFF0000;

typedef void (*FillFunction)(Framebuffer *fb, Point p0, Point p1, Point p2,
                             Color color);

// Every scenario runs once per algorithm listed here.
static const struct {
    const char *name;
    FillFunction fill;
} ALGORITHMS[] = {
    {"scanline", Draw_FilledTriangle},
};

typedef struct {
    Point p0, p1, p2;
} Triangle;

typedef struct {
    const char *name;
    Triangle triangles[8192];
    int count;
} benchmarkCases;

static long budget_pixels = 100000;

static double now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1e9 + (double)ts.tv_nsec;
}

static void clear(Framebuffer *fb) {
    for (int i = 0; i < fb->width * fb->height; i++)
        fb->pixels[i] = BLACK;
}

static long count_red(const Framebuffer *fb) {
    long count = 0;
    for (int i = 0; i < fb->width * fb->height; i++)
        count += fb->pixels[i] == RED;
    return count;
}

// Pixels one pass fills, counted per triangle (overlaps count twice, since
// they are filled twice), measured by drawing each one on a clear buffer.
static long pass_pixels(Framebuffer *fb, FillFunction fill,
                        const benchmarkCases *tc) {
    long pixels = 0;
    for (int i = 0; i < tc->count; i++) {
        clear(fb);
        const Triangle *t = &tc->triangles[i];
        fill(fb, t->p0, t->p1, t->p2, RED);
        pixels += count_red(fb);
    }
    return pixels;
}

static int run(Framebuffer *fb, const char *algorithm, FillFunction fill,
               const benchmarkCases *tc) {
    long pixels_per_pass = pass_pixels(fb, fill, tc);
    CHECK_AND_FAIL(pixels_per_pass > 0);
    long passes = budget_pixels / pixels_per_pass;
    if (passes < 1)
        passes = 1;

    clear(fb);
    double best_ns = 0;
    for (int repeat = 0; repeat < BENCH_REPEATS; repeat++) {
        double start = now_ns();
        for (long pass = 0; pass < passes; pass++)
            for (int i = 0; i < tc->count; i++) {
                const Triangle *t = &tc->triangles[i];
                fill(fb, t->p0, t->p1, t->p2, RED);
            }
        double elapsed = now_ns() - start;
        if (repeat == 0 || elapsed < best_ns)
            best_ns = elapsed;
    }

    // Reading the pixels back keeps the compiler from dropping the drawing.
    CHECK(count_red(fb) > 0);

    double triangles = (double)passes * tc->count;
    double pixels = (double)passes * pixels_per_pass;
    fprintf(stderr,
            "    %-9s %9.0f tris %11.0f pixels | %9.2f ns/tri %7.3f "
            "ns/pixel %8.1f Mpixel/s\n",
            algorithm, triangles, pixels, best_ns / triangles, best_ns / pixels,
            pixels / best_ns * 1e3);
    return CHECK_RESULT();
}

static int should_fill_fast(const benchmarkCases *tc) {
    Framebuffer *fb = framebuffer_create(BENCH_WIDTH, BENCH_HEIGHT);
    CHECK_AND_FAIL(fb != NULL);
    for (size_t a = 0; a < sizeof ALGORITHMS / sizeof ALGORITHMS[0]; a++)
        (void)run(fb, ALGORITHMS[a].name, ALGORITHMS[a].fill, tc);
    framebuffer_destroy(fb);
    return CHECK_RESULT();
}

static void add(benchmarkCases *tc, int x0, int y0, int x1, int y1, int x2,
                int y2) {
    tc->triangles[tc->count++] =
        (Triangle){{x0, y0, 0}, {x1, y1, 0}, {x2, y2, 0}};
}

// A grid of right triangles `size` px wide, two per cell (each cell split
// along its diagonal), covering a width x height area from the top-left:
// per-triangle setup dominates when size is small.
static void add_grid(benchmarkCases *tc, int size, int width, int height) {
    for (int y = 0; y + size <= height; y += size)
        for (int x = 0; x + size <= width; x += size) {
            add(tc, x, y, x + size - 1, y, x + size - 1, y + size - 1);
            add(tc, x, y, x + size - 1, y + size - 1, x, y + size - 1);
        }
}

// The three visible faces of a cube seen from a corner, as 6 triangles around
// the centre: roughly what the spinning-cube milestone fills each frame.
static void add_cube(benchmarkCases *tc) {
    int cx = BENCH_WIDTH / 2, cy = BENCH_HEIGHT / 2, r = 300, h = r / 2;
    int top_y = cy - r, bottom_y = cy + r;
    int left_x = cx - (r * 87) / 100, right_x = cx + (r * 87) / 100;
    // top face
    add(tc, cx, top_y, right_x, cy - h, cx, cy);
    add(tc, cx, top_y, cx, cy, left_x, cy - h);
    // left face
    add(tc, left_x, cy - h, cx, cy, cx, bottom_y);
    add(tc, left_x, cy - h, cx, bottom_y, left_x, cy + h);
    // right face
    add(tc, cx, cy, right_x, cy - h, right_x, cy + h);
    add(tc, cx, cy, right_x, cy + h, cx, bottom_y);
}

int main(int argc, char **argv) {
    if (argc > 1)
        budget_pixels = atol(argv[1]);
    if (budget_pixels < 1)
        budget_pixels = 1;

    // Static: the triangle arrays are too big for the stack.
    static benchmarkCases cases[] = {
        // A bounding-box fill tests every pixel of the box; a triangle covers
        // at most half of it, slivers almost none.
        {"half the screen (right angle)",
         {{{0, 0, 0}, {1023, 0, 0}, {0, 767, 0}}},
         1},
        {"large, general (split into flat halves)",
         {{{100, 20, 0}, {1000, 300, 0}, {300, 750, 0}}},
         1},
        {"flat top", {{{50, 50, 0}, {970, 50, 0}, {512, 720, 0}}}, 1},
        {"flat bottom", {{{512, 50, 0}, {50, 720, 0}, {970, 720, 0}}}, 1},
        {"thin diagonal sliver",
         {{{0, 0, 0}, {1023, 767, 0}, {1015, 767, 0}}},
         1},
        {.name = "cube: 3 visible faces, 6 triangles"},
        {.name = "grid of 32 px triangles, full screen"},
        {.name = "grid of 4 px triangles, 256 x 256 area"},
    };
    size_t count = sizeof cases / sizeof cases[0];
    add_cube(&cases[count - 3]);
    add_grid(&cases[count - 2], 32, BENCH_WIDTH, BENCH_HEIGHT);
    add_grid(&cases[count - 1], 4, 256, 256);

    fprintf(stderr, "budget: %ld pixels per scenario, best of %d repeats\n",
            budget_pixels, BENCH_REPEATS);
    CHECK_EACH_CASE(cases, should_fill_fast);
    return CHECK_RESULT();
}
