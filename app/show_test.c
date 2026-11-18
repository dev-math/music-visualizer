#include "app/show.h"
#include "tests/check.h"

enum { WIDTH = 16, HEIGHT = 12, FRAME_LOG = 8 };

// A source that hands out a fixed number of frames and then reports that the
// music is over, so a test can prove the loop ends on its own.
typedef struct {
    int remaining;
    int handed;
    int beatEvery;         // 0 for no beats at all
    float secondsPerFrame; // 0 means one thirtieth, the usual frame
} FakeCountdownSource;

static bool FakeCountdownSource_Next(void *state, FrameParams *outParams) {
    FakeCountdownSource *source = state;
    if (source->remaining == 0)
        return false;
    source->remaining--;

    float step =
        source->secondsPerFrame > 0.0f ? source->secondsPerFrame : 1.0f / 30.0f;
    outParams->seconds = (float)source->handed * step;
    outParams->audio.beat =
        source->beatEvery > 0 && source->handed % source->beatEvery == 0;
    source->handed++;
    return true;
}

// A sink that counts frames and records what each one was rendered with, and
// that can be told to report input or to fail on a chosen frame. Frame
// numbers below are 1-based; 0 means never.
typedef struct {
    int presented;
    bool wireframeSeen[FRAME_LOG];
    // Each fake preset is given a zoomRate of its own index, so the knobs
    // the loop copied into the frame say which preset was up.
    float presetSeen[FRAME_LOG];
    int quitOn;
    int toggleWireframeOn;
    int nextPresetOn;
    int failOn;
} FakeRecordingSink;

static bool FakeRecordingSink_Present(void *state, const Framebuffer *fb,
                                      const FrameParams *params,
                                      ShowInput *outInput) {
    FakeRecordingSink *sink = state;
    if (fb == NULL || params == NULL)
        return false;

    if (sink->presented < FRAME_LOG) {
        sink->wireframeSeen[sink->presented] = params->wireframe;
        sink->presetSeen[sink->presented] = params->visual.zoomRate;
    }
    sink->presented++;

    outInput->quit = sink->presented == sink->quitOn;
    outInput->toggleWireframe = sink->presented == sink->toggleWireframeOn;
    outInput->nextPreset = sink->presented == sink->nextPresetOn;
    return sink->presented != sink->failOn;
}

enum { STAGE_PRESETS = 3 };

typedef struct {
    Pipeline *pipeline;
    SceneNode root;
    SceneCamera camera;
    ScenePreset presets[STAGE_PRESETS];
} Stage;

// No effects and an empty group: the loop is what is under test, not the
// picture, and an empty scene draws nothing at all.
static bool stage_open(Stage *stage) {
    stage->pipeline = Pipeline_Create(WIDTH, HEIGHT, NULL, 0);
    stage->root = (SceneNode){
        .name = "root", .kind = SCENE_NODE_GROUP, .rest = SCENE_POSE_REST};
    stage->camera =
        (SceneCamera){.distance = 5.0f, .tilt = 0.0f, .fieldOfView = 1.0f};

    // The same scene three times over, told apart only by their knobs.
    for (int at = 0; at < STAGE_PRESETS; at++)
        stage->presets[at] =
            (ScenePreset){.name = "fake",
                          .category = "test",
                          .look = {.root = &stage->root,
                                   .camera = &stage->camera,
                                   .visual = {.zoomRate = (float)at}}};
    return stage->pipeline != NULL;
}

static bool stage_run(Stage *stage, FakeCountdownSource *source,
                      FakeRecordingSink *sink) {
    FrameSource from = {
        .name = "countdown", .Next = FakeCountdownSource_Next, .state = source};
    FrameSink to = {.name = "recording",
                    .Present = FakeRecordingSink_Present,
                    .state = sink};
    ShowPresets presets = {.presets = stage->presets, .count = 1};
    return Show_Run(stage->pipeline, &presets, &from, &to);
}

static int should_end_when_the_music_runs_out(void) {
    Stage stage;
    CHECK_AND_FAIL(stage_open(&stage));

    FakeCountdownSource source = {.remaining = 5};
    FakeRecordingSink sink = {0};
    bool completed = stage_run(&stage, &source, &sink);

    Pipeline_Destroy(stage.pipeline);
    CHECK(completed);
    CHECK(sink.presented == 5);
    CHECK(source.remaining == 0);
    return CHECK_RESULT();
}

