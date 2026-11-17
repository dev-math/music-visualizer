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
    return Show_Run(stage->pipeline, &stage->root, &stage->camera, &from, &to);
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

    CHECK_ABORTS(Show_Run(NULL, &stage.root, &stage.camera, &from, &to));
    CHECK_ABORTS(Show_Run(stage.pipeline, NULL, &stage.camera, &from, &to));
    CHECK_ABORTS(Show_Run(stage.pipeline, &stage.root, NULL, &from, &to));
    CHECK_ABORTS(
        Show_Run(stage.pipeline, &stage.root, &stage.camera, NULL, &to));
    CHECK_ABORTS(
        Show_Run(stage.pipeline, &stage.root, &stage.camera, &from, NULL));

    Pipeline_Destroy(stage.pipeline);
    return CHECK_RESULT();
}

int main(void) {
    CHECK_RUN(should_end_when_the_music_runs_out);
    CHECK_RUN(should_present_nothing_when_the_source_is_empty);
    CHECK_RUN(should_stop_when_the_viewer_quits);
    CHECK_RUN(should_report_a_failing_sink);
    CHECK_RUN(should_carry_input_into_the_following_frames);
    CHECK_RUN(should_reject_a_missing_piece);
    return CHECK_RESULT();
}
