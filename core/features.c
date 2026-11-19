#include "core/features.h"
#include <assert.h>
#include <math.h>
#include <stddef.h>

// Band edges in Hz, lowest first. Bin 0 (DC) is left out of every band: a
// constant offset in the recording is not something anyone hears.
static const struct {
    float low, high;
} BANDS[FEATURES_BANDS] = {
    {20.0f, 250.0f},
    {250.0f, 4000.0f},
    {4000.0f, 16000.0f},
};

// Below this a band is treated as silent rather than compared with its own
// average. Two reasons it has to exist. In a gap between tracks the window
// and its history are both near zero, and a ratio of one near-nothing to
// another reads as ordinary music, leaving the visualiser twitching at
// silence. And a band with no real content in it would otherwise sit at its
// usual level like any other, so a pure bass tone would drive the treble.
//
// Measured, not guessed, over 1024-sample windows of a pure tone: real
// content runs 9e-4 (amplitude 0.05, about as quiet as music gets before it
// is inaudible) up to 3e-1 (amplitude 0.9), while the worst leakage into a
// neighbouring band is 9.7e-6. This sits an order of magnitude above that
// leakage and an order below the quietest content.
static const float SILENT_ENERGY = 1.0e-4f;

// How much louder than the recent average a window has to be to count as a
// beat, and how fast a band falls back once the sound stops (1.0 would hold
// forever, 0.0 would follow every dip).
static const float BEAT_THRESHOLD = 1.5f;

// Decays, as the time to fall halfway back. Expressed in SECONDS rather than
// per call on purpose: how often this code runs is the caller's business --
// one window a frame today, several once the gaps between frames are
// analysed too -- and a per-call factor silently changes the feel of the
// whole visualiser when that count changes.
static const float BAND_HALF_LIFE = 0.10f;

// Long enough for the eye to catch the kick and short enough to be back
// before the next one at any danceable tempo: 180 bpm is a beat every 333 ms.
static const float PULSE_HALF_LIFE = 0.12f;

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
static float decayed(float value, float halfLife, float seconds) {
    return value * powf(0.5f, seconds / halfLife);
}

static float follow(float previous, float current, float seconds) {
    if (current > previous)
        return current;
    return current + decayed(previous - current, BAND_HALF_LIFE, seconds);
}

static float history_average(const BandHistory *history) {
    if (history->count == 0)
        return 0.0f;
    float total = 0.0f;
    for (int i = 0; i < history->count; i++)
        total += history->values[i];
    return total / history->count;
}

static void remember_energy(BandHistory *history, float energy) {
    history->values[history->next] = energy;
    history->next = (history->next + 1) % FEATURES_HISTORY;
    if (history->count < FEATURES_HISTORY)
        history->count++;
}

// How loud this window is for its band, against what that band has been
// doing. Steady music of any loudness sits near 0.5, a band dropping out
// falls towards 0 and a hit climbs towards 1.
//
// With no history yet the window is its own reference, so the first frame
// of a track opens at the middle of the range instead of flashing to the
// top while the average catches up.
static float relative_level(float energy, const BandHistory *history) {
    if (energy < SILENT_ENERGY)
        return 0.0f;

    float average = history_average(history);
    float reference = average > SILENT_ENERGY ? average : energy;
    return compress(energy / reference);
}

