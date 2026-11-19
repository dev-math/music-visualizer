#include "app/follow.h"
#include "core/features.h"
#include "platform/mpd.h"
#include "tests/check.h"

#include <fcntl.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

// Nobody is listening on port 1, which is the normal case of MPD not running
// yet, and this path is no pipe: the show has to go on, idling, and keep its
// own time.
static int should_idle_without_a_server(void) {
    Follow *follow = Follow_Create("127.0.0.1", 1, "/nowhere/mpd.fifo");
    CHECK_AND_FAIL(follow != NULL);

    FrameSource source = Follow_Source(follow);
    CHECK_AND_FAIL(source.Next != NULL);

    for (int frame = 0; frame < 3; frame++) {
        FrameParams params = {0};
        CHECK_AND_FAIL(source.Next(source.state, &params));
        CHECK(params.seconds >= 0.0f);

        // The idle animation is a known function of time, so this says
        // "nothing was measured" rather than merely "something came back".
        AudioFeatures idle = Features_Idle(params.seconds);
        CHECK(params.audio.bass == idle.bass);
        CHECK(params.audio.mid == idle.mid);
        CHECK(params.audio.treble == idle.treble);
    }

    Follow_Destroy(follow);
    return CHECK_RESULT();
}

// A pipe standing in for mpd's fifo output, carrying interleaved 16-bit
// little-endian stereo exactly as mpd is configured to write it. There is no
// server behind it, which is the point: the sound and the song's name arrive
// by two separate routes, and this one works on its own.
typedef struct {
    char directory[64];
    char pipe[96];
    int writeEnd;
} FakeOutput;

static bool fake_output_create(FakeOutput *fake) {
    snprintf(fake->directory, sizeof fake->directory,
             "/tmp/follow_test_XXXXXX");
    if (mkdtemp(fake->directory) == NULL)
        return false;
    snprintf(fake->pipe, sizeof fake->pipe, "%s/mpd.fifo", fake->directory);
    fake->writeEnd = -1;
    return mkfifo(fake->pipe, 0600) == 0;
}

static void fake_output_destroy(FakeOutput *fake) {
    if (fake->writeEnd >= 0)
        close(fake->writeEnd);
    unlink(fake->pipe);
    rmdir(fake->directory);
}

// A loud 60 Hz tone, which lands in the bass band.
static bool fake_output_play(FakeOutput *fake, int frames) {
    fake->writeEnd = open(fake->pipe, O_WRONLY | O_NONBLOCK);
    if (fake->writeEnd < 0)
        return false;

    for (int frame = 0; frame < frames; frame++) {
        double turn = 2.0 * 3.14159265358979 * 60.0 * frame / 44100.0;
        int16_t level = (int16_t)(sin(turn) * 0.9 * 32767.0);
        uint8_t bytes[4] = {
            (uint8_t)(level & 0xFF), (uint8_t)(level >> 8 & 0xFF),
            (uint8_t)(level & 0xFF), (uint8_t)(level >> 8 & 0xFF)};
        if (write(fake->writeEnd, bytes, sizeof bytes) != (ssize_t)sizeof bytes)
            return false;
    }
    return true;
}

// The whole point of following a player through its output: no song file is
// opened, no library path is known, and the scene still reacts to the music.
static int should_measure_the_sound_arriving_through_the_pipe(void) {
    FakeOutput fake;
    CHECK_AND_FAIL(fake_output_create(&fake));

    Follow *follow = Follow_Create("127.0.0.1", 1, fake.pipe);
    CHECK_AND_FAIL(follow != NULL);
    FrameSource source = Follow_Source(follow);

    // The first frame is what opens the pipe's read end, and a pipe's write
    // end cannot be opened before then.
    FrameParams first = {0};
    CHECK_AND_FAIL(source.Next(source.state, &first));
    AudioFeatures idle = Features_Idle(first.seconds);
    CHECK(first.audio.bass == idle.bass);

    CHECK_AND_FAIL(fake_output_play(&fake, 2 * FEATURES_WINDOW));

    FrameParams playing = {0};
    CHECK_AND_FAIL(source.Next(source.state, &playing));
    CHECK(playing.audio.bass > 0.3f);
    CHECK(playing.samples != NULL);
    CHECK(playing.sampleCount == FEATURES_WINDOW);

    Follow_Destroy(follow);
    fake_output_destroy(&fake);
    return CHECK_RESULT();
}

// Sound that stops arriving is a player that paused, stopped or went away.
// All three have to come back to the idle animation rather than leave the
// last window of music on screen for as long as the show runs.
static int should_idle_once_the_sound_stops_arriving(void) {
    FakeOutput fake;
    CHECK_AND_FAIL(fake_output_create(&fake));

    Follow *follow = Follow_Create("127.0.0.1", 1, fake.pipe);
    CHECK_AND_FAIL(follow != NULL);
    FrameSource source = Follow_Source(follow);

    FrameParams params = {0};
    CHECK_AND_FAIL(source.Next(source.state, &params));
    CHECK_AND_FAIL(fake_output_play(&fake, 2 * FEATURES_WINDOW));
    CHECK_AND_FAIL(source.Next(source.state, &params));
    CHECK_AND_FAIL(params.audio.bass > 0.3f);

    // Nothing more is written, and the half second the pipe is allowed to
    // stay empty passes.
    struct timespec half = {.tv_sec = 0, .tv_nsec = 600 * 1000 * 1000};
    nanosleep(&half, NULL);

    FrameParams after = {0};
    CHECK_AND_FAIL(source.Next(source.state, &after));
    AudioFeatures idle = Features_Idle(after.seconds);
    CHECK(after.audio.bass == idle.bass);
    CHECK(after.audio.mid == idle.mid);

    Follow_Destroy(follow);
    fake_output_destroy(&fake);
    return CHECK_RESULT();
}

static int should_survive_a_destroy_of_nothing(void) {
    Follow_Destroy(NULL);
    CHECK(true);
    return CHECK_RESULT();
}

int main(void) {
    CHECK_RUN(should_idle_without_a_server);
    CHECK_RUN(should_measure_the_sound_arriving_through_the_pipe);
    CHECK_RUN(should_idle_once_the_sound_stops_arriving);
    CHECK_RUN(should_survive_a_destroy_of_nothing);
    return CHECK_RESULT();
}
