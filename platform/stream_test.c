#include "platform/stream.h"

#include "tests/check.h"

#include <fcntl.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

// Small enough that a whole test's worth of blocks fits in a pipe's own
// buffer (64 KiB on Linux), so the writes below never block waiting for a
// reader that only runs between them.
enum { BLOCK = 8 };

// A real named pipe in a directory of its own, because the thing under test
// is precisely the behaviour of a pipe: opening one nobody writes to, reading
// nothing from it, and getting a write in pieces. A fake file descriptor
// would test the arithmetic and none of that.
typedef struct {
    char directory[64];
    char pipe[96];
    int writeEnd;
} FakePipe;

static bool fake_pipe_create(FakePipe *fake) {
    snprintf(fake->directory, sizeof fake->directory,
             "/tmp/stream_test_XXXXXX");
    if (mkdtemp(fake->directory) == NULL)
        return false;
    snprintf(fake->pipe, sizeof fake->pipe, "%s/sound.fifo", fake->directory);
    fake->writeEnd = -1;
    return mkfifo(fake->pipe, 0600) == 0;
}

// Opened only once a reader exists, because opening the write end of a pipe
// with no reader blocks for one.
static bool fake_pipe_open_write(FakePipe *fake) {
    fake->writeEnd = open(fake->pipe, O_WRONLY | O_NONBLOCK);
    return fake->writeEnd >= 0;
}

static void fake_pipe_destroy(FakePipe *fake) {
    if (fake->writeEnd >= 0)
        close(fake->writeEnd);
    unlink(fake->pipe);
    rmdir(fake->directory);
}

// One stereo frame as the pipe carries it: two 16-bit little-endian samples,
// left then right.
static void put_frame(uint8_t *out, int left, int right) {
    out[0] = (uint8_t)(left & 0xFF);
    out[1] = (uint8_t)((left >> 8) & 0xFF);
    out[2] = (uint8_t)(right & 0xFF);
    out[3] = (uint8_t)((right >> 8) & 0xFF);
}

// `count` frames whose left and right channels both hold value(i), so the
// mono mix of frame i is simply value(i) scaled.
static int write_ramp(FakePipe *fake, int from, int count) {
    uint8_t bytes[4 * 64];
    int written = 0;
    while (written < count) {
        int batch = count - written < 64 ? count - written : 64;
        for (int i = 0; i < batch; i++) {
            int level = (from + written + i) * 256;
            put_frame(bytes + 4 * i, level, level);
        }
        ssize_t sent = write(fake->writeEnd, bytes, (size_t)batch * 4);
        if (sent != (ssize_t)batch * 4)
            return written;
        written += batch;
    }
    return written;
}

// What write_ramp's frame i must come out as: both channels hold i * 256, so
// the mix is that over the 16-bit full scale.
static float ramp_sample(int index) { return (float)(index * 256) / 32768.0f; }

static bool close_enough(float got, float wanted) {
    return fabsf(got - wanted) < 1e-5f;
}

static int should_refuse_a_path_that_is_not_a_pipe(void) {
    FakePipe fake;
    CHECK_AND_FAIL(fake_pipe_create(&fake));

    char regular[128];
    snprintf(regular, sizeof regular, "%s/plain.raw", fake.directory);
    FILE *file = fopen(regular, "wb");
    CHECK_AND_FAIL(file != NULL);
    fclose(file);

    // A regular file reads to its end once and then looks exactly like a
    // paused player forever, which is worth refusing rather than showing.
    CHECK(Stream_Open(regular) == NULL);
    CHECK(Stream_Open("/tmp/stream_test_nothing_here.fifo") == NULL);

    unlink(regular);
    fake_pipe_destroy(&fake);
    return CHECK_RESULT();
}

static int should_read_nothing_from_a_pipe_nobody_writes(void) {
    FakePipe fake;
    CHECK_AND_FAIL(fake_pipe_create(&fake));

    // The point of opening without blocking: the visualizer may well start
    // before the player plays anything, and must not wait for it.
    Stream *stream = Stream_Open(fake.pipe);
    CHECK_AND_FAIL(stream != NULL);

    const float *samples = NULL;
    CHECK(Stream_Drain(stream, BLOCK, &samples) == 0);

    Stream_Close(stream);
    fake_pipe_destroy(&fake);
    return CHECK_RESULT();
}

static int should_turn_stereo_bytes_into_mono_blocks(void) {
    FakePipe fake;
    CHECK_AND_FAIL(fake_pipe_create(&fake));
    Stream *stream = Stream_Open(fake.pipe);
    CHECK_AND_FAIL(stream != NULL);
    CHECK_AND_FAIL(fake_pipe_open_write(&fake));

    CHECK_AND_FAIL(write_ramp(&fake, 0, 2 * BLOCK) == 2 * BLOCK);

    const float *samples = NULL;
    CHECK_AND_FAIL(Stream_Drain(stream, BLOCK, &samples) == 2);
    CHECK_AND_FAIL(samples != NULL);
    for (int i = 0; i < 2 * BLOCK; i++)
        CHECK_AND_FAIL(close_enough(samples[i], ramp_sample(i)));

    Stream_Close(stream);
    fake_pipe_destroy(&fake);
    return CHECK_RESULT();
}

