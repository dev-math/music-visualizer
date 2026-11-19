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

// Frames a second. Scene time is quantised to this, so a scene driven by
// time looks the same on a machine that renders faster or slower.
enum { SHOW_FPS = 30 };

// Scene time, advanced in whole frames however much wall time has actually
// passed. Every source needs this and they all need it to mean the same
// thing, so it lives here rather than in each of them. The current time is
// passed in rather than read, which keeps this arithmetic and nothing else.
typedef struct {
    double previous; // the last reading handed in
    double lag;      // wall time not yet turned into frames, in milliseconds
    float seconds;   // scene time so far
} FrameClock;

void FrameClock_Start(FrameClock *clock, double now);

// Scene time after folding in however long it has been since the last call.
float FrameClock_Advance(FrameClock *clock, double now);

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
    bool nextPreset; // move on now, without waiting for the hold or a beat
    // Hide the track's cover art, or show it again. A backdrop that fills
    // the frame is the one effect that can hide what you are trying to look
    // at, so it is the one with a key to turn it off.
    bool toggleCover;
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

// What to show, and when to show something else. Milkdrop picks a preset at
// random and moves on by itself, so that is what this describes: a table of
// presets, how long to hold one, and the seed the order comes from.
//
// One preset with holdSeconds 0 is the simple case -- that look, for the
// whole show -- so a caller with nothing to choose between needs no special
// case.
typedef struct {
    const ScenePreset *presets; // caller-owned, normally static
    int count;                  // >= 1
    // Seconds before moving on, after which the change waits for the next
    // beat so it lands with the music. 0 never moves on by itself.
    float holdSeconds;
    // Up to this much more, drawn per preset. Milkdrop holds a preset for a
    // base time plus a random extra, and that is most of why its shows do
    // not feel scheduled: a fixed hold has every change land on the beat of
    // a metronome the viewer starts to anticipate. 0 for a fixed hold.
    float holdJitterSeconds;
    // Loudness that cuts to the next preset at once, out of a possible 3
    // (the three bands added up, each one 0..1). This is Milkdrop's "hard
    // cut": a big enough hit changes the preset there and then instead of
    // waiting out the hold.
    //
    // It protects itself from firing over and over -- each cut multiplies
    // the threshold, which then eases back down -- so a loud passage gives
    // one change and not thirty. 0 for no hard cuts, which is Milkdrop's
    // own default.
    float hardCutThreshold;
    unsigned seed; // the same seed gives the same order of presets
} ShowPresets;

// Runs until the source runs out or the viewer quits, rendering one frame per
// turn through the pipeline and handing it to the sink. Returns false only if
// the sink failed; running out of music is a complete show, not an error.
bool Show_Run(Pipeline *pipeline, const ShowPresets *presets,
              const FrameSource *source, const FrameSink *sink);

#endif
