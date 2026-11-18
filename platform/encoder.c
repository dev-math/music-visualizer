// fork, pipe, dup2 and fdopen are POSIX, and -std=c17 hides them unless a
// feature macro asks for them. The test build passes this on the command
// line; the app build does not, so the file asks for itself.
#define _POSIX_C_SOURCE 200809L

#include "platform/encoder.h"

#include "draw/ppm.h"

#include <assert.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

struct Encoder {
    FILE *frames; // the write end of ffmpeg's standard input
    pid_t child;
};

static bool ffmpeg_is_installed(void) {
    if (system("command -v ffmpeg > /dev/null 2>&1") == 0)
        return true;
    fprintf(stderr, "ERROR: ffmpeg is not installed, so there is nothing to "
                    "encode with (rebuild the dev container with "
                    "`make dev-rebuild`)\n");
    return false;
}

// Starts ffmpeg with the read end of the pipe as its standard input. The
// child never comes back: it either becomes ffmpeg or leaves.
static pid_t spawn(char *const arguments[], int readEnd, int writeEnd) {
    pid_t child = fork();
    if (child != 0)
        return child;

    close(writeEnd);
    if (dup2(readEnd, STDIN_FILENO) == -1)
        _exit(127);
    close(readEnd);
    execvp("ffmpeg", arguments);
    perror("ffmpeg");
    _exit(127);
}

// The frame size travels in each PPM's own header, so ffmpeg is told the
// frame rate and nothing else about the picture. -shortest ends the file
// with whichever stream runs out first, so a render stopped early is still
// a watchable video rather than one with a long silent tail.
static bool start_ffmpeg(const char *outputPath, const char *audioPath, int fps,
                         pid_t *outChild, FILE **outFrames) {
    char rate[16];
    snprintf(rate, sizeof rate, "%d", fps);
    char *arguments[] = {"ffmpeg",     "-loglevel",
                         "error",      "-y",
                         "-f",         "image2pipe",
                         "-framerate", rate,
                         "-i",         "-",
                         "-i",         (char *)audioPath,
                         "-c:v",       "libx264",
                         "-pix_fmt",   "yuv420p",
                         "-crf",       "18",
                         "-c:a",       "aac",
                         "-shortest",  (char *)outputPath,
                         NULL};

    int ends[2];
    if (pipe(ends) != 0) {
        fprintf(stderr, "ERROR: cannot make a pipe for ffmpeg: %s\n",
                strerror(errno));
        return false;
    }

    *outChild = spawn(arguments, ends[0], ends[1]);
    close(ends[0]);
    *outFrames = *outChild > 0 ? fdopen(ends[1], "w") : NULL;
    if (*outFrames != NULL)
        return true;

    fprintf(stderr, "ERROR: cannot start ffmpeg: %s\n", strerror(errno));
    close(ends[1]);
    return false;
}

Encoder *Encoder_Open(const char *outputPath, const char *audioPath, int fps) {
    assert(outputPath != NULL && audioPath != NULL && fps > 0);

    if (!ffmpeg_is_installed())
        return NULL;

    // Without this, an ffmpeg that died would kill this program with
    // SIGPIPE on the next frame instead of letting the write report it.
    signal(SIGPIPE, SIG_IGN);

    pid_t child = -1;
    FILE *frames = NULL;
    if (!start_ffmpeg(outputPath, audioPath, fps, &child, &frames))
        return NULL;

    Encoder *encoder = calloc(1, sizeof *encoder);
    if (encoder == NULL) {
        fclose(frames);
        return NULL;
    }

    encoder->frames = frames;
    encoder->child = child;
    return encoder;
}

bool Encoder_WriteFrame(Encoder *encoder, const Framebuffer *fb) {
    assert(encoder != NULL && fb != NULL);

    if (PPM_Write(fb, encoder->frames) == 0)
        return true;

    fprintf(stderr, "ERROR: ffmpeg stopped taking frames: %s\n",
            strerror(errno));
    return false;
}

bool Encoder_Close(Encoder *encoder) {
    if (encoder == NULL)
        return false;

    // Closing the pipe is what tells ffmpeg the video has ended; only then
    // does it write the container's trailer and exit.
    bool flushed = fclose(encoder->frames) == 0;
    int status = 0;
    bool waited = waitpid(encoder->child, &status, 0) == encoder->child;
    free(encoder);

    if (!waited || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        fprintf(stderr, "ERROR: ffmpeg did not finish the video (exit %d)\n",
                waited && WIFEXITED(status) ? WEXITSTATUS(status) : -1);
        return false;
    }
    return flushed;
}