static int should_keep_a_partial_block_for_the_next_drain(void) {
    FakePipe fake;
    CHECK_AND_FAIL(fake_pipe_create(&fake));
    Stream *stream = Stream_Open(fake.pipe);
    CHECK_AND_FAIL(stream != NULL);
    CHECK_AND_FAIL(fake_pipe_open_write(&fake));

    // One block and a bit: the bit must wait rather than be rounded away.
    CHECK_AND_FAIL(write_ramp(&fake, 0, BLOCK + 3) == BLOCK + 3);
    const float *samples = NULL;
    CHECK_AND_FAIL(Stream_Drain(stream, BLOCK, &samples) == 1);
    for (int i = 0; i < BLOCK; i++)
        CHECK_AND_FAIL(close_enough(samples[i], ramp_sample(i)));

    // Nothing more has arrived, so there is still no whole block.
    CHECK(Stream_Drain(stream, BLOCK, &samples) == 0);

    // The rest of that block arrives, and the block it completes must start
    // with the three samples carried over -- neither lost nor repeated.
    CHECK_AND_FAIL(write_ramp(&fake, BLOCK + 3, BLOCK - 3) == BLOCK - 3);
    CHECK_AND_FAIL(Stream_Drain(stream, BLOCK, &samples) == 1);
    for (int i = 0; i < BLOCK; i++)
        CHECK_AND_FAIL(close_enough(samples[i], ramp_sample(BLOCK + i)));

    Stream_Close(stream);
    fake_pipe_destroy(&fake);
    return CHECK_RESULT();
}

static int should_carry_bytes_split_across_two_writes(void) {
    FakePipe fake;
    CHECK_AND_FAIL(fake_pipe_create(&fake));
    Stream *stream = Stream_Open(fake.pipe);
    CHECK_AND_FAIL(stream != NULL);
    CHECK_AND_FAIL(fake_pipe_open_write(&fake));

    // A frame is four bytes and a pipe knows nothing about that, so a drain
    // can land in the middle of one. Here the last frame of a block arrives
    // one byte at a time.
    uint8_t bytes[4 * BLOCK];
    for (int i = 0; i < BLOCK; i++)
        put_frame(bytes + 4 * i, i * 256, i * 256);

    CHECK_AND_FAIL(write(fake.writeEnd, bytes, sizeof bytes - 3) ==
                   (ssize_t)sizeof bytes - 3);
    const float *samples = NULL;
    CHECK(Stream_Drain(stream, BLOCK, &samples) == 0);

    CHECK_AND_FAIL(write(fake.writeEnd, bytes + sizeof bytes - 3, 3) == 3);
    CHECK_AND_FAIL(Stream_Drain(stream, BLOCK, &samples) == 1);
    for (int i = 0; i < BLOCK; i++)
        CHECK_AND_FAIL(close_enough(samples[i], ramp_sample(i)));

    Stream_Close(stream);
    fake_pipe_destroy(&fake);
    return CHECK_RESULT();
}

static int should_skip_a_backlog_instead_of_catching_up(void) {
    FakePipe fake;
    CHECK_AND_FAIL(fake_pipe_create(&fake));
    Stream *stream = Stream_Open(fake.pipe);
    CHECK_AND_FAIL(stream != NULL);
    CHECK_AND_FAIL(fake_pipe_open_write(&fake));

    // Far more than one drain hands over: the oldest must go, because
    // analysing a backlog costs more than the frame it was meant to serve.
    int blocks = STREAM_MAX_BLOCKS + 3;
    CHECK_AND_FAIL(write_ramp(&fake, 0, blocks * BLOCK) == blocks * BLOCK);

    const float *samples = NULL;
    CHECK_AND_FAIL(Stream_Drain(stream, BLOCK, &samples) == STREAM_MAX_BLOCKS);

    // And what survives is the NEWEST sound, not the first of it.
    int dropped = (blocks - STREAM_MAX_BLOCKS) * BLOCK;
    for (int i = 0; i < STREAM_MAX_BLOCKS * BLOCK; i++)
        CHECK_AND_FAIL(close_enough(samples[i], ramp_sample(dropped + i)));

    Stream_Close(stream);
    fake_pipe_destroy(&fake);
    return CHECK_RESULT();
}

static int should_abort_on_a_block_it_cannot_hold(void) {
    FakePipe fake;
    CHECK_AND_FAIL(fake_pipe_create(&fake));
    Stream *stream = Stream_Open(fake.pipe);
    CHECK_AND_FAIL(stream != NULL);

    const float *samples = NULL;
    CHECK_ABORTS(Stream_Drain(stream, 0, &samples));
    CHECK_ABORTS(Stream_Drain(stream, STREAM_MAX_BLOCK + 1, &samples));
    CHECK_ABORTS(Stream_Drain(stream, BLOCK, NULL));
    CHECK_ABORTS(Stream_Drain(NULL, BLOCK, &samples));
    CHECK_ABORTS(Stream_Open(NULL));

    Stream_Close(stream);
    fake_pipe_destroy(&fake);
    return CHECK_RESULT();
}

int main(void) {
    CHECK_RUN(should_refuse_a_path_that_is_not_a_pipe);
    CHECK_RUN(should_read_nothing_from_a_pipe_nobody_writes);
    CHECK_RUN(should_turn_stereo_bytes_into_mono_blocks);
    CHECK_RUN(should_keep_a_partial_block_for_the_next_drain);
    CHECK_RUN(should_carry_bytes_split_across_two_writes);
    CHECK_RUN(should_skip_a_backlog_instead_of_catching_up);
    CHECK_RUN(should_abort_on_a_block_it_cannot_hold);
    return CHECK_RESULT();
}
