#include "core/pipeline.h"
#include "draw/framebuffer.h"
#include "mesh/model.h"
#include "platform/clock.h"
#include "platform/window.h"
#include <stdbool.h>
#include <stdio.h>

static const int WIDTH = 1024;
static const int HEIGHT = 768;
static const int FPS = 30;
static const double MS_PER_UPDATE = 1000.0 / FPS;

int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "ERROR: usage %s obj/model.obj\n", argv[0]);
        return -1;
    }

    Model m;
    if (!Model_ParseWavefrontObj(argv[1], &m)) {
        return -1;
    }
    Model_FitToUnitBox(&m);

    Framebuffer *fb = Framebuffer_Create(WIDTH, HEIGHT);
    if (fb == NULL) {
        Model_Destroy(&m);
        return -1;
    }

    if (!Window_Open("cg-project", Framebuffer_Width(fb),
                     Framebuffer_Height(fb))) {
        Window_Close();
        Framebuffer_Destroy(fb);
        Model_Destroy(&m);
        return -1;
    }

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

        Pipeline_RenderFrame(fb, &m, seconds, wireframe);
        Window_Present(Framebuffer_Pixels(fb));
    }

    Window_Close();
    Framebuffer_Destroy(fb);
    Model_Destroy(&m);
}
