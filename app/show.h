#ifndef APP_SHOW_H
#define APP_SHOW_H

#include "core/pipeline.h"
#include "core/scene.h"
#include "draw/framebuffer.h"
#include <stdbool.h>

// The frame loop, once, for every way of running the visualizer. What differs
// between watching a track play, following someone else's playback and
// rendering to a file is only where a frame's time and audio come from and
// where the finished frame goes -- so those are the two things named here,
// and the loop itself is written down once.
//
// Nothing in this module talks to SDL, ffmpeg or a socket: a source and a
// sink are function pointers plus a state pointer the loop never looks into,
// which is also what lets the loop be tested against fakes.

// Where a frame's time and audio come from. Returns false when the music has
// run out, and a show is as long as its music: that is what ends a run.
typedef struct {
    const char *name;
    bool (*Next)(void *state, FrameParams *outParams);
    void *state;
} FrameSource;

// What the viewer did while the last frame was on screen. A sink with nobody
// watching (a file) leaves this zeroed and the show runs to the end.
typedef struct {
    bool quit;
    bool toggleWireframe;
} ShowInput;

// Where a finished frame goes. It is handed the frame's parameters too, so a
// sink can report progress without keeping its own clock. Returns false if
// the sink itself has failed -- a broken pipe, a lost window -- which ends
// the run and is reported as a failure, unlike a viewer asking to quit.
typedef struct {
    const char *name;
    bool (*Present)(void *state, const Framebuffer *fb,
                    const FrameParams *params, ShowInput *outInput);
    void *state;
} FrameSink;

// Runs until the source runs out or the viewer quits, rendering one frame per
// turn through the pipeline and handing it to the sink. Returns false only if
// the sink failed; running out of music is a complete show, not an error.
bool Show_Run(Pipeline *pipeline, const SceneNode *root,
              const SceneCamera *camera, const FrameSource *source,
              const FrameSink *sink);

#endif
