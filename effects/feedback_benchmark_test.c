#include "effects/feedback.h"
#include "tests/check.h"
#include <stdlib.h>
#include <time.h>

// Times the feedback warp, which touches every pixel of every frame and is
// the one effect whose cost decides whether the visualizer holds 30 fps.
// `make bench` builds it like the release (-O2, NDEBUG) and warps ~10M pixels
// per scenario; under `make test` it is only smoke-run, where the timings
// mean nothing (-O0 + ASan). Usage: feedback_benchmark_test [pixels per
// scenario]. Compare runs by ns/pixel, best of several repeats.

enum { BENCH_WIDTH = 1024, BENCH_HEIGHT = 768, BENCH_REPEATS = 5 };

static long budget_pixels = 100000;

typedef struct {
    const char *name;
    FeedbackWarp warp;
} benchmarkCases;

static double now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1e9 + (double)ts.tv_nsec;
}

static int should_warp_fast(const benchmarkCases *tc) {
    Framebuffer *previous = Framebuffer_Create(BENCH_WIDTH, BENCH_HEIGHT);
    Framebuffer *fb = Framebuffer_Create(BENCH_WIDTH, BENCH_HEIGHT);
    CHECK_AND_FAIL(previous != NULL && fb != NULL);

    long pixelsPerFrame = (long)BENCH_WIDTH * BENCH_HEIGHT;
    long frames = budget_pixels / pixelsPerFrame;
    if (frames < 1)
        frames = 1;

    double best = 0.0;
    for (int repeat = 0; repeat < BENCH_REPEATS; repeat++) {
        double started = now_ns();
        for (long frame = 0; frame < frames; frame++)
            Feedback_Apply(fb, previous, tc->warp);
        double elapsed = now_ns() - started;
        if (repeat == 0 || elapsed < best)
            best = elapsed;
    }

    double pixels = (double)frames * (double)pixelsPerFrame;
    fprintf(stderr, "    %8.2f ns/pixel  %7.2f ms/frame  (%ld frames)\n",
            best / pixels, best / frames / 1e6, frames);

    Framebuffer_Destroy(fb);
    Framebuffer_Destroy(previous);
    return CHECK_RESULT();
}

int main(int argc, char **argv) {
    if (argc > 1)
        budget_pixels = atol(argv[1]);
    if (budget_pixels < 1)
        budget_pixels = 1;

    static const benchmarkCases cases[] = {
        {"zoom only", {.zoom = 1.02f, .radians = 0.0f, .decay = 0.94f}},
        {"zoom and turn", {.zoom = 1.02f, .radians = 0.03f, .decay = 0.94f}},
        {"wide zoom", {.zoom = 1.30f, .radians = 0.0f, .decay = 0.94f}},
        {"no warp at all", {.zoom = 1.0f, .radians = 0.0f, .decay = 1.0f}},
    };

    fprintf(stderr, "budget: %ld pixels per scenario, best of %d repeats\n",
            budget_pixels, BENCH_REPEATS);
    CHECK_EACH_CASE(cases, should_warp_fast);
    return CHECK_RESULT();
}
