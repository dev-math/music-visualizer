// End-to-end smoke test: runs the real app binary headless (SDL's dummy video
// driver needs no display) for a few frames and expects a
// clean exit. The debug build has ASan/UBSan, so memory errors and leaks in
// init, the main loop or cleanup make it exit non-zero and fail here.
#include "tests/check.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

// make test runs from the repo root and builds the app before this test.
static const char *const APP_BIN = "build/debug/visualizer";
static const int TIMEOUT_SECONDS = 10;

typedef struct {
    const char *name;
    const char *video_driver;
    const char *frames;
} SmokeCase;

// Runs the app with the case's environment and returns its wait status, or -1
// if it had to be killed after TIMEOUT_SECONDS.
static int run_app(const SmokeCase *c) {
    pid_t pid = fork();
    if (pid == 0) {
        setenv("SDL_VIDEO_DRIVER", c->video_driver, 1);
        setenv("VISUALIZER_FRAMES", c->frames, 1);
        execl(APP_BIN, APP_BIN, (char *)NULL);
        perror(APP_BIN);
        _exit(127);
    }

    const struct timespec poll_interval = {0, 10 * 1000 * 1000};
    for (int waited_ms = 0; waited_ms < TIMEOUT_SECONDS * 1000;
         waited_ms += 10) {
        int status;
        if (waitpid(pid, &status, WNOHANG) == pid) {
            return status;
        }
        nanosleep(&poll_interval, NULL);
    }
    kill(pid, SIGKILL);
    waitpid(pid, NULL, 0);
    return -1;
}

static int should_exit_cleanly_after_n_frames(const SmokeCase *c) {
    int status = run_app(c);
    CHECK_AND_FAIL(status != -1);
    CHECK_AND_FAIL(WIFEXITED(status));
    CHECK(WEXITSTATUS(status) == 0);
    return CHECK_RESULT();
}

int main(void) {
    // The dummy driver presents through SDL's software renderer. The offscreen
    // driver goes through EGL/Mesa instead, whose leaks LeakSanitizer reports
    // (with unresolvable stacks) and would fail every run.
    SmokeCase cases[] = {
        {.name = "one frame", .video_driver = "dummy", .frames = "1"},
        {.name = "many frames", .video_driver = "dummy", .frames = "30"},
    };
    CHECK_EACH_CASE(cases, should_exit_cleanly_after_n_frames);
    return CHECK_RESULT();
}
