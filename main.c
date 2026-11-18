#include "app/follow.h"
#include "app/render.h"
#include "app/show.h"
#include "core/features.h"
#include "core/pipeline.h"
#include "core/scene.h"
#include "draw/framebuffer.h"
#include "effects/registry.h"
#include "mesh/model.h"
#include "platform/clock.h"
#include "platform/decoder.h"
#include "platform/encoder.h"
#include "platform/mpd.h"
#include "platform/speaker.h"
#include "platform/window.h"
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The wiring: this file turns command-line arguments into one source of
// frames and one place to put them, hands both to the frame loop in app/, and
// owns the two pieces that need SDL (the window sink and playing a track
// through the speaker). Everything else it touches is SDL-free.

// The frame is rendered smaller than the window and stretched to fit: the
// feedback warp and the blur both touch every pixel, and at 1024x768 they
// measured 41 ms a frame against a 33 ms budget, while this size costs about
// 10 ms. SDL does the stretch, so the window is still full size.
static const int FRAME_WIDTH = 512;
static const int FRAME_HEIGHT = 384;
static const int WINDOW_SCALE = 2;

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

// What the demo scene asks the effect chain for. These were constants inside
// the effects until presets needed to differ: the numbers are the same ones,
// read back as a preset's worth of motion.
static const VisualKnobs DEMO_VISUAL = {
    .zoomRate = 0.015f, // a slow drift outward
    .fade = 0.06f,      // a medium trail
    .blurPasses = 1,
    .audioGain = 1.0f,
};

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

static SceneNode ring_node(void) {
    return (SceneNode){.name = "ring",
                       .kind = SCENE_NODE_SURFACE,
                       .rest = SCENE_POSE_REST,
                       .bindings = RING_BINDINGS,
                       .bindingCount = 2,
                       .surface = ripple,
                       .surfaceColumns = 64,
                       .surfaceRows = 12,
                       .color = 0x0B486B};
}

static SceneNode mesh_node(const Model *model) {
    return (SceneNode){.name = "mesh",
                       .kind = SCENE_NODE_MODEL,
                       .rest = SCENE_POSE_REST,
                       .bindings = MESH_BINDINGS,
                       .bindingCount = 3,
                       .model = model};
}

// The mesh is optional and arrives at runtime, so the tree is wired up once
// at startup: without one the ring is the whole show.
static const SceneNode *build_scene(const Model *model) {
    int count = 0;
    sceneChildren[count++] = ring_node();
    if (model != NULL)
        sceneChildren[count++] = mesh_node(model);

    sceneRoot = (SceneNode){.name = "root",
                            .kind = SCENE_NODE_GROUP,
                            .rest = SCENE_POSE_REST,
                            .bindings = ROOT_BINDINGS,
                            .bindingCount = 1,
                            .children = sceneChildren,
                            .childCount = count};
    return &sceneRoot;
}

// Everything the frame loop reads to answer "what is the music doing now":
// the track (empty when none was given), the beat history the features are
// measured against, and how much wall time is still waiting to become frames.
typedef struct {
    AudioTrack track;
    FeatureTracker tracker;
    bool hasAudio;
    FrameClock clock;
} Playback;

// Measures the window of samples under the playback cursor, or stands in for
// it with a sine when there is no track: either way the scene gets the same
// kind of numbers. False means the music ran out, and a show is as long as
// its music; without a track there is nothing to run out of.
static bool listen(Playback *playback, FrameParams *params) {
    if (!playback->hasAudio) {
        params->audio = Features_Idle(params->seconds);
        return true;
    }

    Speaker_Feed(&playback->track);
    int played = Speaker_PlayedSamples();
    if (played + FEATURES_WINDOW > playback->track.sampleCount)
        return false;

    const float *window = playback->track.samples + played;
    params->audio =
        FeatureTracker_Update(&playback->tracker, window, FEATURES_WINDOW,
                              playback->track.sampleRate);
    FrameParams_SetMusic(params, window, FEATURES_WINDOW, &playback->tracker);
    return true;
}

static bool playback_next(void *state, FrameParams *outParams) {
    Playback *playback = state;
    outParams->seconds = FrameClock_Advance(&playback->clock, Clock_Seconds());
    return listen(playback, outParams);
}

