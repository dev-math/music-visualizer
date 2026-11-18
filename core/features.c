#include "core/features.h"
#include <assert.h>
#include <math.h>
#include <stddef.h>

// Band edges in Hz. Bin 0 (DC) is left out of every band: a constant offset
// in the recording is not something anyone hears.
static const float BASS_LOW_HZ = 20.0f;
static const float BASS_HIGH_HZ = 250.0f;
static const float MID_HIGH_HZ = 4000.0f;
static const float TREBLE_HIGH_HZ = 16000.0f;

// How much louder than the recent average a window has to be to count as a
// beat, and how fast a band falls back once the sound stops (1.0 would hold
// forever, 0.0 would follow every dip).
static const float BEAT_THRESHOLD = 1.5f;
static const float BAND_RELEASE = 0.80f;

enum { FEATURES_MAX_WINDOW = 1 << 14 };

// math.h only exposes M_PI under _XOPEN_SOURCE, which a -std=c17 build does
// not define.
static const float PI = 3.14159265358979323846f;

// Reorders the samples so the butterflies below can read them in place:
// each index swaps with the one whose bits are reversed.
static void sort_bit_reversed(float *re, float *im, int count) {
    for (int i = 1, j = 0; i < count; i++) {
        int bit = count >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i >= j)
            continue;
        float swapRe = re[i], swapIm = im[i];
        re[i] = re[j], im[i] = im[j];
        re[j] = swapRe, im[j] = swapIm;
    }
}

// Iterative radix-2 Cooley-Tukey, in place. Pairs of samples are combined
// into 2-point transforms, those into 4-point ones, and so on: each doubling
// costs one pass over the array, which is what turns N^2 into N log N.
static void transform_in_place(float *re, float *im, int count) {
    sort_bit_reversed(re, im, count);

    for (int width = 2; width <= count; width <<= 1) {
        float step = -2.0f * PI / width;
        for (int start = 0; start < count; start += width) {
            for (int k = 0; k < width / 2; k++) {
                float angle = step * k;
                float twiddleRe = cosf(angle), twiddleIm = sinf(angle);
                int even = start + k, odd = even + width / 2;

                float oddRe = re[odd] * twiddleRe - im[odd] * twiddleIm;
                float oddIm = re[odd] * twiddleIm + im[odd] * twiddleRe;
                re[odd] = re[even] - oddRe, im[odd] = im[even] - oddIm;
                re[even] += oddRe, im[even] += oddIm;
            }
        }
    }
}

void Features_Spectrum(const float *window, int count, float *outMagnitudes) {
    assert(window != NULL && outMagnitudes != NULL);
    // A power of two is the one shape the halving below can split evenly,
    // and such a number shares no bits with the one before it.
    assert(count >= 4 && (count & (count - 1)) == 0);
    assert(count <= FEATURES_MAX_WINDOW);

    float re[FEATURES_MAX_WINDOW], im[FEATURES_MAX_WINDOW];
    for (int i = 0; i < count; i++) {
        // Hann window: fades the ends of the chunk to zero so the FFT sees a
        // signal that loops cleanly, instead of a step that smears energy
        // across every bin.
        float hann = 0.5f * (1.0f - cosf(2.0f * PI * i / (count - 1)));
        re[i] = window[i] * hann;
        im[i] = 0.0f;
    }

    transform_in_place(re, im, count);

    // 2/count undoes the transform's own scaling, so a tone of amplitude A
    // reads about A/2 (the Hann window costs the other half).
    for (int k = 0; k < count / 2; k++)
        outMagnitudes[k] = sqrtf(re[k] * re[k] + im[k] * im[k]) * 2.0f / count;
}

static int bin_of(float frequency, int count, int sampleRate) {
    int bin = (int)(frequency * count / sampleRate);
    return bin < 1 ? 1 : bin;
}

// Energy, not amplitude: squaring makes a loud partial count for much more
// than a quiet one, which is what makes a kick stand out from the mix.
static float band_energy(const float *magnitudes, int count, int sampleRate,
                         float lowHz, float highHz) {
    int first = bin_of(lowHz, count, sampleRate);
    int last = bin_of(highHz, count, sampleRate);
    if (last > count / 2 - 1)
        last = count / 2 - 1;

    float energy = 0.0f;
    for (int k = first; k <= last; k++)
        energy += magnitudes[k] * magnitudes[k];
    return energy;
}

