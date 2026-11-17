#include "core/features.h"
#include "core/pipeline.h"
#include "draw/framebuffer.h"
#include "mesh/model.h"
#include "platform/clock.h"
#include "platform/decoder.h"
#include "platform/speaker.h"
#include "platform/window.h"
#include <stdbool.h>
#include <stdio.h>

static const int WIDTH = 1024;
static const int HEIGHT = 768;
static const int FPS = 30;
static const double MS_PER_UPDATE = 1000.0 / FPS;

// Everything the frame loop reads: the mesh, the music (empty when none was
// given) and the beat history the features are measured against.
typedef struct {
    Model model;
    AudioTrack track;
    FeatureTracker tracker;
    bool hasAudio;
} Scene;

// The window of samples under the playback cursor, or the sine stand-in when
// there is no track: either way the pipeline gets the same kind of numbers.
static AudioFeatures listen(Scene *scene, float seconds) {
    if (!scene->hasAudio)
        return Features_Idle(seconds);

    Speaker_Feed(&scene->track);
    int played = Speaker_PlayedSamples();
    if (played + FEATURES_WINDOW > scene->track.sampleCount)
        return Features_Idle(seconds);

    return FeatureTracker_Update(&scene->tracker, scene->track.samples + played,
                                 FEATURES_WINDOW, scene->track.sampleRate);
}

static void scene_destroy(Scene *scene) {
    AudioTrack_Destroy(&scene->track);
    Model_Destroy(&scene->model);
}

static void run(Scene *scene, Framebuffer *fb) {
    bool running = true;
    bool wireframe = false;
    double previous = Clock_Seconds();
    double lag = 0.0;
    float seconds = 0.0f;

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
                wireframe = !wireframe;
            }
        }

        while (lag >= MS_PER_UPDATE) {
            seconds += (float)(MS_PER_UPDATE / 1000.0);
            lag -= MS_PER_UPDATE;
        }

        AudioFeatures features = listen(scene, seconds);
        Pipeline_RenderFrame(fb, &scene->model, seconds, wireframe, &features);
        Window_Present(Framebuffer_Pixels(fb));
    }
}

int main(int argc, char **argv) {
    if (argc < 2 || argc > 3) {
        fprintf(stderr, "ERROR: usage %s model.obj [track.mp3]\n", argv[0]);
        return -1;
    }

    Scene scene = {0};
    FeatureTracker_Init(&scene.tracker);
    if (!Model_ParseWavefrontObj(argv[1], &scene.model))
        return -1;
    Model_FitToUnitBox(&scene.model);

    // Without music the visuals still run, on Features_Idle: a demo should
    // not die because an audio device is missing.
    scene.hasAudio = argc == 3 && Decoder_LoadTrack(argv[2], &scene.track) &&
                     Speaker_Open(scene.track.sampleRate);

    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    if (fb == NULL) {
        scene_destroy(&scene);
        return -1;
    }

    if (!Window_Open("cg-project", Framebuffer_Width(fb),
                     Framebuffer_Height(fb))) {
        Window_Close();
        Framebuffer_Destroy(fb);
        scene_destroy(&scene);
        return -1;
    }

    run(&scene, fb);

    Speaker_Close();
    Window_Close();
    Framebuffer_Destroy(fb);
    scene_destroy(&scene);
}
