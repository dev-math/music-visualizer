#include "app/follow.h"
#include "app/render.h"
#include "app/show.h"
#include "core/features.h"
#include "core/pipeline.h"
#include "core/scene.h"
#include "draw/framebuffer.h"
#include "draw/image.h"
#include "effects/registry.h"
#include "mesh/model.h"
#include "platform/clock.h"
#include "platform/decoder.h"
#include "platform/encoder.h"
#include "platform/mpd.h"
#include "platform/speaker.h"
#include "platform/window.h"
#include "scenes/registry.h"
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

// How long one preset stays before the show moves on, after which the change
// waits for the next beat. Milkdrop's own defaults: sixteen seconds plus up
// to ten more, drawn per preset, so the changes do not fall into a rhythm
// the viewer starts to expect.
static const float PRESET_HOLD_SECONDS = 16.0f;
static const float PRESET_HOLD_JITTER_SECONDS = 10.0f;

// And the loudness that cuts to the next preset without waiting, out of the
// three bands' possible 3.0. Steady music adds up to about 1.5, so this is
// a genuine hit rather than a loud passage. Milkdrop leaves hard cuts off by
// default; the whole point here is for the show to answer the music, so they
// are on.
static const float PRESET_HARD_CUT = 2.2f;

// Everything the frame loop reads to answer "what is the music doing now":
// the track (empty when none was given), the beat history the features are
// measured against, and how much wall time is still waiting to become frames.
typedef struct {
    AudioTrack track;
    Image *cover; // the track's cover art, or NULL when it has none
    // Its colours, taken once when the cover is loaded: a picture's colours
    // cannot change until the picture does, and reading them is a pass over
    // every pixel of it. An empty palette is what no cover looks like.
    ImagePalette palette;
    FeatureTracker tracker;
    bool hasAudio;
    FrameClock clock;
} Playback;

// The cover art of a track, as an image of our own, or NULL when the file
// carries none -- which is most files, and not a failure. The decoder works
// in raw pixels because platform/ must not know about draw/, so the wrapping
// happens here. app/follow.c does the same for the track mpd is playing;
// four lines in two places beats a module for one of them.
static Image *load_cover(const char *filepath) {
    uint32_t *pixels = NULL;
    int width = 0, height = 0;
    if (!Decoder_LoadCover(filepath, &pixels, &width, &height))
        return NULL;

    Image *cover = Image_FromPixels(pixels, width, height);
    free(pixels);
    return cover;
}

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

    params->audio = FeatureTracker_Advance(
        &playback->tracker, playback->track.samples,
        playback->track.sampleCount, played, playback->track.sampleRate);
    FrameParams_SetMusic(params, &playback->tracker);
    params->cover = playback->cover;
    FrameParams_SetPalette(params, &playback->palette);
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
        if (event.key == WINDOW_KEY_C)
            outInput->toggleCover = true;
    }
    return true;
}

typedef struct {
    const char *track;     // NULL runs the idle animation
    const char *modelPath; // NULL draws the scene without a mesh
    bool followMpd;        // take the music from mpd instead of playing it
    const char *fifo;      // the pipe mpd writes the sound it plays into
    const char *videoPath; // write an mp4 instead of opening a window
    unsigned seed;         // fixes which presets come up, and in what order
    bool seedGiven;
} Options;

static void print_usage(const char *program) {
    fprintf(stderr,
            "ERROR: usage %s [track.mp3] [--model file.obj]\n"
            "            %s --mpd [--fifo PIPE] [--model file.obj]\n"
            "            %s track.mp3 --render out.mp4 [--model file.obj]\n"
            "  --mpd    follows mpd's playback (MPD_HOST, MPD_PORT; default "
            "127.0.0.1:6600)\n"
            "  --fifo   the pipe mpd's fifo output writes to (default "
            "$XDG_RUNTIME_DIR/mpd-fifo/mpd.fifo)\n"
            "  --render writes a video instead of opening a window\n"
            "  --seed N fixes the order the presets come up in\n",
            program, program, program);
}

// mpd's own environment variables, so this behaves like every other mpd
// client on the machine.
static const char *mpd_host(void) {
    const char *host = getenv("MPD_HOST");
    return host != NULL && host[0] != '\0' ? host : "127.0.0.1";
}

