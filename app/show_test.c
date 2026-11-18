#include "app/show.h"
#include "tests/check.h"

enum { WIDTH = 16, HEIGHT = 12, FRAME_LOG = 8 };

// A source that hands out a fixed number of frames and then reports that the
// music is over, so a test can prove the loop ends on its own.
typedef struct {
    int remaining;
    int handed;
} FakeCountdownSource;

static bool FakeCountdownSource_Next(void *state, FrameParams *outParams) {
    FakeCountdownSource *source = state;
    if (source->remaining == 0)
        return false;
    source->remaining--;
    outParams->seconds = (float)source->handed / 30.0f;
    source->handed++;
    return true;
}

// A sink that counts frames and records what each one was rendered with, and
// that can be told to report input or to fail on a chosen frame. Frame
// numbers below are 1-based; 0 means never.
typedef struct {
    int presented;
    bool wireframeSeen[FRAME_LOG];
    int quitOn;
    int toggleWireframeOn;
    int failOn;
} FakeRecordingSink;

static bool FakeRecordingSink_Present(void *state, const Framebuffer *fb,
                                      const FrameParams *params,
                                      ShowInput *outInput) {
    FakeRecordingSink *sink = state;
    if (fb == NULL || params == NULL)
        return false;

    if (sink->presented < FRAME_LOG)
        sink->wireframeSeen[sink->presented] = params->wireframe;
    sink->presented++;

    outInput->quit = sink->presented == sink->quitOn;
    outInput->toggleWireframe = sink->presented == sink->toggleWireframeOn;
    return sink->presented != sink->failOn;
}

typedef struct {
    Pipeline *pipeline;
    SceneNode root;
    SceneCamera camera;
} Stage;

// No effects and an empty group: the loop is what is under test, not the
// picture, and an empty scene draws nothing at all.
static bool stage_open(Stage *stage) {
    stage->pipeline = Pipeline_Create(WIDTH, HEIGHT, NULL, 0);
    stage->root = (SceneNode){
        .name = "root", .kind = SCENE_NODE_GROUP, .rest = SCENE_POSE_REST};
    stage->camera =
        (SceneCamera){.distance = 5.0f, .tilt = 0.0f, .fieldOfView = 1.0f};
    return stage->pipeline != NULL;
}

static bool stage_run(Stage *stage, FakeCountdownSource *source,
                      FakeRecordingSink *sink) {
    FrameSource from = {
        .name = "countdown", .Next = FakeCountdownSource_Next, .state = source};
    FrameSink to = {.name = "recording",
                    .Present = FakeRecordingSink_Present,
                    .state = sink};
    ShowScene scene = {.root = &stage->root, .camera = &stage->camera};
    return Show_Run(stage->pipeline, &scene, &from, &to);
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

    ShowScene scene = {.root = &stage.root, .camera = &stage.camera};
    ShowScene rootless = {.camera = &stage.camera};
    ShowScene cameraless = {.root = &stage.root};

    CHECK_ABORTS(Show_Run(NULL, &scene, &from, &to));
    CHECK_ABORTS(Show_Run(stage.pipeline, NULL, &from, &to));
    CHECK_ABORTS(Show_Run(stage.pipeline, &rootless, &from, &to));
    CHECK_ABORTS(Show_Run(stage.pipeline, &cameraless, &from, &to));
    CHECK_ABORTS(Show_Run(stage.pipeline, &scene, NULL, &to));
    CHECK_ABORTS(Show_Run(stage.pipeline, &scene, &from, NULL));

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
    return CHECK_RESULT();
}
