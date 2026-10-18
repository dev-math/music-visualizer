#include "draw.h"
#include "framebuffer.h"
#include <SDL3/SDL.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_pixels.h>
#include <SDL3/SDL_render.h>
#include <SDL3/SDL_video.h>
#include <bits/time.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const int WIDTH = 1024;
static const int HEIGHT = 768;
static const int FPS = 30;
static const double MS_PER_UPDATE = 1000.0 / FPS;

typedef struct {
    Framebuffer *fb;
} State;

static SDL_Texture *texture;
static SDL_Renderer *renderer;
static SDL_Window *window;

int Presenter_StartSDL(State *s) {
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        fprintf(stderr, "Couldn't initialize SDL: %s\n", SDL_GetError());
        return -1;
    }

    if (!SDL_CreateWindowAndRenderer("cg-project", s->fb->width, s->fb->height,
                                     SDL_WINDOW_RESIZABLE, &window,
                                     &renderer)) {
        fprintf(stderr, "Couldn't create window/renderer: %s\n",
                SDL_GetError());
        return -1;
    }

    texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_XRGB8888,
                                SDL_TEXTUREACCESS_STREAMING, s->fb->width,
                                s->fb->height);

    if (texture == NULL) {
        fprintf(stderr, "ERROR: Couldn't create texture: %s\n", SDL_GetError());
        return -1;
    }

    SDL_SetRenderLogicalPresentation(renderer, s->fb->width, s->fb->height,
                                     SDL_LOGICAL_PRESENTATION_LETTERBOX);

    return 0;
}

typedef struct timespec timespec;

timespec GetCurrentTime() {
    timespec current;
    clock_gettime(CLOCK_MONOTONIC, &current);
    return current;
}

void Presenter_Render(State s) {
    SDL_UpdateTexture(texture, NULL, s.fb->pixels,
                      s.fb->width * sizeof(__typeof__(*s.fb->pixels)));

    SDL_RenderClear(renderer);
    SDL_RenderTexture(renderer, texture, NULL, NULL);
    SDL_RenderPresent(renderer);
}

void Presenter_Cleanup(void) {
    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
}

int main(void) {
    Framebuffer *fb = framebuffer_create(WIDTH, HEIGHT);
    if (fb == NULL) {
        return -1;
    }

    State state = {fb};
    int sdl_init_error = Presenter_StartSDL(&state);
    if (sdl_init_error != 0) {
        return sdl_init_error;
    }

    bool running = false;

    Point p0 = {0, 0, 0};
    Point p1 = {1023, 766, 0};
    Color green = 0x0000FF00;
    draw_line(fb, p0, p1, green);

    timespec previous = GetCurrentTime();
    double lag = 0.0;

    // VISUALIZER_FRAMES=N quits after N frames, so tests can run the app
    // headless (see tests/app_smoke_test.c); unset or 0 runs until closed.
    const char *frames_env = getenv("VISUALIZER_FRAMES");
    long max_frames = frames_env != NULL ? strtol(frames_env, NULL, 10) : 0;
    long frame = 0;

    while (!running) {
        timespec current = GetCurrentTime();
        double elapsed = (current.tv_sec - previous.tv_sec) +
                         (current.tv_nsec - previous.tv_nsec) / 1e9;
        lag += elapsed;
        previous = current;

        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT) {
                running = true;
            }
        }

        while (lag >= MS_PER_UPDATE) {
            /* update(); */
            lag -= MS_PER_UPDATE;
        }

        Presenter_Render(state);

        frame++;
        if (max_frames > 0 && frame >= max_frames) {
            running = true;
        }
    }

    Presenter_Cleanup();
    framebuffer_destroy(fb);
}