static bool window_present(void *state, const Framebuffer *fb,
                           const FrameParams *params, ShowInput *outInput) {
    (void)state;
    (void)params;
    Window_Present(Framebuffer_Pixels(fb));

    WindowEvent event;
    while (Window_PollEvent(&event)) {
        if (event.type == WINDOW_EVENT_QUIT)
            outInput->quit = true;
        if (event.type != WINDOW_EVENT_KEY_DOWN)
            continue;
        if (event.key == WINDOW_KEY_ESCAPE)
            outInput->quit = true;
        if (event.key == WINDOW_KEY_W)
            outInput->toggleWireframe = true;
        if (event.key == WINDOW_KEY_N)
            outInput->nextPreset = true;
    }
    return true;
}

typedef struct {
    const char *track;     // NULL runs the idle animation
    const char *modelPath; // NULL draws the scene without a mesh
    bool followMpd;        // take the music from mpd instead of playing it
    const char *library;   // the directory mpd's paths are relative to
    const char *videoPath; // write an mp4 instead of opening a window
} Options;

static void print_usage(const char *program) {
    fprintf(stderr,
            "ERROR: usage %s [track.mp3] [--model file.obj]\n"
            "            %s --mpd --library DIR [--model file.obj]\n"
            "            %s track.mp3 --render out.mp4 [--model file.obj]\n"
            "  --mpd    follows mpd's playback (MPD_HOST, MPD_PORT; default "
            "127.0.0.1:6600)\n"
            "  --render writes a video instead of opening a window\n",
            program, program, program);
}

// mpd's own environment variables, so this behaves like every other mpd
// client on the machine.
static const char *mpd_host(void) {
    const char *host = getenv("MPD_HOST");
    return host != NULL && host[0] != '\0' ? host : "127.0.0.1";
}

static bool mpd_port(int *outPort) {
    *outPort = 6600;
    const char *text = getenv("MPD_PORT");
    if (text == NULL || text[0] == '\0')
        return true;

    char *end = NULL;
    long parsed = strtol(text, &end, 10);
    if (*end != '\0' || parsed <= 0 || parsed > 65535) {
        fprintf(stderr, "ERROR: MPD_PORT is not a port number: \"%s\"\n", text);
        return false;
    }
    *outPort = (int)parsed;
    return true;
}

// Reads the path that follows a flag and moves the index past it.
static bool take_path(int argc, char **argv, int *index, const char **outPath) {
    if (*index + 1 >= argc) {
        fprintf(stderr, "ERROR: %s needs a path\n", argv[*index]);
        return false;
    }
    *outPath = argv[++(*index)];
    return true;
}

// One positional argument, the track, plus flags. An unknown flag, a flag
// without its value or a second positional is refused rather than ignored:
// a typo that silently drops the music is worse than not starting.
static bool parse_options(int argc, char **argv, Options *outOptions) {
    for (int i = 1; i < argc; i++) {
        const char *argument = argv[i];
        if (strcmp(argument, "--model") == 0) {
            if (!take_path(argc, argv, &i, &outOptions->modelPath))
                return false;
        } else if (strcmp(argument, "--library") == 0) {
            if (!take_path(argc, argv, &i, &outOptions->library))
                return false;
        } else if (strcmp(argument, "--render") == 0) {
            if (!take_path(argc, argv, &i, &outOptions->videoPath))
                return false;
        } else if (strcmp(argument, "--mpd") == 0) {
            outOptions->followMpd = true;
        } else if (argument[0] == '-') {
            fprintf(stderr, "ERROR: unknown option %s\n", argument);
            return false;
        } else if (outOptions->track != NULL) {
            fprintf(stderr, "ERROR: more than one track given (%s)\n",
                    argument);
            return false;
        } else {
            outOptions->track = argument;
        }
    }
    return true;
}

// Flags that contradict each other are refused rather than quietly resolved,
// so a command line never means something other than what it says.
static bool options_are_consistent(const Options *options) {
    if (options->followMpd && options->library == NULL) {
        fprintf(stderr, "ERROR: --mpd needs --library DIR, the directory mpd "
                        "plays from\n");
        return false;
    }
    if (options->library != NULL && !options->followMpd) {
        fprintf(stderr, "ERROR: --library only means something with --mpd\n");
        return false;
    }
    if (options->videoPath != NULL && options->track == NULL) {
        fprintf(stderr, "ERROR: --render needs a track to render and to take "
                        "the audio from\n");
        return false;
    }
    if (options->videoPath != NULL && options->followMpd) {
        fprintf(stderr, "ERROR: --render cannot follow mpd: a render runs as "
                        "fast as it can, and mpd plays in real time\n");
        return false;
    }
    if (options->followMpd && options->track != NULL) {
        fprintf(stderr,
                "ERROR: --mpd follows mpd's own playback, so it takes no "
                "track (%s)\n",
                options->track);
        return false;
    }
    return true;
}

