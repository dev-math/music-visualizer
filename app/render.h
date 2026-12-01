#ifndef APP_RENDER_H
#define APP_RENDER_H

#include "app/show.h"
#include "core/features.h"
#include "draw/image.h"
#include "platform/decoder.h"
#include "platform/encoder.h"

// Rendering a track to a file instead of watching it play. Both halves are
// plain values the caller owns: neither holds a resource of its own, so
// there is nothing here to create or destroy.

// Frames measured off a decoded track at a fixed rate: frame n sits at
// n / SHOW_FPS seconds, with no wall clock and no speaker in sight. A render
// therefore takes as long as it takes, never drops a frame, and gives the
// same pictures every time it is run.
typedef struct {
    const AudioTrack *track; // borrowed, and it must outlive this
    const Image *cover;      // borrowed too, and NULL when there is none
    // The cover's colours, borrowed from whoever owns the track and NULL
    // when there are none. Borrowed rather than taken from the cover here
    // because taking them is a pass over the whole picture: the owner does
    // it once when the track is loaded, and a render would otherwise do it
    // again for the same answer.
    const ImagePalette *palette;
    FeatureTracker tracker;
    int frame;
} RenderSource;

void RenderSource_Init(RenderSource *source, const AudioTrack *track,
                       const Image *cover, const ImagePalette *palette);

// Frames from the track. It reports the end of the music once the analysis
// window would run past the last sample.
FrameSource Render_FramesFrom(RenderSource *source);

// Frames into a video file, with progress on stderr. Nobody is watching a
// file being written, so it asks for nothing and the show runs to the end.
typedef struct {
    Encoder *encoder;        // borrowed: the caller opens and closes it
    const AudioTrack *track; // borrowed, for the progress percentage
    int frame;
} RenderSink;

void RenderSink_Init(RenderSink *sink, Encoder *encoder,
                     const AudioTrack *track);

FrameSink Render_FramesTo(RenderSink *sink);

#endif