// A beat is a window whose bass energy stands well above the last second of
// it. Only the first such window counts, so a sustained loud passage fires
// once instead of on every frame.
static void detect_beat(FeatureTracker *tracker, float bassEnergy,
                        AudioFeatures *outFeatures) {
    const BandHistory *history = &tracker->history[0];
    float average = history_average(history);
    bool full = history->count == FEATURES_HISTORY;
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

static void remember_window(FeatureTracker *tracker, const float *window,
                            int count) {
    int kept = count < FEATURES_WINDOW ? count : FEATURES_WINDOW;
    for (int i = 0; i < kept; i++)
        tracker->window[i] = window[i];
    tracker->windowSamples = kept;
}

const float *FeatureTracker_Window(const FeatureTracker *tracker,
                                   int *outCount) {
    assert(tracker != NULL && outCount != NULL);
    *outCount = tracker->windowSamples;
    return tracker->window;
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
    remember_window(tracker, window, count);

    float energy[FEATURES_BANDS];
    float level[FEATURES_BANDS];
    for (int band = 0; band < FEATURES_BANDS; band++) {
        energy[band] = band_energy(magnitudes, count, sampleRate,
                                   BANDS[band].low, BANDS[band].high);
        level[band] = relative_level(energy[band], &tracker->history[band]);
    }

    float windowSeconds = (float)count / (float)sampleRate;
    tracker->bass = follow(tracker->bass, level[0], windowSeconds);
    tracker->mid = follow(tracker->mid, level[1], windowSeconds);
    tracker->treble = follow(tracker->treble, level[2], windowSeconds);

    AudioFeatures features = {tracker->bass, tracker->mid, tracker->treble,
                              false,         0.0f,         0.0f};
    // Beats are measured on the bass band's raw energy, not its level: the
    // level is already relative to the same average the beat test uses, and
    // comparing a ratio against a ratio would flatten the hit away.
    detect_beat(tracker, energy[0], &features);

    // Full on the window the beat lands, easing back on every window after
    // it, so a kick is on screen long enough to read as a movement.
    tracker->beatPulse =
        features.beat
            ? 1.0f
            : decayed(tracker->beatPulse, PULSE_HALF_LIFE, windowSeconds);
    features.beatPulse = tracker->beatPulse;

    for (int band = 0; band < FEATURES_BANDS; band++)
        remember_energy(&tracker->history[band], energy[band]);
    return features;
}

// The most windows one call will analyse. Two covers a frame at 30 fps with
// room to spare; past that the cursor has jumped rather than advanced, and
// replaying the gap would cost more than the frame it is serving.
enum { ADVANCE_MAX_WINDOWS = 4 };

AudioFeatures FeatureTracker_UpdateWindows(FeatureTracker *tracker,
                                           const float *windows,
                                           int windowCount, int sampleRate) {
    assert(tracker != NULL && windows != NULL && sampleRate > 0);
    assert(windowCount >= 0);

    AudioFeatures features = {tracker->bass, tracker->mid, tracker->treble,
                              false,         0.0f,         tracker->beatPulse};
    bool beatInAnyWindow = false;
    float strongest = 0.0f;

    for (int window = 0; window < windowCount; window++) {
        features = FeatureTracker_Update(
            tracker, windows + (size_t)window * FEATURES_WINDOW,
            FEATURES_WINDOW, sampleRate);
        beatInAnyWindow = beatInAnyWindow || features.beat;
        if (features.beatStrength > strongest)
            strongest = features.beatStrength;
    }

    // The bands and the pulse are the state after the newest window, which
    // is what the frame should show. The beat is a yes/no about the whole
    // stretch: a kick in the first of three windows is still a kick.
    features.beat = beatInAnyWindow;
    features.beatStrength = strongest;
    return features;
}

AudioFeatures FeatureTracker_Advance(FeatureTracker *tracker,
                                     const float *samples, int sampleCount,
                                     int upTo, int sampleRate) {
    assert(tracker != NULL && samples != NULL && sampleRate > 0);
    assert(sampleCount >= 0 && upTo >= 0);

    int last = upTo < sampleCount ? upTo : sampleCount;
    int from = tracker->analysedTo;
    // A jump forwards or any step backwards: start from the newest window
    // that fits instead of walking there.
    int furthestBack = last - ADVANCE_MAX_WINDOWS * FEATURES_WINDOW;
    if (from < furthestBack || from > last)
        from = furthestBack;
    if (from < 0)
        from = 0;

    int windows = (last - from) / FEATURES_WINDOW;
    AudioFeatures features = FeatureTracker_UpdateWindows(
        tracker, samples + from, windows, sampleRate);
    tracker->analysedTo = from + windows * FEATURES_WINDOW;
    return features;
}

AudioFeatures Features_Idle(float seconds) {
    float pulse = 0.5f + 0.4f * sinf(seconds * 2.0f);
    return (AudioFeatures){pulse, pulse * 0.5f, pulse * 0.25f,
                           false, 0.0f,         0.0f};
}
