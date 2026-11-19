// open, read and S_ISFIFO are POSIX, and -std=c17 hides them unless a feature
// macro asks for them. The test build passes this on the command line for
// fork(); the app build does not, so the file asks for itself.
#define _POSIX_C_SOURCE 200809L

#include "platform/stream.h"

#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

// Two 16-bit channels. The pipe carries no header, so this is agreed with
// the writer out of band -- mpd is told `format "44100:16:2"`.
enum { FRAME_BYTES = 4 };

// One read's worth. A frame at 30 fps is about 6 KB of stereo, so this takes
// the usual frame in two or three reads and a stall in a few more.
enum { READ_BYTES = 4096 };

struct Stream {
    int handle;
    float samples[STREAM_CAPACITY];
    int filled;
    // Blocks the last drain handed out, dropped at the start of the next one
    // rather than there and then, so the pointer it returned stays good.
    int handedOver;
    // A frame the pipe split across two reads: a pipe knows nothing about
    // frame boundaries, so a read can end in the middle of one.
    uint8_t spare[FRAME_BYTES - 1];
    int spareBytes;
};

static bool refuse(const char *path, const char *why) {
    fprintf(stderr, "ERROR: cannot follow the sound at %s: %s\n", path, why);
    return false;
}

// A regular file would read to its end once and then be indistinguishable
// from a paused player forever, so it is refused rather than shown as a
// visualizer that never moves.
static bool is_a_pipe(const char *path) {
    struct stat about;
    if (stat(path, &about) != 0)
        return refuse(path, strerror(errno));
    if (!S_ISFIFO(about.st_mode))
        return refuse(path, "that is not a pipe");
    return true;
}

Stream *Stream_Open(const char *path) {
    assert(path != NULL);

    if (!is_a_pipe(path))
        return NULL;

    // O_NONBLOCK on the read end of a pipe opens even when nobody is writing
    // yet, which is the whole point: the visualizer may start before the
    // player plays anything and must not wait for it.
    int opened = open(path, O_RDONLY | O_NONBLOCK);
    if (opened < 0) {
        refuse(path, strerror(errno));
        return NULL;
    }

    Stream *stream = calloc(1, sizeof *stream);
    if (stream == NULL) {
        close(opened);
        return NULL;
    }
    stream->handle = opened;
    return stream;
}

void Stream_Close(Stream *stream) {
    if (stream == NULL)
        return;
    close(stream->handle);
    free(stream);
}

static int16_t little_endian(const uint8_t *bytes) {
    return (int16_t)((uint16_t)bytes[0] | (uint16_t)bytes[1] << 8);
}

// Channels averaged rather than summed, so a frame at full scale on both
// sides comes out at full scale and not at twice it.
static float mono(const uint8_t *frame) {
    int sum = little_endian(frame) + little_endian(frame + 2);
    return (float)sum / 2.0f / 32768.0f;
}

static void drop_oldest(Stream *stream, int count) {
    if (count >= stream->filled) {
        stream->filled = 0;
        return;
    }
    memmove(stream->samples, stream->samples + count,
            (size_t)(stream->filled - count) * sizeof *stream->samples);
    stream->filled -= count;
}

// Takes `count` frames, keeping the newest when they cannot all fit: the
// newest sound is the one worth showing, which is the same decision the
// block cap makes a level up.
static void absorb(Stream *stream, const uint8_t *frames, int count) {
    if (count > STREAM_CAPACITY) {
        frames += (size_t)(count - STREAM_CAPACITY) * FRAME_BYTES;
        count = STREAM_CAPACITY;
    }
    int over = stream->filled + count - STREAM_CAPACITY;
    if (over > 0)
        drop_oldest(stream, over);

    for (int i = 0; i < count; i++)
        stream->samples[stream->filled++] =
            mono(frames + (size_t)i * FRAME_BYTES);
}

// One read, prefixed with whatever frame fragment the last one ended on.
// Returns false once the pipe has nothing more: a read of 0 means no process
// is writing (the player is stopped, or has not started), and EAGAIN means a
// writer is there but the pipe is empty. Neither is an error -- silence is an
// answer, and the pipe may well fill again a frame later.
static bool take_a_read(Stream *stream) {
    uint8_t bytes[READ_BYTES];
    int carried = stream->spareBytes;
    memcpy(bytes, stream->spare, (size_t)carried);

    ssize_t taken = read(stream->handle, bytes + carried, READ_BYTES - carried);
    if (taken <= 0) {
        if (taken < 0 && errno != EAGAIN && errno != EWOULDBLOCK)
            fprintf(stderr, "ERROR: cannot read the sound: %s\n",
                    strerror(errno));
        return false;
    }

    int available = carried + (int)taken;
    int frames = available / FRAME_BYTES;
    absorb(stream, bytes, frames);
    stream->spareBytes = available - frames * FRAME_BYTES;
    memcpy(stream->spare, bytes + (size_t)frames * FRAME_BYTES,
           (size_t)stream->spareBytes);

    // A short read means the pipe is empty now, so stop without paying for
    // the syscall that would say so.
    return available == READ_BYTES;
}

int Stream_Drain(Stream *stream, int blockSize, const float **outSamples) {
    assert(stream != NULL && outSamples != NULL);
    assert(blockSize > 0 && blockSize <= STREAM_MAX_BLOCK);

    drop_oldest(stream, stream->handedOver);
    stream->handedOver = 0;
    while (take_a_read(stream))
        ;

    int blocks = stream->filled / blockSize;
    if (blocks > STREAM_MAX_BLOCKS) {
        drop_oldest(stream, (blocks - STREAM_MAX_BLOCKS) * blockSize);
        blocks = STREAM_MAX_BLOCKS;
    }

    stream->handedOver = blocks * blockSize;
    *outSamples = stream->samples;
    return blocks;
}
