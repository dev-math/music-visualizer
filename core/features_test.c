#include "core/features.h"
#include "tests/check.h"
#include <math.h>
#include <stdbool.h>
#include <string.h>

enum { RATE = 44100, N = FEATURES_WINDOW, BINS = FEATURES_WINDOW / 2 };

// Not M_PI: that needs _XOPEN_SOURCE, which the -std=c17 build does not set.
static const float PI = 3.14159265358979323846f;

static void fill_sine(float *window, int count, float frequency,
                      float amplitude) {
    for (int i = 0; i < count; i++)
        window[i] = amplitude * sinf(2.0f * PI * frequency * i / RATE);
}

// Which bin a frequency lands in: k = f * N / rate.
static int bin_of(float frequency) {
    return (int)lroundf(frequency * N / RATE);
}

static int loudest_bin(const float *magnitudes) {
    int loudest = 0;
    for (int k = 1; k < BINS; k++)
        if (magnitudes[k] > magnitudes[loudest])
            loudest = k;
    return loudest;
}

typedef struct {
    const char *name;
    float frequency;
} ToneCase;

// A pure tone must show up in its own bin, and the leakage the Hann window
// allows must stay in the immediate neighbours.
static int should_put_a_tone_in_its_bin(const ToneCase *tc) {
    float window[N];
    float magnitudes[BINS];
    fill_sine(window, N, tc->frequency, 0.5f);
    Features_Spectrum(window, N, magnitudes);

    int expected = bin_of(tc->frequency);
    CHECK_AND_FAIL(loudest_bin(magnitudes) == expected);

    float peak = magnitudes[expected];
    CHECK_AND_FAIL(peak > 0.0f);
    for (int k = 0; k < BINS; k++) {
        if (k >= expected - 2 && k <= expected + 2)
            continue;
        CHECK_AND_FAIL(magnitudes[k] < peak * 0.05f);
    }
    return CHECK_RESULT();
}

static int should_put_a_constant_signal_in_bin_zero(void) {
    float window[N];
    float magnitudes[BINS];
    for (int i = 0; i < N; i++)
        window[i] = 1.0f;
    Features_Spectrum(window, N, magnitudes);

    CHECK(loudest_bin(magnitudes) == 0);
    return CHECK_RESULT();
}

static int should_report_nothing_for_silence(void) {
    float window[N] = {0};
    float magnitudes[BINS];
    Features_Spectrum(window, N, magnitudes);

    for (int k = 0; k < BINS; k++)
        CHECK_AND_FAIL(magnitudes[k] == 0.0f);
    return CHECK_RESULT();
}

// Two tones at once must both survive: the transform is linear, so one loud
// partial must not swallow the other.
static int should_separate_two_tones(void) {
    float window[N];
    float magnitudes[BINS];
    for (int i = 0; i < N; i++)
        window[i] = 0.4f * sinf(2.0f * PI * 1000.0f * i / RATE) +
                    0.4f * sinf(2.0f * PI * 8000.0f * i / RATE);
    Features_Spectrum(window, N, magnitudes);

    float low = magnitudes[bin_of(1000.0f)];
    float high = magnitudes[bin_of(8000.0f)];
    CHECK_AND_FAIL(low > 0.0f && high > 0.0f);
    CHECK(fabsf(low - high) < low * 0.2f);
    CHECK(magnitudes[bin_of(4000.0f)] < low * 0.05f);
    return CHECK_RESULT();
}

static int should_scale_with_amplitude(void) {
    float quiet[N], loud[N];
    float quietMagnitudes[BINS], loudMagnitudes[BINS];
    fill_sine(quiet, N, 1000.0f, 0.25f);
    fill_sine(loud, N, 1000.0f, 0.50f);
    Features_Spectrum(quiet, N, quietMagnitudes);
    Features_Spectrum(loud, N, loudMagnitudes);

    int bin = bin_of(1000.0f);
    CHECK_AND_FAIL(quietMagnitudes[bin] > 0.0f);
    float ratio = loudMagnitudes[bin] / quietMagnitudes[bin];
    CHECK(fabsf(ratio - 2.0f) < 0.05f);
    return CHECK_RESULT();
}

