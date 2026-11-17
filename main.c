#include "core/features.h"
#include "core/pipeline.h"
#include "core/scene.h"
#include "draw/framebuffer.h"
#include "effects/registry.h"
#include "mesh/model.h"
#include "platform/clock.h"
#include "platform/decoder.h"
#include "platform/speaker.h"
#include "platform/window.h"
#include <math.h>
#include <stdbool.h>
#include <stdio.h>

// The frame is rendered smaller than the window and stretched to fit: the
// feedback warp and the blur both touch every pixel, and at 1024x768 they
// measured 41 ms a frame against a 33 ms budget, while this size costs about
// 10 ms. SDL does the stretch, so the window is still full size.
static const int FRAME_WIDTH = 512;
static const int FRAME_HEIGHT = 384;
static const int WINDOW_SCALE = 2;
static const int FPS = 30;
static const double MS_PER_UPDATE = 1000.0 / FPS;

// The demo scene, as data. Every number the music touches is in one of these
// tables, so retuning the look means editing them and nothing else.

// The mesh swells with the bass and hops on a beat.
static const SceneBinding MESH_BINDINGS[] = {
    {SCENE_SOURCE_BASS, SCENE_TARGET_SCALE_XYZ, 0.5f, 0.9f},
    {SCENE_SOURCE_BEAT, SCENE_TARGET_POSITION_Y, 0.25f, 0.0f},
    {SCENE_SOURCE_SECONDS, SCENE_TARGET_ROTATION_Y, 0.6f, 0.0f},
};

// The ring around it turns the other way, pushed along by the mids.
static const SceneBinding RING_BINDINGS[] = {
    {SCENE_SOURCE_SECONDS, SCENE_TARGET_ROTATION_Y, -0.35f, 0.0f},
    {SCENE_SOURCE_TREBLE, SCENE_TARGET_ROTATION_Z, 0.4f, 0.0f},
};

// The whole scene leans with the mids, which moves mesh and ring together:
// that is the point of hanging them off one parent.
static const SceneBinding ROOT_BINDINGS[] = {
    {SCENE_SOURCE_MID, SCENE_TARGET_ROTATION_Z, 0.25f, 0.0f},
};

// Bass pulls the camera back, so a loud passage opens the frame up, and a
// beat widens the lens for one window.
static const SceneCameraBinding CAMERA_BINDINGS[] = {
    {SCENE_SOURCE_BASS, SCENE_CAMERA_DISTANCE, 1.5f, 5.5f},
    {SCENE_SOURCE_BEAT, SCENE_CAMERA_FIELD_OF_VIEW, 0.15f, 1.0f},
};

static const SceneCamera CAMERA = {.distance = 5.5f,
                                   .tilt = 0.35f,
                                   .fieldOfView = 1.0f,
                                   .bindings = CAMERA_BINDINGS,
                                   .bindingCount = 2};

// A cylinder of standing waves: the bass deepens the ripple and time moves it
// around, so the geometry itself breathes rather than just being scaled.
static Vector3f ripple(float u, float v, const FrameParams *params) {
    float angle = u * 6.2831853f;
    float wave = sinf(v * 9.4247780f + params->seconds * 2.0f);
    float radius = 1.6f + wave * (0.08f + 0.45f * params->audio.bass);
    return (Vector3f){radius * cosf(angle), (v - 0.5f) * 2.0f,
                      radius * sinf(angle)};
}

static SceneNode sceneChildren[2];
static SceneNode sceneRoot;

// The mesh arrives at runtime, so the tree is wired up once at startup.
static const SceneNode *build_scene(const Model *model) {
    sceneChildren[0] = (SceneNode){.name = "mesh",
                                   .kind = SCENE_NODE_MODEL,
                                   .rest = SCENE_POSE_REST,
                                   .bindings = MESH_BINDINGS,
                                   .bindingCount = 3,
                                   .model = model};
    sceneChildren[1] = (SceneNode){.name = "ring",
                                   .kind = SCENE_NODE_SURFACE,
                                   .rest = SCENE_POSE_REST,
                                   .bindings = RING_BINDINGS,
                                   .bindingCount = 2,
                                   .surface = ripple,
                                   .surfaceColumns = 64,
                                   .surfaceRows = 12,
                                   .color = 0x0B486B};
    sceneRoot = (SceneNode){.name = "root",
                            .kind = SCENE_NODE_GROUP,
                            .rest = SCENE_POSE_REST,
                            .bindings = ROOT_BINDINGS,
                            .bindingCount = 1,
                            .children = sceneChildren,
                            .childCount = 2};
    return &sceneRoot;
}

