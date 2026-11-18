#ifndef PLATFORM_DECODER_H
#define PLATFORM_DECODER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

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

// Reads the cover art a track carries: *outPixels receives
// *outWidth * *outHeight packed 0x00RRGGBB pixels, row by row from the top,
// which the caller frees with free().
//
// Returns false with everything zeroed when the file has NO cover, which is
// the ordinary case for most files and says nothing to stderr -- a missing
// cover is not a failure, it is an answer. A cover that is there but cannot
// be decoded does print why, and still returns false, so the show carries on
// without one either way.
//
// Separate from Decoder_LoadTrack on purpose: the audio contract above stays
// exactly as it was, and a picture nobody can read can never cost you the
// music.
bool Decoder_LoadCover(const char *filepath, uint32_t **outPixels,
                       int *outWidth, int *outHeight);

// The same, for a cover that arrived as bytes rather than as a file: a
// complete JPEG or PNG, which is what MPD hands over when it reads the
// picture out of a song for us. Having this means a cover can be shown for
// music whose file this program cannot open at all.
//
// False with everything zeroed, and the reason printed, when the bytes are
// not a picture in a format this program reads -- here, unlike the file
// above, there is no "no cover" case to stay quiet about: the caller only
// has bytes because something said there was a picture in them.
bool Decoder_DecodeCover(const uint8_t *bytes, size_t size,
                         uint32_t **outPixels, int *outWidth, int *outHeight);

#endif
