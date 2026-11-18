#ifndef PLATFORM_ENCODER_H
#define PLATFORM_ENCODER_H

#include "draw/framebuffer.h"
#include <stdbool.h>

// Frames out to a video file. Each one goes down a pipe as a PPM -- the same
// writer the draw tests dump images with -- and ffmpeg encodes the stream and
// muxes the original audio back in alongside it. This is the one place the
// program hands work to a program outside it; everything in the picture is
// still drawn here.
//
// ffmpeg runs as a child process, not through a shell, so paths with spaces,
// quotes or colons in them need no escaping and cannot turn into commands.
typedef struct Encoder Encoder;

// Starts ffmpeg writing outputPath at this frame rate, taking the
// video from this program and the audio from audioPath. Prints the reason and
// returns NULL if ffmpeg is not installed or the child could not be started.
Encoder *Encoder_Open(const char *outputPath, const char *audioPath, int fps);

// Writes one frame. False means ffmpeg has stopped reading (it has died, or
// the disk is full), and the reason is printed; the caller should stop.
bool Encoder_WriteFrame(Encoder *encoder, const Framebuffer *fb);

// Closes the pipe, waits for ffmpeg and reports whether it finished happily.
// This is the verdict on the whole file: encoding errors surface here, at the
// end, because ffmpeg only writes the container's trailer once the stream
// ends. Safe on NULL, which reports false.
bool Encoder_Close(Encoder *encoder);

#endif