// A source with nothing to give is not an error: it is a show of no frames.
static int should_present_nothing_when_the_source_is_empty(void) {
    Stage stage;
    CHECK_AND_FAIL(stage_open(&stage));

    FakeCountdownSource source = {.remaining = 0};
    FakeRecordingSink sink = {0};
    bool completed = stage_run(&stage, &source, &sink);

    Pipeline_Destroy(stage.pipeline);
    CHECK(completed);
    CHECK(sink.presented == 0);
    return CHECK_RESULT();
}

// Quitting is the viewer's choice and leaves music unplayed, so the loop must
// stop asking the source for more.
static int should_stop_when_the_viewer_quits(void) {
    Stage stage;
    CHECK_AND_FAIL(stage_open(&stage));

    FakeCountdownSource source = {.remaining = 100};
    FakeRecordingSink sink = {.quitOn = 3};
    bool completed = stage_run(&stage, &source, &sink);

    Pipeline_Destroy(stage.pipeline);
    CHECK(completed);
    CHECK(sink.presented == 3);
    CHECK(source.handed == 3);
    return CHECK_RESULT();
}

// A sink that has broken is a failed run, unlike a viewer who has had enough.
static int should_report_a_failing_sink(void) {
    Stage stage;
    CHECK_AND_FAIL(stage_open(&stage));

    FakeCountdownSource source = {.remaining = 100};
    FakeRecordingSink sink = {.failOn = 2};
    bool completed = stage_run(&stage, &source, &sink);

    Pipeline_Destroy(stage.pipeline);
    CHECK(!completed);
    CHECK(sink.presented == 2);
    return CHECK_RESULT();
}

// Input arrives after a frame is on screen, so it can only change the next
// one, and it stays changed until something toggles it back.
static int should_carry_input_into_the_following_frames(void) {
    Stage stage;
    CHECK_AND_FAIL(stage_open(&stage));

    FakeCountdownSource source = {.remaining = 4};
    FakeRecordingSink sink = {.toggleWireframeOn = 2};
    bool completed = stage_run(&stage, &source, &sink);

    Pipeline_Destroy(stage.pipeline);
    CHECK(completed);
    CHECK_AND_FAIL(sink.presented == 4);
    CHECK(!sink.wireframeSeen[0]);
    CHECK(!sink.wireframeSeen[1]);
    CHECK(sink.wireframeSeen[2]);
    CHECK(sink.wireframeSeen[3]);
    return CHECK_RESULT();
}

static int should_reject_a_missing_piece(void) {
    Stage stage;
    CHECK_AND_FAIL(stage_open(&stage));

    FakeCountdownSource source = {.remaining = 1};
    FakeRecordingSink sink = {0};
    FrameSource from = {.name = "countdown",
                        .Next = FakeCountdownSource_Next,
                        .state = &source};
    FrameSink to = {.name = "recording",
                    .Present = FakeRecordingSink_Present,
                    .state = &sink};

    ShowPresets presets = {.presets = stage.presets, .count = 1};
    ShowPresets none = {.presets = stage.presets, .count = 0};
    ScenePreset rootless = {.name = "rootless",
                            .look = {.camera = &stage.camera}};
    ShowPresets broken = {.presets = &rootless, .count = 1};

    CHECK_ABORTS(Show_Run(NULL, &presets, &from, &to));
    CHECK_ABORTS(Show_Run(stage.pipeline, NULL, &from, &to));
    CHECK_ABORTS(Show_Run(stage.pipeline, &none, &from, &to));
    CHECK_ABORTS(Show_Run(stage.pipeline, &broken, &from, &to));
    CHECK_ABORTS(Show_Run(stage.pipeline, &presets, NULL, &to));
    CHECK_ABORTS(Show_Run(stage.pipeline, &presets, &from, NULL));

    Pipeline_Destroy(stage.pipeline);
    return CHECK_RESULT();
}

// Wall time arrives in whatever lumps the machine manages; scene time has to
// come out in whole frames, with the remainder kept for next time.
typedef struct {
    const char *name;
    double elapsed; // seconds handed to one Advance call
    float expected; // scene seconds after it
} ClockCase;

// Scene time is a sum of frame-sized steps, so it is compared with a
// tolerance: adding 1/30 fifteen times is not bit-for-bit 15/30.
static bool near(float a, float b) { return fabsf(a - b) < 1e-5f; }

static int should_advance_in_whole_frames(const ClockCase *c) {
    FrameClock clock;
    FrameClock_Start(&clock, 1000.0);
    CHECK(near(FrameClock_Advance(&clock, 1000.0 + c->elapsed), c->expected));
    return CHECK_RESULT();
}