// The FFT only knows how to halve a power of two; anything else is a caller
// bug, like an off-screen corner reaching the rasteriser.
static int should_abort_on_a_bad_window_size(void) {
    float window[N] = {0};
    float magnitudes[BINS];
    CHECK_ABORTS(Features_Spectrum(window, 1000, magnitudes));
    CHECK_ABORTS(Features_Spectrum(window, 0, magnitudes));
    return CHECK_RESULT();
}

typedef struct {
    const char *name;
    float frequency;
    int loudBand; // 0 bass, 1 mid, 2 treble
} BandCase;

static float band_value(const AudioFeatures *f, int band) {
    if (band == 0)
        return f->bass;
    return band == 1 ? f->mid : f->treble;
}

static int should_route_a_tone_to_its_band(const BandCase *tc) {
    float window[N];
    FeatureTracker tracker;
    FeatureTracker_Init(&tracker);
    fill_sine(window, N, tc->frequency, 0.5f);

    AudioFeatures features = FeatureTracker_Update(&tracker, window, N, RATE);
    float loud = band_value(&features, tc->loudBand);
    CHECK_AND_FAIL(loud > 0.0f);
    for (int band = 0; band < 3; band++) {
        if (band == tc->loudBand)
            continue;
        CHECK(band_value(&features, band) < loud);
    }
    return CHECK_RESULT();
}

static int should_stay_quiet_without_sound(void) {
    float window[N] = {0};
    FeatureTracker tracker;
    FeatureTracker_Init(&tracker);

    for (int i = 0; i < FEATURES_HISTORY * 2; i++) {
        AudioFeatures features =
            FeatureTracker_Update(&tracker, window, N, RATE);
        CHECK_AND_FAIL(features.bass == 0.0f);
        CHECK_AND_FAIL(features.mid == 0.0f);
        CHECK_AND_FAIL(features.treble == 0.0f);
        CHECK_AND_FAIL(!features.beat);
    }
    return CHECK_RESULT();
}

// A hit after a quiet stretch is a beat. Holding that level is not: the
// scene should fire once per hit, not every frame of a loud passage.
static int should_fire_once_per_hit(void) {
    float quiet[N], loud[N];
    FeatureTracker tracker;
    FeatureTracker_Init(&tracker);
    fill_sine(quiet, N, 60.0f, 0.05f);
    fill_sine(loud, N, 60.0f, 0.90f);

    int beatsWhileQuiet = 0;
    for (int i = 0; i < FEATURES_HISTORY; i++)
        beatsWhileQuiet += FeatureTracker_Update(&tracker, quiet, N, RATE).beat;
    CHECK(beatsWhileQuiet == 0);

    AudioFeatures hit = FeatureTracker_Update(&tracker, loud, N, RATE);
    CHECK(hit.beat);
    CHECK(hit.beatStrength > 1.0f);

    int beatsWhileHeld = 0;
    for (int i = 0; i < 5; i++)
        beatsWhileHeld += FeatureTracker_Update(&tracker, loud, N, RATE).beat;
    CHECK(beatsWhileHeld == 0);
    return CHECK_RESULT();
}

// Requirement 7: a beat has to reach the scene in well under a second. One
// window is ~23 ms, so a hit must be visible on the very next frame.
//
// The old form of this test asked for the hit to be twice the settled
// level, which was a fair demand of an absolute measure but is impossible
// for a relative one: steady music of ANY loudness settles near the middle
// of the range, so twice that is off the top of it. What a relative band
// owes is that it sits mid-range while the level holds and goes close to
// the top on a hit, one window later.
static int should_react_to_a_hit_immediately(void) {
    float quiet[N], loud[N];
    FeatureTracker tracker;
    FeatureTracker_Init(&tracker);
    fill_sine(quiet, N, 60.0f, 0.05f);
    fill_sine(loud, N, 60.0f, 0.90f);

    AudioFeatures last = {0};
    for (int i = 0; i < FEATURES_HISTORY; i++)
        last = FeatureTracker_Update(&tracker, quiet, N, RATE);
    float quietBass = last.bass;
    CHECK(quietBass > 0.3f && quietBass < 0.7f);

    AudioFeatures hit = FeatureTracker_Update(&tracker, loud, N, RATE);
    CHECK(hit.bass > 0.9f);
    CHECK(hit.bass > quietBass);
    return CHECK_RESULT();
}