static bool load_model(const Options *options, Model *model) {
    if (options->modelPath == NULL)
        return true;
    if (!Model_ParseWavefrontObj(options->modelPath, model))
        return false;
    Model_FitToUnitBox(model);
    return true;
}

// A track that was named but cannot be decoded ends the program: quietly
// showing the idle animation instead would hide a mistyped filename. A
// missing audio *device* does not -- the demo still runs, it just has no
// music to measure. A render opens no device at all: ffmpeg takes the audio
// straight from the file, and nothing is played out loud.
static bool open_playback(const Options *options, Playback *playback) {
    FeatureTracker_Init(&playback->tracker);
    if (options->track == NULL)
        return true;
    if (!Decoder_LoadTrack(options->track, &playback->track))
        return false;
    if (options->videoPath == NULL)
        playback->hasAudio = Speaker_Open(playback->track.sampleRate);
    return true;
}

static FrameSource playback_source(Playback *playback) {
    FrameClock_Start(&playback->clock, Clock_Seconds());
    return (FrameSource){
        .name = "track", .Next = playback_next, .state = playback};
}

// A render needs no window, and asking for one would fail on a machine with
// no display -- which is exactly where a long render wants to run.
static bool open_output(const Options *options, Pipeline **outPipeline) {
    int effectCount = 0;
    const Plugin *const *effects = Effects_Default(&effectCount);
    *outPipeline =
        Pipeline_Create(FRAME_WIDTH, FRAME_HEIGHT, effects, effectCount);
    if (*outPipeline == NULL)
        return false;
    return options->videoPath != NULL ||
           Window_Open("cg-project", FRAME_WIDTH, FRAME_HEIGHT, WINDOW_SCALE);
}

static ScenePreset demoPreset;

static bool run_show(Pipeline *pipeline, FrameSource source, FrameSink sink,
                     const Model *model) {
    demoPreset = (ScenePreset){.name = "demo",
                               .category = "Geometric",
                               .look = {.root = build_scene(model),
                                        .camera = &CAMERA,
                                        .visual = DEMO_VISUAL}};
    ShowPresets presets = {.presets = &demoPreset, .count = 1};
    return Show_Run(pipeline, &presets, &source, &sink);
}

// Everything a render needs beyond the shared pieces: the frames come off
// the track at a fixed rate and go into ffmpeg.
static bool render_to_video(const Options *options, Pipeline *pipeline,
                            const AudioTrack *track, const Model *model) {
    Encoder *encoder =
        Encoder_Open(options->videoPath, options->track, SHOW_FPS);
    if (encoder == NULL)
        return false;

    RenderSource source;
    RenderSink sink;
    RenderSource_Init(&source, track);
    RenderSink_Init(&sink, encoder, track);

    bool shown = run_show(pipeline, Render_FramesFrom(&source),
                          Render_FramesTo(&sink), model);
    bool finished = Encoder_Close(encoder);
    fprintf(stderr, "\n");
    if (shown && finished)
        fprintf(stderr, "wrote %s\n", options->videoPath);
    return shown && finished;
}

int main(int argc, char **argv) {
    Options options = {0};
    if (!parse_options(argc, argv, &options) ||
        !options_are_consistent(&options)) {
        print_usage(argv[0]);
        return -1;
    }

    int port = 0;
    Model model = {0};
    Playback playback = {0};
    Follow *follow = NULL;
    Pipeline *pipeline = NULL;

    bool ok = mpd_port(&port) && load_model(&options, &model) &&
              open_playback(&options, &playback) &&
              open_output(&options, &pipeline);
    const Model *mesh = options.modelPath != NULL ? &model : NULL;

    if (ok && options.followMpd) {
        follow = Follow_Create(mpd_host(), port, options.library);
        ok = follow != NULL;
    }
    if (ok && options.videoPath != NULL)
        ok = render_to_video(&options, pipeline, &playback.track, mesh);
    else if (ok) {
        FrameSink window = {
            .name = "window", .Present = window_present, .state = NULL};
        FrameSource source = options.followMpd ? Follow_Source(follow)
                                               : playback_source(&playback);
        ok = run_show(pipeline, source, window, mesh);
    }

    Speaker_Close();
    Window_Close();
    Follow_Destroy(follow);
    Pipeline_Destroy(pipeline);
    AudioTrack_Destroy(&playback.track);
    Model_Destroy(&model);
    return ok ? 0 : -1;
}