// Everything the frame loop reads: the mesh, the music (empty when none was
// given) and the beat history the features are measured against.
typedef struct {
    Model model;
    AudioTrack track;
    FeatureTracker tracker;
    bool hasAudio;
} Show;

// Measures the window of samples under the playback cursor, or stands in for
// it with a sine when there is no track: either way the scene gets the same
// kind of numbers. False means the music ran out, and a show is as long as
// its music; without a track there is nothing to run out of.
static bool listen(Show *show, FrameParams *params) {
    if (!show->hasAudio) {
        params->audio = Features_Idle(params->seconds);
        return true;
    }

    Speaker_Feed(&show->track);
    int played = Speaker_PlayedSamples();
    if (played + FEATURES_WINDOW > show->track.sampleCount)
        return false;

    params->audio =
        FeatureTracker_Update(&show->tracker, show->track.samples + played,
                              FEATURES_WINDOW, show->track.sampleRate);
    return true;
}

static void show_destroy(Show *show) {
    AudioTrack_Destroy(&show->track);
    Model_Destroy(&show->model);
}

static void run(Show *show, Pipeline *pipeline) {
    const SceneNode *root = build_scene(&show->model);
    bool running = true;
    FrameParams params = {0};
    double previous = Clock_Seconds();
    double lag = 0.0;

    while (running) {
        double current = Clock_Seconds();
        lag += (current - previous) * 1000;
        previous = current;

        WindowEvent event;
        while (Window_PollEvent(&event)) {
            if (event.type == WINDOW_EVENT_QUIT ||
                (event.type == WINDOW_EVENT_KEY_DOWN &&
                 event.key == WINDOW_KEY_ESCAPE)) {
                running = false;
            }
            if (event.type == WINDOW_EVENT_KEY_DOWN &&
                event.key == WINDOW_KEY_W) {
                params.wireframe = !params.wireframe;
            }
        }

        while (lag >= MS_PER_UPDATE) {
            params.seconds += (float)(MS_PER_UPDATE / 1000.0);
            lag -= MS_PER_UPDATE;
        }

        if (!listen(show, &params))
            break;

        const Framebuffer *frame =
            Pipeline_RenderFrame(pipeline, root, &CAMERA, &params);
        Window_Present(Framebuffer_Pixels(frame));
    }
}

int main(int argc, char **argv) {
    if (argc < 2 || argc > 3) {
        fprintf(stderr, "ERROR: usage %s model.obj [track.mp3]\n", argv[0]);
        return -1;
    }

    Show show = {0};
    FeatureTracker_Init(&show.tracker);
    if (!Model_ParseWavefrontObj(argv[1], &show.model))
        return -1;
    Model_FitToUnitBox(&show.model);

    // Without music the visuals still run, on Features_Idle: a demo should
    // not die because an audio device is missing.
    show.hasAudio = argc == 3 && Decoder_LoadTrack(argv[2], &show.track) &&
                    Speaker_Open(show.track.sampleRate);

    int effectCount = 0;
    const Plugin *const *effects = Effects_Default(&effectCount);
    Pipeline *pipeline =
        Pipeline_Create(FRAME_WIDTH, FRAME_HEIGHT, effects, effectCount);
    if (pipeline == NULL) {
        show_destroy(&show);
        return -1;
    }

    if (!Window_Open("cg-project", FRAME_WIDTH, FRAME_HEIGHT, WINDOW_SCALE)) {
        Window_Close();
        Pipeline_Destroy(pipeline);
        show_destroy(&show);
        return -1;
    }

    run(&show, pipeline);

    Speaker_Close();
    Window_Close();
    Pipeline_Destroy(pipeline);
    show_destroy(&show);
}
