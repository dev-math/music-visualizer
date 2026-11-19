#ifndef PLATFORM_STREAM_H
#define PLATFORM_STREAM_H

#include <stdbool.h>

// Live sound arriving through a named pipe, as mono samples ready to analyse.
//
// This is the other way to follow a player, beside decoding its song file:
// mpd's `fifo` output writes the samples it is playing into a pipe, so a
// reader hears exactly what comes out of the speakers -- seeks, crossfades
// and all -- without opening a single song file. Nothing here knows about
// mpd, though: it is a pipe carrying interleaved 16-bit little-endian stereo
// at a rate the writer and the reader have agreed on out of band, because raw
// samples carry no header to learn it from.
//
// A pipe is not a file. There is no seeking, no length and no position; the
// only thing available is whatever has arrived since the last look. That is
// why the drain below is the whole interface.
enum {
    // Mono samples the stream holds at most. The pipe itself buffers about a
    // third of a second, so this only has to span a few frames.
    STREAM_CAPACITY = 8192,

    // Blocks one drain hands over at most. Falling behind is handled by
    // skipping rather than by catching up: analysing a backlog costs more
    // than the frame it was meant to serve, and the newest sound is the one
    // worth showing. Four matches what the feature tracker will walk.
    STREAM_MAX_BLOCKS = 4,

    // The longest block a drain may ask for, leaving room for the remainder
    // that does not fill one.
    STREAM_MAX_BLOCK = STREAM_CAPACITY / (STREAM_MAX_BLOCKS + 1),
};

typedef struct Stream Stream;

// Opens the pipe at `path` for reading, without blocking: a pipe nobody is
// writing to yet is still opened successfully and simply reads empty, which
// is what makes it safe to open before the player starts playing.
//
// Returns NULL with the reason printed when the path cannot be opened or is
// not a pipe -- a regular file would read to its end once and then look
// exactly like silence, which is worth refusing loudly rather than showing as
// a visualizer that never moves.
Stream *Stream_Open(const char *path);

void Stream_Close(Stream *stream);

// Takes everything waiting in the pipe and hands back whole blocks of
// `blockSize` mono samples: *outSamples points at the returned number of
// blocks, laid out end to end, oldest first, valid until the next drain.
//
// Returns 0 when less than a whole block has arrived, which is the ordinary
// answer while the player is paused or between frames. Samples that do not
// fill a block are kept for the next drain, so no sample is ever analysed
// twice or skipped -- which matters because the measure of a band is a
// comparison against its own recent average, and feeding it the same window
// twice would tell it the music got louder.
//
// `blockSize` must be positive and at most STREAM_MAX_BLOCK; anything else is
// a caller bug and asserts.
int Stream_Drain(Stream *stream, int blockSize, const float **outSamples);

#endif