// The whole reason the bands are relative. The same music, mastered loud
// and mastered quiet, has to drive the scene the same way -- under the old
// absolute measure the loud one pinned every band near the top of its range
// and stopped moving, while a quiet recording barely left the bottom.
static int should_report_the_same_level_for_loud_and_quiet_music(void) {
    float loud[N], quiet[N];
    fill_sine(loud, N, 60.0f, 0.90f);
    fill_sine(quiet, N, 60.0f, 0.02f);

    FeatureTracker loudTracker, quietTracker;
    FeatureTracker_Init(&loudTracker);
    FeatureTracker_Init(&quietTracker);

    AudioFeatures loudly = {0}, quietly = {0};
    for (int i = 0; i < FEATURES_HISTORY; i++) {
        loudly = FeatureTracker_Update(&loudTracker, loud, N, RATE);
        quietly = FeatureTracker_Update(&quietTracker, quiet, N, RATE);
    }

    // A factor of 45 in amplitude, which is some 2000 in energy.
    CHECK(fabsf(loudly.bass - quietly.bass) < 0.05f);
    return CHECK_RESULT();
}

// A band that stops carrying anything has to fall, or "relative to its own
// average" would mean every band always reads the same.
static int should_fall_when_a_band_drops_out(void) {
    float tone[N], silence[N] = {0};
    fill_sine(tone, N, 60.0f, 0.50f);

    FeatureTracker tracker;
    FeatureTracker_Init(&tracker);

    AudioFeatures playing = {0};
    for (int i = 0; i < FEATURES_HISTORY; i++)
        playing = FeatureTracker_Update(&tracker, tone, N, RATE);
    CHECK(playing.bass > 0.3f);

    AudioFeatures stopped = {0};
    for (int i = 0; i < FEATURES_HISTORY; i++)
        stopped = FeatureTracker_Update(&tracker, silence, N, RATE);
    CHECK(stopped.bass < 0.05f);
    return CHECK_RESULT();
}

// A beat lasts one window, which is one frame: far too short to be seen.
// The pulse has to still be well up a few frames later and gone before the
// next beat at any danceable tempo.
static int should_hold_a_beat_long_enough_to_see(void) {
    float quiet[N], loud[N];
    FeatureTracker tracker;
    FeatureTracker_Init(&tracker);
    fill_sine(quiet, N, 60.0f, 0.05f);
    fill_sine(loud, N, 60.0f, 0.90f);

    for (int i = 0; i < FEATURES_HISTORY; i++)
        FeatureTracker_Update(&tracker, quiet, N, RATE);

    AudioFeatures hit = FeatureTracker_Update(&tracker, loud, N, RATE);
    CHECK_AND_FAIL(hit.beat);
    CHECK(hit.beatPulse == 1.0f);

    // Four more windows is about 93 ms, which is three frames at 30 fps.
    AudioFeatures soonAfter = {0};
    for (int i = 0; i < 4; i++)
        soonAfter = FeatureTracker_Update(&tracker, quiet, N, RATE);
    CHECK(!soonAfter.beat);
    CHECK(soonAfter.beatPulse > 0.3f);
    CHECK(soonAfter.beatPulse < 1.0f);

    // Out of the way before the next beat arrives: 180 bpm, about as fast as
    // music gets danced to, is a beat every 333 ms. Ten more windows puts us
    // there (14 windows x 23.2 ms).
    AudioFeatures atTheNextBeat = {0};
    for (int i = 0; i < 10; i++)
        atTheNextBeat = FeatureTracker_Update(&tracker, quiet, N, RATE);
    CHECK(atTheNextBeat.beatPulse < 0.2f);

    // And gone, rather than hanging around at a level that would stack up
    // under a slow drum.
    AudioFeatures muchLater = {0};
    for (int i = 0; i < 30; i++)
        muchLater = FeatureTracker_Update(&tracker, quiet, N, RATE);
    CHECK(muchLater.beatPulse < 0.01f);
    return CHECK_RESULT();
}