// Where mpd's fifo output writes, unless the command line says otherwise.
// There is no standard place for it -- the path is whatever mpd.conf says --
// so the default is the one the README tells you to configure, under the
// runtime directory the socket already lives in.
static const char *mpd_fifo(const Options *options) {
    static char path[256];
    if (options->fifo != NULL)
        return options->fifo;

    const char *runtime = getenv("XDG_RUNTIME_DIR");
    if (runtime == NULL || runtime[0] == '\0')
        runtime = "/tmp";
    snprintf(path, sizeof path, "%s/mpd-fifo/mpd.fifo", runtime);
    return path;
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
        } else if (strcmp(argument, "--fifo") == 0) {
            if (!take_path(argc, argv, &i, &outOptions->fifo))
                return false;
        } else if (strcmp(argument, "--render") == 0) {
            if (!take_path(argc, argv, &i, &outOptions->videoPath))
                return false;
        } else if (strcmp(argument, "--seed") == 0) {
            const char *text = NULL;
            if (!take_path(argc, argv, &i, &text))
                return false;
            char *end = NULL;
            long parsed = strtol(text, &end, 10);
            if (*end != '\0' || parsed < 0) {
                fprintf(stderr, "ERROR: --seed is not a number: \"%s\"\n",
                        text);
                return false;
            }
            outOptions->seed = (unsigned)parsed;
            outOptions->seedGiven = true;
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
    if (options->fifo != NULL && !options->followMpd) {
        fprintf(stderr, "ERROR: --fifo only means something with --mpd\n");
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
    playback->cover = load_cover(options->track);
    if (playback->cover != NULL)
        playback->palette = Image_Palette(playback->cover);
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
    *outPipeline = Pipeline_Create(FRAME_WIDTH, FRAME_HEIGHT, effects,
                                   effectCount, Effects_Overlay());
    if (*outPipeline == NULL)
        return false;
    return options->videoPath != NULL ||
           Window_Open("cg-project", FRAME_WIDTH, FRAME_HEIGHT, WINDOW_SCALE);
}

// Which presets the show picks from: the mesh one on its own when a model
// was asked for, so --model shows that file rather than leaving it to
// chance, and otherwise everything scenes/ has to offer.
static ShowPresets choose_presets(const Options *options, const Model *model) {
    int count = 1;
    const ScenePreset *presets =
        model != NULL ? Scenes_Mesh(model) : Scenes_All(&count);
    unsigned seed = options->seedGiven ? options->seed
                                       : (unsigned)(Clock_Seconds() * 1000.0);

    return (ShowPresets){.presets = presets,
                         .count = count,
                         .holdSeconds = PRESET_HOLD_SECONDS,
                         .holdJitterSeconds = PRESET_HOLD_JITTER_SECONDS,
                         .hardCutThreshold = PRESET_HARD_CUT,
                         .seed = seed};
}

static bool run_show(Pipeline *pipeline, const Options *options,
                     FrameSource source, FrameSink sink, const Model *model) {
    ShowPresets presets = choose_presets(options, model);
    return Show_Run(pipeline, &presets, &source, &sink);
}

// Everything a render needs beyond the shared pieces: the frames come off
// the track at a fixed rate and go into ffmpeg.
static bool render_to_video(const Options *options, Pipeline *pipeline,
                            const Playback *playback, const Model *model) {
    const AudioTrack *track = &playback->track;
    Encoder *encoder =
        Encoder_Open(options->videoPath, options->track, SHOW_FPS);
    if (encoder == NULL)
        return false;

    RenderSource source;
    RenderSink sink;
    RenderSource_Init(&source, track, playback->cover, &playback->palette);
    RenderSink_Init(&sink, encoder, track);

    bool shown = run_show(pipeline, options, Render_FramesFrom(&source),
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
        follow = Follow_Create(mpd_host(), port, mpd_fifo(&options));
        ok = follow != NULL;
    }
    if (ok && options.videoPath != NULL)
        ok = render_to_video(&options, pipeline, &playback, mesh);
    else if (ok) {
        FrameSink window = {
            .name = "window", .Present = window_present, .state = NULL};
        FrameSource source = options.followMpd ? Follow_Source(follow)
                                               : playback_source(&playback);
        ok = run_show(pipeline, &options, source, window, mesh);
    }

    Speaker_Close();
    Window_Close();
    Follow_Destroy(follow);
    Pipeline_Destroy(pipeline);
    Image_Destroy(playback.cover);
    AudioTrack_Destroy(&playback.track);
    Model_Destroy(&model);
    return ok ? 0 : -1;
}
