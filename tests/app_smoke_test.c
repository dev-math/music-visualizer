// End-to-end smoke test: runs the real app binary headless (SDL's dummy video
// driver needs no display), asks it to quit and expects a clean exit. SDL turns
// SIGINT and SIGTERM into SDL_EVENT_QUIT, the same event closing the window
// sends, so this goes through the app's own quit handling. The debug build has
// ASan/UBSan, so memory errors and leaks in init, the main loop or cleanup make
// it exit non-zero and fail here.
#include "tests/check.h"

#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

// make test runs from the repo root and builds the app before this test.
static const char *const APP_BIN = "build/debug/visualizer";
static const char *const MODEL = "tests/octahedron.obj";
static const int TIMEOUT_MS = 10 * 1000;
static const int POLL_MS = 10;

typedef struct {
    const char *name;
    int signal;
    int run_ms;        // how long the main loop runs before the quit request
    const char *track; // NULL runs without music, on the idle animation
} SmokeCase;

static void sleep_ms(int ms) {
    struct timespec t = {ms / 1000, (long)(ms % 1000) * 1000 * 1000};
    nanosleep(&t, NULL);
}

// True once the process catches sig, read from the SigCgt mask in
// /proc/<pid>/status. SDL installs its handlers in SDL_Init; a signal sent
// before that would kill the app instead of reaching its event loop.
static int catches_signal(pid_t pid, int sig) {
    char path[64];
    snprintf(path, sizeof path, "/proc/%d/status", (int)pid);
    FILE *file = fopen(path, "r");
    if (file == NULL)
        return 0;
    char line[256];
    unsigned long long caught = 0;
    while (fgets(line, sizeof line, file) != NULL) {
        if (strncmp(line, "SigCgt:", 7) == 0) {
            caught = strtoull(line + 7, NULL, 16);
            break;
        }
    }
    fclose(file);
    return (caught >> (sig - 1)) & 1;
}

// Polls until the child exits and returns its wait status, or -1 if it is
// still running after TIMEOUT_MS (then it is killed).
static int wait_for_exit(pid_t pid) {
    for (int waited = 0; waited < TIMEOUT_MS; waited += POLL_MS) {
        int status;
        if (waitpid(pid, &status, WNOHANG) == pid)
            return status;
        sleep_ms(POLL_MS);
    }
    kill(pid, SIGKILL);
    waitpid(pid, NULL, 0);
    return -1;
}

// Starts the app headless, or -1 if it could not be forked. The child never
// returns: it either becomes the app or exits 127.
static pid_t start_app_argv(char *const argv[]) {
    pid_t pid = fork();
    if (pid != 0)
        return pid;

    setenv("SDL_VIDEO_DRIVER", "dummy", 1);
    setenv("SDL_AUDIO_DRIVER", "dummy", 1);
    execv(APP_BIN, argv);
    perror(APP_BIN);
    _exit(127);
}

static pid_t start_app(const char *track) {
    char *playing[] = {(char *)APP_BIN, (char *)track, "--model", (char *)MODEL,
                       NULL};
    char *silent[] = {(char *)APP_BIN, "--model", (char *)MODEL, NULL};
    return start_app_argv(track != NULL ? playing : silent);
}

static int should_exit_cleanly_on_quit(const SmokeCase *c) {
    pid_t pid = start_app(c->track);
    CHECK_AND_FAIL(pid != -1);

    int waited = 0;
    while (!catches_signal(pid, c->signal) && waited < TIMEOUT_MS &&
           waitpid(pid, NULL, WNOHANG) == 0) {
        sleep_ms(POLL_MS);
        waited += POLL_MS;
    }
    int ready = catches_signal(pid, c->signal);
    if (!ready)
        fprintf(stderr, "    the app never installed SDL's quit handler\n");
    else {
        sleep_ms(c->run_ms);
        kill(pid, c->signal);
    }

    int status = wait_for_exit(pid);
    CHECK_AND_FAIL(ready);
    CHECK_AND_FAIL(status != -1);
    CHECK_AND_FAIL(WIFEXITED(status));
    CHECK(WEXITSTATUS(status) == 0);
    return CHECK_RESULT();
}