// The pulse and the band release are measured in seconds, so analysing more
// windows per second must not change how fast they fall. Two trackers fed
// the same sound over the same span of time, one in windows twice as long,
// have to agree -- otherwise adding the windows between frames would quietly
// retune the whole visualiser.
static int should_decay_at_the_same_rate_whatever_the_window(void) {
    enum { LONG_N = N * 2 };
    float shortQuiet[N], shortLoud[N];
    float longQuiet[LONG_N], longLoud[LONG_N];
    fill_sine(shortQuiet, N, 60.0f, 0.05f);
    fill_sine(shortLoud, N, 60.0f, 0.90f);
    fill_sine(longQuiet, LONG_N, 60.0f, 0.05f);
    fill_sine(longLoud, LONG_N, 60.0f, 0.90f);

    FeatureTracker shortTracker, longTracker;
    FeatureTracker_Init(&shortTracker);
    FeatureTracker_Init(&longTracker);

    for (int i = 0; i < FEATURES_HISTORY; i++) {
        FeatureTracker_Update(&shortTracker, shortQuiet, N, RATE);
        FeatureTracker_Update(&longTracker, longQuiet, LONG_N, RATE);
    }

    AudioFeatures shortHit =
        FeatureTracker_Update(&shortTracker, shortLoud, N, RATE);
    AudioFeatures longHit =
        FeatureTracker_Update(&longTracker, longLoud, LONG_N, RATE);
    CHECK_AND_FAIL(shortHit.beat && longHit.beat);

    // Eight short windows and four long ones are the same stretch of sound.
    AudioFeatures shortLater = {0}, longLater = {0};
    for (int i = 0; i < 8; i++)
        shortLater = FeatureTracker_Update(&shortTracker, shortQuiet, N, RATE);
    for (int i = 0; i < 4; i++)
        longLater =
            FeatureTracker_Update(&longTracker, longQuiet, LONG_N, RATE);

    CHECK(fabsf(shortLater.beatPulse - longLater.beatPulse) < 0.05f);
    return CHECK_RESULT();
}

static int should_not_pulse_without_a_beat(void) {
    float window[N] = {0};
    FeatureTracker tracker;
    FeatureTracker_Init(&tracker);

    for (int i = 0; i < FEATURES_HISTORY; i++) {
        AudioFeatures features =
            FeatureTracker_Update(&tracker, window, N, RATE);
        CHECK_AND_FAIL(features.beatPulse == 0.0f);
    }
    CHECK(Features_Idle(0.3f).beatPulse == 0.0f);
    return CHECK_RESULT();
}

static int should_keep_bands_inside_the_unit_range(void) {
    float window[N];
    FeatureTracker tracker;
    FeatureTracker_Init(&tracker);
    fill_sine(window, N, 60.0f, 1.0f);

    for (int i = 0; i < 10; i++) {
        AudioFeatures features =
            FeatureTracker_Update(&tracker, window, N, RATE);
        CHECK_AND_FAIL(features.bass >= 0.0f && features.bass < 1.0f);
        CHECK_AND_FAIL(features.mid >= 0.0f && features.mid < 1.0f);
        CHECK_AND_FAIL(features.treble >= 0.0f && features.treble < 1.0f);
    }
    return CHECK_RESULT();
}

// Without a track the app still has to animate, so the stand-in must move
// and must stay in the same range as the real thing.
// The gap this closes. A frame at 30 fps advances the cursor 1470 samples
// while a window is 1024, so sampling one window per frame steps straight
// over a third of the track -- and a kick that lands in the step is never
// seen at all. Here the only sound in the track sits in the window between
// two frame cursors: measuring at the cursors finds silence, walking the
// windows finds it.
static int should_analyse_the_windows_between_frames(void) {
    enum { TRACK = N * 4, BURST_AT = N };
    static float track[TRACK];
    memset(track, 0, sizeof track);
    fill_sine(track + BURST_AT, N, 60.0f, 0.90f);

    // What the old one-window-per-frame measurement saw: the cursor before
    // the burst, then the cursor after it.
    FeatureTracker atCursors;
    FeatureTracker_Init(&atCursors);
    FeatureTracker_Update(&atCursors, track, N, RATE);
    AudioFeatures missed =
        FeatureTracker_Update(&atCursors, track + N * 2, N, RATE);
    CHECK(missed.bass == 0.0f);

    // And what walking every window in between sees.
    FeatureTracker walking;
    FeatureTracker_Init(&walking);
    AudioFeatures caught =
        FeatureTracker_Advance(&walking, track, TRACK, N * 2, RATE);
    CHECK(caught.bass > 0.3f);
    return CHECK_RESULT();
}

