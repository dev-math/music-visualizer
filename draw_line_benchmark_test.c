#include "draw.h"
#include "framebuffer.h"
#include "tests/check.h"
#include <stdlib.h>
#include <time.h>

// Times Draw_Line on typical line shapes. `make bench` builds it like the
// release (-O2, NDEBUG: no asserts, no sanitizers) and draws ~10M pixels per
// scenario; under `make test` it only does a small smoke run, whose timings
// mean nothing (-O0 + ASan). Usage: draw_line_benchmark_test [pixels per
// scenario]. Compare runs by ns/pixel; take the best of several repeats, the
// rest is noise from the machine.

enum { BENCH_WIDTH = 1024, BENCH_HEIGHT = 768, BENCH_REPEATS = 5 };

static const Color RED = 0xFF0000;

typedef struct {
    Point from;
    Point to;
} Segment;

typedef struct {
    const char *name;
    Segment segments[4096];
    int count;
} benchmarkCases;

static long budget_pixels = 100000;

static double now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1e9 + (double)ts.tv_nsec;
}

static long segment_pixels(Segment s) {
    int dx = abs(s.to.x - s.from.x);
    int dy = abs(s.to.y - s.from.y);
    return (dx > dy ? dx : dy) + 1;
}

static int should_draw_fast(const benchmarkCases *tc) {
    Framebuffer *fb = framebuffer_create(BENCH_WIDTH, BENCH_HEIGHT);
    CHECK_AND_FAIL(fb != NULL);

    long pixels_per_pass = 0;
    for (int i = 0; i < tc->count; i++)
        pixels_per_pass += segment_pixels(tc->segments[i]);
    long passes = budget_pixels / pixels_per_pass;
    if (passes < 1)
        passes = 1;

    double best_ns = 0;
    for (int repeat = 0; repeat < BENCH_REPEATS; repeat++) {
        double start = now_ns();
        for (long pass = 0; pass < passes; pass++)
            for (int i = 0; i < tc->count; i++)
                Draw_Line(fb, tc->segments[i].from, tc->segments[i].to, RED);
        double elapsed = now_ns() - start;
        if (repeat == 0 || elapsed < best_ns)
            best_ns = elapsed;
    }

    // Reading the pixels back keeps the compiler from dropping the drawing.
    Segment last = tc->segments[tc->count - 1];
    CHECK(fb->pixels[last.to.y * fb->width + last.to.x] == RED);

    double lines = (double)passes * tc->count;
    double pixels = (double)passes * pixels_per_pass;
    fprintf(stderr,
            "    %9.0f lines %11.0f pixels | %8.2f ns/line %7.3f ns/pixel "
            "%8.1f Mpixel/s\n",
            lines, pixels, best_ns / lines, best_ns / pixels,
            pixels / best_ns * 1e3);

    framebuffer_destroy(fb);
    return CHECK_RESULT();
}

static void add(benchmarkCases *tc, int x0, int y0, int x1, int y1) {
    tc->segments[tc->count++] = (Segment){{x0, y0, 0}, {x1, y1, 0}};
}

// Lines from the centre to every 4th border pixel: all directions and slopes,
// roughly what a wireframe of a spinning shape asks for.
static void add_star(benchmarkCases *tc) {
    int cx = BENCH_WIDTH / 2, cy = BENCH_HEIGHT / 2;
    for (int x = 0; x < BENCH_WIDTH; x += 4) {
        add(tc, cx, cy, x, 0);
        add(tc, cx, cy, x, BENCH_HEIGHT - 1);
    }
    for (int y = 0; y < BENCH_HEIGHT; y += 4) {
        add(tc, cx, cy, 0, y);
        add(tc, cx, cy, BENCH_WIDTH - 1, y);
    }
}

// Many 8-pixel lines: per-call overhead dominates, not the per-pixel loop.
static void add_short_lines(benchmarkCases *tc) {
    for (int y = 0; y + 8 < BENCH_HEIGHT; y += 16)
        for (int x = 0; x + 8 < BENCH_WIDTH; x += 16)
            add(tc, x, y, x + 7, y + 3);
}

int main(int argc, char **argv) {
    if (argc > 1)
        budget_pixels = atol(argv[1]);
    if (budget_pixels < 1)
        budget_pixels = 1;

    // Static: the segment arrays are too big for the stack.
    static benchmarkCases cases[] = {
        {"horizontal, full width", {{{0, 384, 0}, {1023, 384, 0}}}, 1},
        {"vertical, full height", {{{512, 0, 0}, {512, 767, 0}}}, 1},
        {"45 degree diagonal", {{{0, 0, 0}, {767, 767, 0}}}, 1},
        {"shallow", {{{0, 100, 0}, {1023, 400, 0}}}, 1},
        {"steep", {{{100, 0, 0}, {400, 767, 0}}}, 1},
        {"backwards (right to left, bottom to top)",
         {{{1023, 700, 0}, {0, 50, 0}}},
         1},
        {"single point", {{{10, 10, 0}, {10, 10, 0}}}, 1},
        {.name = "short 8-pixel lines"},
        {.name = "star: centre to the border"},
    };
    size_t count = sizeof cases / sizeof cases[0];
    add_short_lines(&cases[count - 2]);
    add_star(&cases[count - 1]);

    fprintf(stderr, "budget: %ld pixels per scenario, best of %d repeats\n",
            budget_pixels, BENCH_REPEATS);
    CHECK_EACH_CASE(cases, should_draw_fast);
    return CHECK_RESULT();
}
