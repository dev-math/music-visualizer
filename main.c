#include "draw.h"
#include "framebuffer.h"
#include <SDL3/SDL.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_pixels.h>
#include <SDL3/SDL_render.h>
#include <SDL3/SDL_video.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static const int WIDTH = 1024;
static const int HEIGHT = 768;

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

    bool quit = false;
    /* double current_time =  */

    Point p0 = {0, 0, 0};
    Point p1 = {1023, 766, 0};
    Color green = 0x0000FF00;
    draw_line(fb, p0, p1, green);

    while (!quit) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT) {
                quit = true;
            }
        }

        /* update(); */

        Presenter_Render(state);
    }

    Presenter_Cleanup();
    framebuffer_destroy(fb);
}
