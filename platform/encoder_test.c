#include "draw/framebuffer.h"
#include "platform/encoder.h"
#include "tests/check.h"

#include <stdio.h>
#include <stdlib.h>

enum { WIDTH = 64, HEIGHT = 48, FPS = 30, FRAMES = 20 };

static const char *const TRACK = "tests/fixtures/tone440.mp3";
static const char *const OUTPUT = "build/platform/encoder_test_out.mp4";

// ffmpeg lives in the dev image, but an image built before it was added
// there still has to be able to run the suite.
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

// Something that is not a flat colour, so an encoder that dropped the pixels
// would still produce a file but not this one.
static void paint(Framebuffer *fb, int frame) {
    Framebuffer_Clear(fb, BLACK);
    for (int y = 0; y < HEIGHT; y++)
        for (int x = 0; x < WIDTH; x++)
            if ((x + y + frame) % 8 < 4)
                Framebuffer_PutPixel(fb, (Pixel){x, y}, 0x00FF99);
}

static int should_write_a_video_with_the_audio_in_it(void) {
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(fb != NULL);

    Encoder *encoder = Encoder_Open(OUTPUT, TRACK, FPS);
    if (encoder == NULL) {
        Framebuffer_Destroy(fb);
        CHECK_AND_FAIL(encoder != NULL);
    }

    bool written = true;
    for (int frame = 0; frame < FRAMES && written; frame++) {
        paint(fb, frame);
        written = Encoder_WriteFrame(encoder, fb);
    }

    bool finished = Encoder_Close(encoder);
    Framebuffer_Destroy(fb);

    CHECK(written);
    CHECK(finished);
    CHECK(file_size(OUTPUT) > 0);
    remove(OUTPUT);
    return CHECK_RESULT();
}

// ffmpeg cannot mux audio it cannot read, so it exits unhappily -- and that
// has to reach the caller rather than leaving a truncated file behind
// looking like a finished render.
static int should_report_an_encoder_that_failed(void) {
    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(fb != NULL);

    Encoder *encoder = Encoder_Open(OUTPUT, "no-such-track.mp3", FPS);
    if (encoder == NULL) {
        Framebuffer_Destroy(fb);
        CHECK_AND_FAIL(encoder != NULL);
    }

    paint(fb, 0);
    Encoder_WriteFrame(encoder, fb); // may or may not get there first
    CHECK(!Encoder_Close(encoder));

    Framebuffer_Destroy(fb);
    remove(OUTPUT);
    return CHECK_RESULT();
}

static int should_survive_closing_nothing(void) {
    CHECK(!Encoder_Close(NULL));
    return CHECK_RESULT();
}

int main(void) {
    if (!ffmpeg_is_installed()) {
        fprintf(stderr, "SKIP: ffmpeg is not installed in this image; "
                        "rebuild it (make dev-rebuild) to run these\n");
        return 0;
    }

    CHECK_RUN(should_write_a_video_with_the_audio_in_it);
    CHECK_RUN(should_report_an_encoder_that_failed);
    CHECK_RUN(should_survive_closing_nothing);
    return CHECK_RESULT();
}