// Energy has no upper bound, but a scene needs a knob between 0 and 1.
// x / (1 + x) keeps quiet detail and squeezes the loud end instead of
// clipping it.
static float compress(float energy) { return energy / (1.0f + energy); }

// Jump straight to a louder value and slide back down slowly, so a hit is
// sharp on screen and the decay is smooth.
static float follow(float previous, float current) {
    if (current > previous)
        return current;
    return previous * BAND_RELEASE + current * (1.0f - BAND_RELEASE);
}

static float history_average(const FeatureTracker *tracker) {
    if (tracker->historyCount == 0)
        return 0.0f;
    float total = 0.0f;
    for (int i = 0; i < tracker->historyCount; i++)
        total += tracker->energyHistory[i];
    return total / tracker->historyCount;
}

static void remember_energy(FeatureTracker *tracker, float energy) {
    tracker->energyHistory[tracker->nextSlot] = energy;
    tracker->nextSlot = (tracker->nextSlot + 1) % FEATURES_HISTORY;
    if (tracker->historyCount < FEATURES_HISTORY)
        tracker->historyCount++;
}

// A beat is a window whose bass energy stands well above the last second of
// it. Only the first such window counts, so a sustained loud passage fires
// once instead of on every frame.
static void detect_beat(FeatureTracker *tracker, float bassEnergy,
                        AudioFeatures *outFeatures) {
    float average = history_average(tracker);
    bool full = tracker->historyCount == FEATURES_HISTORY;
    float trigger = average * BEAT_THRESHOLD;
    bool over = full && average > 0.0f && bassEnergy > trigger;

    outFeatures->beat = over && !tracker->wasOverThreshold;
    outFeatures->beatStrength = over ? bassEnergy / trigger : 0.0f;
    tracker->wasOverThreshold = over;
}

void FeatureTracker_Init(FeatureTracker *tracker) {
    assert(tracker != NULL);
    *tracker = (FeatureTracker){0};
}

// Only the bins the app's own window has: a longer window is measured in
// full for the band energies, and the extra detail is of no use to anything
// drawing it.
static void remember_spectrum(FeatureTracker *tracker, const float *magnitudes,
                              int bins) {
    int kept = bins < FEATURES_WINDOW / 2 ? bins : FEATURES_WINDOW / 2;
    for (int bin = 0; bin < kept; bin++)
        tracker->spectrum[bin] = magnitudes[bin];
    tracker->spectrumBins = kept;
}

const float *FeatureTracker_Spectrum(const FeatureTracker *tracker,
                                     int *outCount) {
    assert(tracker != NULL && outCount != NULL);
    *outCount = tracker->spectrumBins;
    return tracker->spectrum;
}

AudioFeatures FeatureTracker_Update(FeatureTracker *tracker,
                                    const float *window, int count,
                                    int sampleRate) {
    assert(tracker != NULL && sampleRate > 0);

    float magnitudes[FEATURES_MAX_WINDOW / 2];
    Features_Spectrum(window, count, magnitudes);
    remember_spectrum(tracker, magnitudes, count / 2);

    float bassEnergy =
        band_energy(magnitudes, count, sampleRate, BASS_LOW_HZ, BASS_HIGH_HZ);
    tracker->bass = follow(tracker->bass, compress(bassEnergy));
    tracker->mid =
        follow(tracker->mid, compress(band_energy(magnitudes, count, sampleRate,
                                                  BASS_HIGH_HZ, MID_HIGH_HZ)));
    tracker->treble = follow(
        tracker->treble, compress(band_energy(magnitudes, count, sampleRate,
                                              MID_HIGH_HZ, TREBLE_HIGH_HZ)));

    AudioFeatures features = {tracker->bass, tracker->mid, tracker->treble,
                              false, 0.0f};
    detect_beat(tracker, bassEnergy, &features);
    remember_energy(tracker, bassEnergy);
    return features;
}

AudioFeatures Features_Idle(float seconds) {
    float pulse = 0.5f + 0.4f * sinf(seconds * 2.0f);
    return (AudioFeatures){pulse, pulse * 0.5f, pulse * 0.25f, false, 0.0f};
}