// A cursor that has jumped -- a seek, a new track, a stalled frame -- must
// not be caught up with window by window: thousands of FFTs would stall the
// very frame they were meant to serve. The newest windows are what matters,
// so the tracker skips to them, which shows up as it reporting the sound at
// the END of the jump rather than at the start.
static int should_skip_ahead_after_a_long_jump(void) {
    enum { TRACK = N * 200 };
    static float track[TRACK];
    memset(track, 0, sizeof track);
    fill_sine(track + N * 198, N, 60.0f, 0.90f);

    FeatureTracker tracker;
    FeatureTracker_Init(&tracker);
    AudioFeatures features =
        FeatureTracker_Advance(&tracker, track, TRACK, N * 199, RATE);

    CHECK(features.bass > 0.3f);
    return CHECK_RESULT();
}

// Going backwards is a seek too, and must not walk the whole track again.
static int should_restart_after_a_seek_backwards(void) {
    enum { TRACK = N * 20 };
    static float track[TRACK];
    memset(track, 0, sizeof track);
    fill_sine(track, N, 60.0f, 0.90f);

    FeatureTracker tracker;
    FeatureTracker_Init(&tracker);
    FeatureTracker_Advance(&tracker, track, TRACK, N * 19, RATE);
    AudioFeatures rewound =
        FeatureTracker_Advance(&tracker, track, TRACK, N, RATE);

    CHECK(rewound.bass > 0.3f);
    return CHECK_RESULT();
}

// The samples are copied, not borrowed: a scene draws them a stage later,
// and in mpd follow mode the track they came from may be freed by then.
static int should_keep_the_window_it_measured(void) {
    float window[N];
    fill_sine(window, N, 440.0f, 0.5f);

    FeatureTracker tracker;
    FeatureTracker_Init(&tracker);

    int count = 0;
    CHECK(FeatureTracker_Window(&tracker, &count) != NULL);
    CHECK(count == 0);

    FeatureTracker_Update(&tracker, window, N, RATE);
    const float *kept = FeatureTracker_Window(&tracker, &count);
    CHECK_AND_FAIL(count == N);
    CHECK(kept != window);
    for (int i = 0; i < N; i++)
        CHECK_AND_FAIL(kept[i] == window[i]);
    return CHECK_RESULT();
}

// Sound that arrives rather than sound that is read: a stream hands over a
// few fresh windows a frame and has no cursor to advance against, so the
// merge Advance does over a stretch has to be reachable on its own.
static int should_merge_the_windows_a_stream_hands_over(void) {
    enum { WINDOWS = 3 };
    static float arrived[WINDOWS * N];
    memset(arrived, 0, sizeof arrived);
    // The hit is in the FIRST window, so a merge that only reported the last
    // one would miss it.
    fill_sine(arrived, N, 60.0f, 0.90f);

    FeatureTracker tracker;
    FeatureTracker_Init(&tracker);
    AudioFeatures features =
        FeatureTracker_UpdateWindows(&tracker, arrived, WINDOWS, RATE);
    CHECK(features.bass > 0.3f);

    // Nothing arrived: the state stands rather than decaying or resetting,
    // which is what a paused player gives frame after frame.
    AudioFeatures held =
        FeatureTracker_UpdateWindows(&tracker, arrived, 0, RATE);
    CHECK(held.bass == features.bass);
    CHECK(held.beat == false);
    return CHECK_RESULT();
}

