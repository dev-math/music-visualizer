#ifndef PLATFORM_DECODER_H
#define PLATFORM_DECODER_H

#include <stdbool.h>

// Decoded audio, ready to be analysed: one float per sample, channels mixed
// down to mono, at DECODER_SAMPLE_RATE. The whole track is held in memory
// (a five-minute song is about 53 MB), so a frame can look at any window of
// it without talking to the decoder again.
enum { DECODER_SAMPLE_RATE = 44100 };

typedef struct {
    float *samples;
    int sampleCount;
    int sampleRate;
} AudioTrack;

// Decodes any container ffmpeg can read (mp3, m4a, flac, wav, ...) into
// *outTrack. Returns true on success. On failure (unreadable file, no audio
// stream, unsupported codec, out of memory) it prints the reason, leaves
// *outTrack empty ({NULL, 0, 0}) and returns false -- the same contract as
// Model_ParseWavefrontObj. Samples are nominally in [-1, 1]; a lossy codec
// may overshoot slightly, and nothing is clamped.
bool Decoder_LoadTrack(const char *filepath, AudioTrack *outTrack);

void AudioTrack_Destroy(AudioTrack *track);

#endif
