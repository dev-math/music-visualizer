#include "app/render.h"

#include <assert.h>
#include <stdio.h>

// Which sample frame n starts at. Kept in double so a long track does not
// drift: at 44.1 kHz, frame 100000 is sample 147 million.
static int sample_at(const RenderSource *source, int frame) {
    double seconds = (double)frame / SHOW_FPS;
    return (int)(seconds * source->track->sampleRate);
}

static bool render_next(void *state, FrameParams *outParams) {
    RenderSource *source = state;

    int at = sample_at(source, source->frame);
    if (at + FEATURES_WINDOW > source->track->sampleCount)
        return false;

    outParams->seconds = (float)source->frame / SHOW_FPS;
    outParams->audio = FeatureTracker_Advance(
        &source->tracker, source->track->samples, source->track->sampleCount,
        at, source->track->sampleRate);
    FrameParams_SetMusic(outParams, &source->tracker);
    outParams->cover = source->cover;
    if (source->palette != NULL)
        FrameParams_SetPalette(outParams, source->palette);
    source->frame++;
    return true;
}

void RenderSource_Init(RenderSource *source, const AudioTrack *track,
                       const Image *cover, const ImagePalette *palette) {
    assert(source != NULL && track != NULL && track->sampleRate > 0);

    *source =
        (RenderSource){.track = track, .cover = cover, .palette = palette};
    FeatureTracker_Init(&source->tracker);
}

FrameSource Render_FramesFrom(RenderSource *source) {
    assert(source != NULL);
    return (FrameSource){
        .name = "render", .Next = render_next, .state = source};
}

// One line, rewritten in place once a second of video, so a long render says
// where it is without scrolling a thousand lines past.
static void report_progress(const RenderSink *sink, float seconds) {
    double total = (double)sink->track->sampleCount / sink->track->sampleRate;
    if (sink->frame % SHOW_FPS != 0 || total <= 0.0)
        return;

    fprintf(stderr, "\rrendering %3.0f%% (%.1fs of %.1fs)",
            100.0 * seconds / total, seconds, total);
    fflush(stderr);
}

static bool render_present(void *state, const Framebuffer *fb,
                           const FrameParams *params, ShowInput *outInput) {
    (void)outInput; // a file has no keyboard
    RenderSink *sink = state;

    report_progress(sink, params->seconds);
    sink->frame++;
    return Encoder_WriteFrame(sink->encoder, fb);
}

void RenderSink_Init(RenderSink *sink, Encoder *encoder,
                     const AudioTrack *track) {
    assert(sink != NULL && encoder != NULL && track != NULL);
    *sink = (RenderSink){.encoder = encoder, .track = track};
}

FrameSink Render_FramesTo(RenderSink *sink) {
    assert(sink != NULL);
    return (FrameSink){
        .name = "video", .Present = render_present, .state = sink};
}