// Three half-frames are one whole frame and a half left over: a loop running
// at twice the frame rate must not stand still.
static int should_keep_the_remainder(void) {
    FrameClock clock;
    FrameClock_Start(&clock, 0.0);

    double half = 1.0 / (2 * SHOW_FPS);
    CHECK(FrameClock_Advance(&clock, half) == 0.0f);
    CHECK(near(FrameClock_Advance(&clock, 2 * half), 1.0f / SHOW_FPS));
    CHECK(near(FrameClock_Advance(&clock, 3 * half), 1.0f / SHOW_FPS));
    CHECK(near(FrameClock_Advance(&clock, 4 * half), 2.0f / SHOW_FPS));
    return CHECK_RESULT();
}

// Helper for the switching tests: runs a show over the whole preset table.
static bool run_presets(Stage *stage, ShowPresets *presets,
                        FakeCountdownSource *source, FakeRecordingSink *sink) {
    FrameSource from = {
        .name = "countdown", .Next = FakeCountdownSource_Next, .state = source};
    FrameSink to = {.name = "recording",
                    .Present = FakeRecordingSink_Present,
                    .state = sink};
    presets->presets = stage->presets;
    return Show_Run(stage->pipeline, presets, &from, &to);
}

// One preset is the simple case: there is nothing to change to, however long
// the show runs and however many beats go past.
static int should_stay_on_a_single_preset(void) {
    Stage stage;
    CHECK_AND_FAIL(stage_open(&stage));

    FakeCountdownSource source = {
        .remaining = 6, .beatEvery = 1, .secondsPerFrame = 10.0f};
    FakeRecordingSink sink = {0};
    ShowPresets presets = {.count = 1, .holdSeconds = 1.0f};
    bool completed = run_presets(&stage, &presets, &source, &sink);

    Pipeline_Destroy(stage.pipeline);
    CHECK(completed);
    CHECK_AND_FAIL(sink.presented == 6);
    for (int frame = 0; frame < 6; frame++)
        CHECK_AND_FAIL(sink.presetSeen[frame] == 0.0f);
    return CHECK_RESULT();
}

// The hold time starting a change is not enough: it waits for the music.
static int should_wait_for_a_beat_before_changing(void) {
    Stage stage;
    CHECK_AND_FAIL(stage_open(&stage));

    // A second of scene time per frame, a hold of one second, and no beats
    // at all: the change is due from the second frame onward and never comes.
    FakeCountdownSource source = {.remaining = 5, .secondsPerFrame = 1.0f};
    FakeRecordingSink sink = {0};
    ShowPresets presets = {
        .count = STAGE_PRESETS, .holdSeconds = 1.0f, .seed = 7};
    bool completed = run_presets(&stage, &presets, &source, &sink);

    Pipeline_Destroy(stage.pipeline);
    CHECK(completed);
    CHECK_AND_FAIL(sink.presented == 5);
    for (int frame = 1; frame < 5; frame++)
        CHECK_AND_FAIL(sink.presetSeen[frame] == sink.presetSeen[0]);
    return CHECK_RESULT();
}

// With beats, the first one after the hold moves it on.
static int should_change_on_the_first_beat_after_the_hold(void) {
    Stage stage;
    CHECK_AND_FAIL(stage_open(&stage));

    // A beat every fourth frame, a second per frame, a two-second hold: the
    // change is due at frame 2 and lands on the beat at frame 4.
    FakeCountdownSource source = {
        .remaining = 7, .beatEvery = 4, .secondsPerFrame = 1.0f};
    FakeRecordingSink sink = {0};
    ShowPresets presets = {
        .count = STAGE_PRESETS, .holdSeconds = 2.0f, .seed = 3};
    bool completed = run_presets(&stage, &presets, &source, &sink);

    Pipeline_Destroy(stage.pipeline);
    CHECK(completed);
    CHECK_AND_FAIL(sink.presented == 7);
    for (int frame = 1; frame <= 4; frame++)
        CHECK_AND_FAIL(sink.presetSeen[frame] == sink.presetSeen[0]);
    CHECK(sink.presetSeen[5] != sink.presetSeen[0]);
    return CHECK_RESULT();
}

