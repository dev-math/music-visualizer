#include "effects/blur.h"
#include "tests/check.h"
#include <stdlib.h>
#include <time.h>

// Times the blur, the other effect that touches every pixel of every frame.
// Together with the feedback benchmark this is the per-frame effect budget:
// at 30 fps the whole chain has 33 ms. `make bench` builds it like the
// release (-O2, NDEBUG); under `make test` it is only smoke-run, where the
// timings mean nothing. Usage: blur_benchmark_test [pixels per scenario].

enum { BENCH_REPEATS = 5 };

static long budget_pixels = 100000;

typedef struct {
    const char *name;
    int width;
    int height;
} benchmarkCases;

static double now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1e9 + (double)ts.tv_nsec;
}

static int should_blur_fast(const benchmarkCases *tc) {
    Framebuffer *fb = Framebuffer_Create(tc->width, tc->height);
    Color *scratch = malloc((size_t)tc->width * tc->height * sizeof(Color));
    CHECK_AND_FAIL(fb != NULL && scratch != NULL);

    long pixelsPerFrame = (long)tc->width * tc->height;
    long frames = budget_pixels / pixelsPerFrame;
    if (frames < 1)
        frames = 1;

    double best = 0.0;
    for (int repeat = 0; repeat < BENCH_REPEATS; repeat++) {
        double started = now_ns();
        for (long frame = 0; frame < frames; frame++)
            Blur_Apply(fb, scratch);
        double elapsed = now_ns() - started;
        if (repeat == 0 || elapsed < best)
            best = elapsed;
    }

    double pixels = (double)frames * (double)pixelsPerFrame;
    fprintf(stderr, "    %8.2f ns/pixel  %7.2f ms/frame  (%ld frames)\n",
            best / pixels, best / frames / 1e6, frames);

    free(scratch);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

int main(int argc, char **argv) {
    if (argc > 1)
        budget_pixels = atol(argv[1]);
    if (budget_pixels < 1)
        budget_pixels = 1;

    static const benchmarkCases cases[] = {
        {"1024x768, the window size", 1024, 768},
        {"512x384, half resolution", 512, 384},
    };

    fprintf(stderr, "budget: %ld pixels per scenario, best of %d repeats\n",
            budget_pixels, BENCH_REPEATS);
    CHECK_EACH_CASE(cases, should_blur_fast);
    return CHECK_RESULT();
}
