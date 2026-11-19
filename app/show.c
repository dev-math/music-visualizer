#include "app/show.h"
#include <assert.h>
#include <math.h>
#include <stddef.h>

static const double MS_PER_FRAME = 1000.0 / SHOW_FPS;

// A frame boundary measured through a float clock does not land exactly:
// one frame of wall time can arrive as a hair under MS_PER_FRAME, and
// without this a loop running at exactly 30 fps would advance scene time
// every other frame and play at half speed. A microsecond is 0.003% of a
// frame, far below anything visible.
static const double FRAME_EPSILON_MS = 0.001;

void FrameClock_Start(FrameClock *clock, double now) {
    assert(clock != NULL);
    *clock = (FrameClock){.previous = now};
}

// Time that has not added up to a whole frame yet is kept in lag, so it is
// not lost: thirty 20 ms frames still make one second of scene time.
float FrameClock_Advance(FrameClock *clock, double now) {
    assert(clock != NULL);

    clock->lag += (now - clock->previous) * 1000.0;
    clock->previous = now;
    while (clock->lag + FRAME_EPSILON_MS >= MS_PER_FRAME) {
        clock->seconds += (float)(MS_PER_FRAME / 1000.0);
        clock->lag -= MS_PER_FRAME;
    }
    return clock->seconds;
}

// How much a hard cut raises its own threshold, and how long that takes to
// ease back. Raising it past anything the music can reach is what stops a
// loud passage cutting on every frame; the half-life is then the shortest
// gap between two hard cuts. Milkdrop doubles and decays the same way.
static const float HARD_CUT_RISE = 2.0f;
static const float HARD_CUT_HALF_LIFE = 20.0f;

// Where the show is: which preset is up, when it started, how long it is
// being held for, whether it is waiting for a beat to move on, and how loud
// the music has to get to cut straight to the next one.
typedef struct {
    const ShowPresets *presets;
    int current;
    float startedAt;
    float holdFor;
    bool dueForAChange;
    float cutThreshold;
    float lastSeconds;
    unsigned seed;
} PresetWalk;

// A small linear congruential generator, so the order of presets is
// reproducible from a seed -- a render has to be repeatable -- and does not
// touch rand(), whose state belongs to the whole process.
static unsigned next_random(unsigned *seed) {
    *seed = *seed * 1103515245u + 12345u;
    return (*seed >> 16) & 0x7FFFu;
}

// Never the same preset twice in a row: a change the viewer cannot see is
// worse than no change at all. Drawn from the others, so with two presets it
// alternates and with one it stays put.
// How long the preset starting now is held for: the base time plus its own
// slice of the jitter. Drawn from the seeded generator rather than the
// clock, so a render stays reproducible frame for frame.
static float hold_for(PresetWalk *walk) {
    float jitter = walk->presets->holdJitterSeconds;
    if (jitter <= 0.0f)
        return walk->presets->holdSeconds;

    float share = (float)(next_random(&walk->seed) % 1000u) / 1000.0f;
    return walk->presets->holdSeconds + share * jitter;
}

static void change_preset(PresetWalk *walk, float seconds) {
    int count = walk->presets->count;
    if (count > 1) {
        int step = (int)(next_random(&walk->seed) % (unsigned)(count - 1));
        walk->current = (walk->current + 1 + step) % count;
    }
    walk->startedAt = seconds;
    walk->holdFor = hold_for(walk);
    walk->dueForAChange = false;
}

// A hit big enough to cut on, which also raises the bar for the next one.
// Without that rise the whole of a loud chorus would clear the threshold and
// the show would change preset on every frame of it.
static bool hard_cut(PresetWalk *walk, const FrameParams *params,
                     float elapsed) {
    float base = walk->presets->hardCutThreshold;
    if (base <= 0.0f)
        return false;

    float loudness =
        params->audio.bass + params->audio.mid + params->audio.treble;
    if (loudness > walk->cutThreshold) {
        walk->cutThreshold *= HARD_CUT_RISE;
        return true;
    }

    float over = walk->cutThreshold - base;
    if (over > 0.0f)
        walk->cutThreshold =
            base + over * powf(0.5f, elapsed / HARD_CUT_HALF_LIFE);
    return false;
}

// Milkdrop moves on by itself after a while; waiting for the next beat means
// the change lands with the music rather than in the middle of a bar. A big
// enough hit does not wait at all, and neither does the viewer asking for
// the next one.
static void consider_a_change(PresetWalk *walk, const FrameParams *params,
                              bool asked) {
    float elapsed = params->seconds - walk->lastSeconds;
    walk->lastSeconds = params->seconds;

    if (asked) {
        change_preset(walk, params->seconds);
        return;
    }

    if (hard_cut(walk, params, elapsed > 0.0f ? elapsed : 0.0f)) {
        change_preset(walk, params->seconds);
        return;
    }

    if (walk->holdFor > 0.0f &&
        params->seconds - walk->startedAt >= walk->holdFor)
        walk->dueForAChange = true;
    if (walk->dueForAChange && params->audio.beat)
        change_preset(walk, params->seconds);
}

static bool presets_are_sound(const ShowPresets *presets) {
    if (presets == NULL || presets->presets == NULL || presets->count < 1)
        return false;
    for (int at = 0; at < presets->count; at++) {
        const SceneLook *look = &presets->presets[at].look;
        if (look->root == NULL || look->camera == NULL)
            return false;
    }
    return true;
}

bool Show_Run(Pipeline *pipeline, const ShowPresets *presets,
              const FrameSource *source, const FrameSink *sink) {
    // Checked outside the assert as well, so the function is not left
    // unused once NDEBUG removes it: the release build warns about that, and
    // walking a handful of presets once per show costs nothing.
    bool sound = presets_are_sound(presets);
    assert(pipeline != NULL && sound);
    assert(source != NULL && source->Next != NULL);
    assert(sink != NULL && sink->Present != NULL);
    (void)sound;

    bool wireframe = false;
    bool showCover = true;
    // The threshold starts at the base rather than zero, or the first frame
    // of any sound at all would read as a hit worth cutting on.
    PresetWalk walk = {.presets = presets,
                       .seed = presets->seed,
                       .cutThreshold = presets->hardCutThreshold};
    // The first preset is drawn from the seed too, so the show does not
    // always open on the same one.
    if (presets->count > 1)
        walk.current =
            (int)(next_random(&walk.seed) % (unsigned)presets->count);
    walk.holdFor = hold_for(&walk);

    while (true) {
        // Declared inside the loop, so a source that pointed at a window of
        // samples last frame cannot leave that pointer behind for the next
        // frame to draw from.
        FrameParams params = {0};
        if (!source->Next(source->state, &params))
            return true;

        // The source says what the music is doing; which look it is wearing,
        // and what the viewer has asked for on top of that, is the loop's own
        // business.
        const SceneLook *look = &presets->presets[walk.current].look;
        params.visual = look->visual;
        params.wireframe = wireframe;
        // Dropped here rather than in the effect, because the effect already
        // does nothing without a cover: one way of saying "no cover", not
        // two.
        if (!showCover)
            params.cover = NULL;
        const Framebuffer *frame =
            Pipeline_RenderFrame(pipeline, look->root, look->camera, &params);

        ShowInput input = {0};
        if (!sink->Present(sink->state, frame, &params, &input))
            return false;
        if (input.quit)
            return true;
        if (input.toggleWireframe)
            wireframe = !wireframe;
        if (input.toggleCover)
            showCover = !showCover;
        consider_a_change(&walk, &params, input.nextPreset);
    }
}
