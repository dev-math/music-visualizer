#ifndef CORE_FEATURES_H
#define CORE_FEATURES_H

#include <stdbool.h>

// What the music is doing right now, as numbers a scene can be driven by.
// Pure arithmetic over a window of samples: no files, no devices, no SDL.

// One analysis window: a power of two, about 23 ms at 44.1 kHz. Short enough
// that a beat reaches the screen within a frame, long enough that the lowest
// band still has a few cycles in it.
enum { FEATURES_WINDOW = 1024 };

// How many bands the tracker splits the spectrum into. Three, and the ranges
// are the ones below.
enum { FEATURES_BANDS = 3 };

// Band levels in [0, 1), each one a measure of how loud that band is
// compared with its OWN recent average rather than an absolute energy, then
// smoothed with a fast attack and a slow release so the scene snaps to a hit
// and eases back.
//
// Relative is the whole point: energy has no meaningful scale, so an
// absolute measure sits pinned near the top of its range on a loud master
// and near the bottom on a quiet recording, and either way stops moving.
// Measured against its own average, a band reads about 0.5 through steady
// music of any loudness, falls when that band drops out and climbs towards
// 1 on a hit -- which is the same trick Milkdrop and projectM use, where a
// band is published as a ratio to a running mean.
typedef struct {
    float bass;   // 20-250 Hz
    float mid;    // 250-4000 Hz
    float treble; // 4000-16000 Hz
    // True only on the window where a beat starts, so a long loud passage is
    // one beat and not fifty. beatStrength is how far over the recent average
    // that window's energy was (1.0 = just over the threshold).
    bool beat;
    float beatStrength;
    // The same beat, as something you can see: 1 on the window it starts and
    // decaying smoothly back to 0 over a fraction of a second.
    //
    // `beat` is true for one window, which at 30 fps is one 33 ms frame --
    // below what the eye reads as movement, so anything driven by it only
    // flickers. Use `beat` for a decision taken once (change the preset, jump
    // the palette) and this for anything that moves.
    float beatPulse;
} AudioFeatures;

// About a second of windows: the running average a band and a beat are
// measured against.
enum { FEATURES_HISTORY = 43 };

// One band's recent energy, as a ring of the last FEATURES_HISTORY windows.
// The current window is compared against the mean of the ones before it and
// only then added, so a hit stands against the run-up to it rather than
// against itself.
typedef struct {
    float values[FEATURES_HISTORY];
    int next;
    int count;
} BandHistory;

// Beat detection compares against recent history, so the caller keeps this
// between frames. It allocates nothing, so it is a plain value: declare one,
// initialise it, pass its address.
typedef struct {
    BandHistory history[FEATURES_BANDS];
    float bass, mid, treble;
    float beatPulse;
    bool wasOverThreshold;
    // The spectrum of the window last measured, kept so a scene can draw it
    // without paying for a second FFT over the same samples.
    float spectrum[FEATURES_WINDOW / 2];
    int spectrumBins;
} FeatureTracker;

void FeatureTracker_Init(FeatureTracker *tracker);

// Analyses one window of `count` samples (a power of two; anything else is a
// caller bug and asserts) and advances the tracker by one window.
AudioFeatures FeatureTracker_Update(FeatureTracker *tracker,
                                    const float *window, int count,
                                    int sampleRate);

// The magnitudes the tracker measured on its last Update: *outCount values,
// bin k covering k * sampleRate / FEATURES_WINDOW Hz, valid until the next
// Update. The count is 0 before the first one. A window longer than
// FEATURES_WINDOW is measured in full but only its first FEATURES_WINDOW / 2
// bins are kept, which is every bin the app's own window has.
const float *FeatureTracker_Spectrum(const FeatureTracker *tracker,
                                     int *outCount);

// Magnitude spectrum of one window: outMagnitudes receives count / 2 values,
// where bin k covers frequency k * sampleRate / count. A Hann window is
// applied first, so a tone between two bins leaks into its neighbours instead
// of smearing across the whole spectrum. count must be a power of two >= 4.
void Features_Spectrum(const float *window, int count, float *outMagnitudes);

// The stand-in used when no track is playing: a slow sine pulse, so the app
// still animates without music.
AudioFeatures Features_Idle(float seconds);

#endif
