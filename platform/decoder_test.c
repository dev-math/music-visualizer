#include "platform/decoder.h"
#include "tests/check.h"
#include <math.h>
#include <stdlib.h>

// The fixtures are 0.5 s of a 440 Hz sine at amplitude 0.5, mono, 44.1 kHz:
//   ffmpeg -f lavfi -i "sine=frequency=440:duration=0.5:sample_rate=44100"
//          -af volume=4.0 -ac 1 <out>
// (lavfi's sine generates 0.125, hence the x4.)
// Lossy codecs pad the stream and ring at the edges, so neither the exact
// length nor the exact peak survives a round trip -- an AAC peak overshoots
// by half. The RMS does survive, so that is what pins the level down, with
// the peak only kept inside a sane band.
static const float TONE_SECONDS = 0.5f;
static const float TONE_RMS = 0.3536f; // amplitude / sqrt(2)
static const float TONE_PEAK_LOW = 0.40f;
static const float TONE_PEAK_HIGH = 0.90f;

typedef struct {
    const char *name;
    const char *path;
} TrackCase;

static float peak_amplitude(const AudioTrack *track) {
    float peak = 0.0f;
    for (int i = 0; i < track->sampleCount; i++) {
        float magnitude = fabsf(track->samples[i]);
        if (magnitude > peak)
            peak = magnitude;
    }
    return peak;
}

static float root_mean_square(const AudioTrack *track) {
    double total = 0.0;
    for (int i = 0; i < track->sampleCount; i++)
        total += (double)track->samples[i] * track->samples[i];
    return (float)sqrt(total / track->sampleCount);
}

static int check_decoded_tone(const AudioTrack *track) {
    CHECK_AND_FAIL(track->samples != NULL);
    CHECK(track->sampleRate == DECODER_SAMPLE_RATE);

    // Encoder padding is tens of milliseconds, never a doubling.
    float seconds = (float)track->sampleCount / DECODER_SAMPLE_RATE;
    CHECK(seconds > TONE_SECONDS * 0.9f);
    CHECK(seconds < TONE_SECONDS * 1.3f);

    float peak = peak_amplitude(track);
    CHECK(peak > TONE_PEAK_LOW && peak < TONE_PEAK_HIGH);
    CHECK(fabsf(root_mean_square(track) - TONE_RMS) < 0.05f);
    return CHECK_RESULT();
}

static int should_decode_a_tone(const TrackCase *tc) {
    AudioTrack track;
    if (!Decoder_LoadTrack(tc->path, &track)) {
        CHECK_AND_FAIL(false);
        return CHECK_RESULT();
    }
    check_decoded_tone(&track);
    AudioTrack_Destroy(&track);
    return CHECK_RESULT();
}

static int should_reject(const TrackCase *tc) {
    AudioTrack track;
    CHECK(!Decoder_LoadTrack(tc->path, &track));
    CHECK(track.samples == NULL);
    CHECK(track.sampleCount == 0);
    CHECK(track.sampleRate == 0);
    return CHECK_RESULT();
}

// Destroying twice, or destroying what a failed load left behind, must not
// crash: main.c cleans up on every exit path.
static int should_survive_a_double_destroy(void) {
    AudioTrack track = {NULL, 0, 0};
    AudioTrack_Destroy(&track);
    AudioTrack_Destroy(&track);
    CHECK(track.samples == NULL);
    return CHECK_RESULT();
}

int main(void) {
    static const TrackCase tones[] = {
        {"mp3", "tests/fixtures/tone440.mp3"},
        {"m4a (aac)", "tests/fixtures/tone440.m4a"},
    };
    static const TrackCase rejected[] = {
        {"missing file", "tests/fixtures/does-not-exist.mp3"},
        {"not audio at all", "tests/octahedron.obj"},
        {"a directory", "tests/fixtures"},
    };

    CHECK_EACH_CASE(tones, should_decode_a_tone);
    CHECK_EACH_CASE(rejected, should_reject);
    CHECK_RUN(should_survive_a_double_destroy);
    return CHECK_RESULT();
}