// Asking for the next one does not wait for a beat, or the key would feel
// broken in a quiet passage.
static int should_change_at_once_when_asked(void) {
    Stage stage;
    CHECK_AND_FAIL(stage_open(&stage));

    FakeCountdownSource source = {.remaining = 4};
    FakeRecordingSink sink = {.nextPresetOn = 2};
    ShowPresets presets = {.count = STAGE_PRESETS, .seed = 11};
    bool completed = run_presets(&stage, &presets, &source, &sink);

    Pipeline_Destroy(stage.pipeline);
    CHECK(completed);
    CHECK_AND_FAIL(sink.presented == 4);
    CHECK(sink.presetSeen[1] == sink.presetSeen[0]);
    CHECK(sink.presetSeen[2] != sink.presetSeen[1]);
    return CHECK_RESULT();
}

// A change nobody can see is worse than no change, so it never lands on the
// preset it was already showing. A beat on every frame and a hold shorter
// than a frame means it changes as often as it possibly can.
static int should_never_repeat_the_preset_it_is_leaving(void) {
    Stage stage;
    CHECK_AND_FAIL(stage_open(&stage));

    FakeCountdownSource source = {
        .remaining = FRAME_LOG, .beatEvery = 1, .secondsPerFrame = 1.0f};
    FakeRecordingSink sink = {0};
    ShowPresets presets = {
        .count = STAGE_PRESETS, .holdSeconds = 0.5f, .seed = 99};
    bool completed = run_presets(&stage, &presets, &source, &sink);

    Pipeline_Destroy(stage.pipeline);
    CHECK(completed);
    CHECK_AND_FAIL(sink.presented == FRAME_LOG);
    // The first change can only happen after the first frame has been shown,
    // so frames 0 and 1 are the same preset; every frame after that is a
    // change, and no change may land where it already was.
    for (int frame = 2; frame < FRAME_LOG; frame++)
        CHECK_AND_FAIL(sink.presetSeen[frame] != sink.presetSeen[frame - 1]);
    return CHECK_RESULT();
}

// The same seed has to give the same order, or a render would not be
// repeatable.
static int should_follow_the_same_order_from_the_same_seed(void) {
    float seen[2][FRAME_LOG];
    for (int pass = 0; pass < 2; pass++) {
        Stage stage;
        CHECK_AND_FAIL(stage_open(&stage));

        FakeCountdownSource source = {
            .remaining = FRAME_LOG, .beatEvery = 1, .secondsPerFrame = 1.0f};
        FakeRecordingSink sink = {0};
        ShowPresets presets = {
            .count = STAGE_PRESETS, .holdSeconds = 0.5f, .seed = 2026};
        bool completed = run_presets(&stage, &presets, &source, &sink);
        Pipeline_Destroy(stage.pipeline);

        CHECK_AND_FAIL(completed);
        for (int frame = 0; frame < FRAME_LOG; frame++)
            seen[pass][frame] = sink.presetSeen[frame];
    }

    for (int frame = 0; frame < FRAME_LOG; frame++)
        CHECK_AND_FAIL(seen[0][frame] == seen[1][frame]);
    return CHECK_RESULT();
}

int main(void) {
    static const ClockCase clocks[] = {
        {.name = "no time at all", .elapsed = 0.0, .expected = 0.0f},
        {.name = "not yet a frame", .elapsed = 0.01, .expected = 0.0f},
        {.name = "one frame", .elapsed = 1.0 / 30, .expected = 1.0f / 30},
        {.name = "half a second", .elapsed = 0.5, .expected = 15.0f / 30},
        {.name = "a long stall", .elapsed = 2.0, .expected = 60.0f / 30},
    };
    CHECK_EACH_CASE(clocks, should_advance_in_whole_frames);
    CHECK_RUN(should_keep_the_remainder);

    CHECK_RUN(should_end_when_the_music_runs_out);
    CHECK_RUN(should_present_nothing_when_the_source_is_empty);
    CHECK_RUN(should_stop_when_the_viewer_quits);
    CHECK_RUN(should_report_a_failing_sink);
    CHECK_RUN(should_carry_input_into_the_following_frames);
    CHECK_RUN(should_reject_a_missing_piece);
    CHECK_RUN(should_stay_on_a_single_preset);
    CHECK_RUN(should_wait_for_a_beat_before_changing);
    CHECK_RUN(should_change_on_the_first_beat_after_the_hold);
    CHECK_RUN(should_change_at_once_when_asked);
    CHECK_RUN(should_never_repeat_the_preset_it_is_leaving);
    CHECK_RUN(should_follow_the_same_order_from_the_same_seed);

    return CHECK_RESULT();
}