// The same windows, reached the two ways: a cursor walking a decoded track
// and a stream handing them straight over must measure the same music, or
// the two run modes would not look alike.
static int should_measure_a_stream_like_a_decoded_track(void) {
    enum { WINDOWS = 3, TRACK = WINDOWS * N };
    static float track[TRACK];
    memset(track, 0, sizeof track);
    fill_sine(track + N, N, 60.0f, 0.90f);

    FeatureTracker walked;
    FeatureTracker_Init(&walked);
    AudioFeatures byCursor =
        FeatureTracker_Advance(&walked, track, TRACK, TRACK, RATE);

    FeatureTracker streamed;
    FeatureTracker_Init(&streamed);
    AudioFeatures byStream =
        FeatureTracker_UpdateWindows(&streamed, track, WINDOWS, RATE);

    CHECK(byStream.bass == byCursor.bass);
    CHECK(byStream.mid == byCursor.mid);
    CHECK(byStream.treble == byCursor.treble);
    CHECK(byStream.beat == byCursor.beat);
    CHECK(byStream.beatPulse == byCursor.beatPulse);
    return CHECK_RESULT();
}

static int should_animate_without_music(void) {
    AudioFeatures first = Features_Idle(0.0f);
    AudioFeatures later = Features_Idle(0.4f);

    CHECK(first.bass != later.bass);
    CHECK(first.bass >= 0.0f && first.bass < 1.0f);
    CHECK(later.bass >= 0.0f && later.bass < 1.0f);
    return CHECK_RESULT();
}

// A scene that wants to draw the spectrum should not pay for a second FFT
// over the same samples, so the tracker keeps the one it just used.
static int should_keep_the_spectrum_it_measured(void) {
    float window[FEATURES_WINDOW];
    fill_sine(window, FEATURES_WINDOW, 440.0f, 1.0f);

    FeatureTracker tracker;
    FeatureTracker_Init(&tracker);

    int before = -1;
    CHECK(FeatureTracker_Spectrum(&tracker, &before) != NULL);
    CHECK(before == 0); // nothing measured yet

    FeatureTracker_Update(&tracker, window, FEATURES_WINDOW, RATE);

    int count = 0;
    const float *kept = FeatureTracker_Spectrum(&tracker, &count);
    CHECK_AND_FAIL(kept != NULL);
    CHECK_AND_FAIL(count == FEATURES_WINDOW / 2);

    float expected[FEATURES_WINDOW / 2];
    Features_Spectrum(window, FEATURES_WINDOW, expected);
    for (int bin = 0; bin < count; bin++)
        CHECK_AND_FAIL(kept[bin] == expected[bin]);
    return CHECK_RESULT();
}

int main(void) {
    static const ToneCase tones[] = {
        {"440 Hz", 440.0f},
        {"1 kHz", 1000.0f},
        {"5 kHz", 5000.0f},
    };
    static const BandCase bands[] = {
        {"60 Hz is bass", 60.0f, 0},
        {"1 kHz is mid", 1000.0f, 1},
        {"8 kHz is treble", 8000.0f, 2},
    };

    CHECK_EACH_CASE(tones, should_put_a_tone_in_its_bin);
    CHECK_RUN(should_put_a_constant_signal_in_bin_zero);
    CHECK_RUN(should_report_nothing_for_silence);
    CHECK_RUN(should_separate_two_tones);
    CHECK_RUN(should_scale_with_amplitude);
    CHECK_RUN(should_abort_on_a_bad_window_size);
    CHECK_EACH_CASE(bands, should_route_a_tone_to_its_band);
    CHECK_RUN(should_stay_quiet_without_sound);
    CHECK_RUN(should_fire_once_per_hit);
    CHECK_RUN(should_react_to_a_hit_immediately);
    CHECK_RUN(should_report_the_same_level_for_loud_and_quiet_music);
    CHECK_RUN(should_fall_when_a_band_drops_out);
    CHECK_RUN(should_hold_a_beat_long_enough_to_see);
    CHECK_RUN(should_decay_at_the_same_rate_whatever_the_window);
    CHECK_RUN(should_not_pulse_without_a_beat);
    CHECK_RUN(should_keep_bands_inside_the_unit_range);
    CHECK_RUN(should_analyse_the_windows_between_frames);
    CHECK_RUN(should_skip_ahead_after_a_long_jump);
    CHECK_RUN(should_restart_after_a_seek_backwards);
    CHECK_RUN(should_keep_the_window_it_measured);
    CHECK_RUN(should_merge_the_windows_a_stream_hands_over);
    CHECK_RUN(should_measure_a_stream_like_a_decoded_track);
    CHECK_RUN(should_animate_without_music);
    CHECK_RUN(should_keep_the_spectrum_it_measured);

    return CHECK_RESULT();
}
