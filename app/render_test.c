#include "app/render.h"
#include "draw/image.h"
#include "tests/check.h"

#include <math.h>
#include <stdlib.h>

enum { RATE = 44100 };

// A quiet sine, so the features have something real to measure without the
// test needing a file on disk.
static bool make_track(AudioTrack *track, int sampleCount) {
    track->samples = malloc((size_t)sampleCount * sizeof *track->samples);
    if (track->samples == NULL)
        return false;

    for (int i = 0; i < sampleCount; i++)
        track->samples[i] = 0.3f * sinf(6.2831853f * 440.0f * i / RATE);
    track->sampleCount = sampleCount;
    track->sampleRate = RATE;
    return true;
}

static int count_frames(AudioTrack *track) {
    RenderSource source;
    RenderSource_Init(&source, track, NULL, NULL);
    FrameSource frames = Render_FramesFrom(&source);

    int counted = 0;
    FrameParams params = {0};
    while (frames.Next(frames.state, &params))
        counted++;
    return counted;
}

// Two seconds at 30 fps is 60 frames: frame 59 reads from sample 86730 and
// its window ends at 87754, inside the track, while frame 60 would start at
// sample 88200 with nothing left to read.
static int should_render_a_frame_for_every_thirtieth_of_a_second(void) {
    AudioTrack track = {0};
    CHECK_AND_FAIL(make_track(&track, 2 * RATE));

    int counted = count_frames(&track);
    AudioTrack_Destroy(&track);
    CHECK(counted == 60);
    return CHECK_RESULT();
}

// Less music than one analysis window is no frames at all, not a crash and
// not a frame measured off memory past the end of the track.
static int should_render_nothing_from_a_track_too_short_to_measure(void) {
    AudioTrack track = {0};
    CHECK_AND_FAIL(make_track(&track, FEATURES_WINDOW - 1));

    int counted = count_frames(&track);
    AudioTrack_Destroy(&track);
    CHECK(counted == 0);
    return CHECK_RESULT();
}

static int should_place_each_frame_at_its_own_moment(void) {
    AudioTrack track = {0};
    CHECK_AND_FAIL(make_track(&track, RATE));

    RenderSource source;
    RenderSource_Init(&source, &track, NULL, NULL);
    FrameSource frames = Render_FramesFrom(&source);

    for (int frame = 0; frame < 10; frame++) {
        FrameParams params = {0};
        CHECK_AND_FAIL(frames.Next(frames.state, &params));
        CHECK(fabsf(params.seconds - (float)frame / SHOW_FPS) < 1e-6f);
    }

    AudioTrack_Destroy(&track);
    return CHECK_RESULT();
}

// No clock is involved, so rendering the same track twice has to give the
// same numbers -- that is what makes a render reproducible.
static int should_measure_the_same_music_the_same_way_twice(void) {
    enum { CHECKED = 10 };
    AudioTrack track = {0};
    CHECK_AND_FAIL(make_track(&track, RATE));

    float bass[2][CHECKED];
    for (int pass = 0; pass < 2; pass++) {
        RenderSource source;
        RenderSource_Init(&source, &track, NULL, NULL);
        FrameSource frames = Render_FramesFrom(&source);
        for (int frame = 0; frame < CHECKED; frame++) {
            FrameParams params = {0};
            CHECK_AND_FAIL(frames.Next(frames.state, &params));
            bass[pass][frame] = params.audio.bass;
        }
    }

    AudioTrack_Destroy(&track);
    for (int frame = 0; frame < CHECKED; frame++)
        CHECK_AND_FAIL(bass[0][frame] == bass[1][frame]);
    return CHECK_RESULT();
}

// The cover and its colours have to reach the frame, in a render as much as
// in the window: each of the three run modes hands them over on its own, so
// each one can be forgotten on its own. A render that silently lost the
// cover would only show up in the finished video.
static int should_hand_the_cover_to_the_frame(void) {
    AudioTrack track;
    CHECK_AND_FAIL(make_track(&track, RATE));

    Image *cover = Image_Create(4, 4);
    CHECK_AND_FAIL(cover != NULL);

    ImagePalette colours = {.colours = {0xFF0000, 0x0000FF}, .count = 2};
    RenderSource source;
    RenderSource_Init(&source, &track, cover, &colours);
    FrameSource frames = Render_FramesFrom(&source);

    FrameParams params = {0};
    CHECK_AND_FAIL(frames.Next(frames.state, &params));
    CHECK(params.cover == cover);
    CHECK(params.palette.count == 2);
    CHECK(params.palette.colours[0] == 0xFF0000);

    // And with no cover the frame simply has none, rather than something
    // left over from whatever the struct was initialised with.
    RenderSource bare;
    RenderSource_Init(&bare, &track, NULL, NULL);
    FrameSource plain = Render_FramesFrom(&bare);
    FrameParams second = {0};
    CHECK_AND_FAIL(plain.Next(plain.state, &second));
    CHECK(second.cover == NULL);
    CHECK(second.palette.count == 0);

    Image_Destroy(cover);
    AudioTrack_Destroy(&track);
    return CHECK_RESULT();
}

int main(void) {
    CHECK_RUN(should_hand_the_cover_to_the_frame);
    CHECK_RUN(should_render_a_frame_for_every_thirtieth_of_a_second);
    CHECK_RUN(should_render_nothing_from_a_track_too_short_to_measure);
    CHECK_RUN(should_place_each_frame_at_its_own_moment);
    CHECK_RUN(should_measure_the_same_music_the_same_way_twice);
    return CHECK_RESULT();
}