// A show is as long as its music: nobody asked to stop here, so the only way
// this exits is the app noticing the track ran out. The fixture is half a
// second long, well inside TIMEOUT_MS.
static int should_exit_when_the_track_ends(void) {
    pid_t pid = start_app("tests/fixtures/tone440.mp3");
    CHECK_AND_FAIL(pid != -1);

    int status = wait_for_exit(pid);
    CHECK_AND_FAIL(status != -1);
    CHECK_AND_FAIL(WIFEXITED(status));
    CHECK(WEXITSTATUS(status) == 0);
    return CHECK_RESULT();
}

// Rendering goes through ffmpeg, which lives in the dev image; an image
// built before it was added there still has to be able to run the suite.
static bool ffmpeg_is_installed(void) {
    return system("command -v ffmpeg > /dev/null 2>&1") == 0;
}

static long file_size(const char *path) {
    FILE *file = fopen(path, "rb");
    if (file == NULL)
        return -1;
    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    fclose(file);
    return size;
}

// The whole of render mode, from a real file in to a real file out: no
// window, no audio device, and it stops itself at the end of the music.
static int should_render_a_track_to_a_video(void) {
    if (!ffmpeg_is_installed()) {
        fprintf(stderr, "    SKIP: ffmpeg is not installed in this image\n");
        return CHECK_RESULT();
    }

    static const char *const VIDEO = "build/tests/app_smoke_out.mp4";
    char *argv[] = {(char *)APP_BIN,
                    "tests/fixtures/tone440.mp3",
                    "--render",
                    (char *)VIDEO,
                    "--model",
                    (char *)MODEL,
                    NULL};
    pid_t pid = start_app_argv(argv);
    CHECK_AND_FAIL(pid != -1);

    int status = wait_for_exit(pid);
    CHECK_AND_FAIL(status != -1);
    CHECK_AND_FAIL(WIFEXITED(status));
    CHECK(WEXITSTATUS(status) == 0);
    CHECK(file_size(VIDEO) > 0);
    remove(VIDEO);
    return CHECK_RESULT();
}

// Arguments it must turn down rather than start on, so a typo cannot end up
// looking like a working run with no music in it.
typedef struct {
    const char *name;
    const char *first;
    const char *second; // NULL leaves it off the command line
} RefusedCase;

static int should_refuse_the_arguments(const RefusedCase *c) {
    char *argv[] = {(char *)APP_BIN, (char *)c->first, (char *)c->second, NULL};
    pid_t pid = start_app_argv(argv);
    CHECK_AND_FAIL(pid != -1);

    int status = wait_for_exit(pid);
    CHECK_AND_FAIL(status != -1);
    CHECK_AND_FAIL(WIFEXITED(status));
    CHECK(WEXITSTATUS(status) != 0);
    return CHECK_RESULT();
}

int main(void) {
    // The dummy driver presents through SDL's software renderer. The offscreen
    // driver goes through EGL/Mesa instead, whose leaks LeakSanitizer reports
    // (with unresolvable stacks) and would fail every run.
    // The dummy audio driver consumes the queue without a sound card, so
    // decoding, playback bookkeeping and the FFT all run here too.
    SmokeCase cases[] = {
        {.name = "SIGTERM right after startup", .signal = SIGTERM, .run_ms = 0},
        {.name = "SIGINT after running a while",
         .signal = SIGINT,
         .run_ms = 500},
        {.name = "playing a track",
         .signal = SIGTERM,
         .run_ms = 500,
         .track = "tests/fixtures/tone440.mp3"},
    };
    CHECK_EACH_CASE(cases, should_exit_cleanly_on_quit);
    CHECK_RUN(should_exit_when_the_track_ends);

    static const RefusedCase refused[] = {
        {.name = "an unknown option", .first = "--zoom"},
        {.name = "--model with no path", .first = "--model"},
        {.name = "a track that cannot be decoded", .first = "no-such-file.mp3"},
        {.name = "two tracks", .first = "one.mp3", .second = "two.mp3"},
        {.name = "--mpd with nowhere to look", .first = "--mpd"},
        {.name = "--library on its own",
         .first = "--library",
         .second = "/music"},
        {.name = "--mpd and a track of its own",
         .first = "--mpd",
         .second = "track.mp3"},
        {.name = "--render with no track to render",
         .first = "--render",
         .second = "out.mp4"},
        {.name = "a seed that is not a number",
         .first = "--seed",
         .second = "soon"},
    };
    CHECK_EACH_CASE(refused, should_refuse_the_arguments);
    CHECK_RUN(should_render_a_track_to_a_video);
    return CHECK_RESULT();
}
