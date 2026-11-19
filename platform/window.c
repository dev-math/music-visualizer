#include "platform/window.h"
#include <SDL3/SDL.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_pixels.h>
#include <SDL3/SDL_render.h>
#include <SDL3/SDL_video.h>
#include <assert.h>
#include <stdio.h>

static SDL_Window *window;
static SDL_Renderer *renderer;
static SDL_Texture *texture;
static int textureWidth;

bool Window_Open(const char *title, int width, int height, int scale) {
    assert(scale >= 1);
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        fprintf(stderr, "Couldn't initialize SDL: %s\n", SDL_GetError());
        return false;
    }

    if (!SDL_CreateWindowAndRenderer(title, width * scale, height * scale,
                                     SDL_WINDOW_RESIZABLE, &window,
                                     &renderer)) {
        fprintf(stderr, "Couldn't create window/renderer: %s\n",
                SDL_GetError());
        return false;
    }

    // XRGB8888 matches the 0x00RRGGBB pixels the caller hands us.
    texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_XRGB8888,
                                SDL_TEXTUREACCESS_STREAMING, width, height);

    if (texture == NULL) {
        fprintf(stderr, "ERROR: Couldn't create texture: %s\n", SDL_GetError());
        return false;
    }

    SDL_SetRenderLogicalPresentation(renderer, width, height,
                                     SDL_LOGICAL_PRESENTATION_LETTERBOX);

    textureWidth = width;
    return true;
}

void Window_Present(const uint32_t *pixels) {
    SDL_UpdateTexture(texture, NULL, pixels,
                      textureWidth * (int)sizeof *pixels);

    SDL_RenderClear(renderer);
    SDL_RenderTexture(renderer, texture, NULL, NULL);
    SDL_RenderPresent(renderer);
}

static WindowKey key_from_sdl(SDL_Keycode keycode) {
    switch (keycode) {
    case SDLK_ESCAPE:
        return WINDOW_KEY_ESCAPE;
    case SDLK_W:
        return WINDOW_KEY_W;
    case SDLK_N:
        return WINDOW_KEY_N;
    case SDLK_C:
        return WINDOW_KEY_C;
    default:
        return WINDOW_KEY_OTHER;
    }
}

bool Window_PollEvent(WindowEvent *outEvent) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_EVENT_QUIT) {
            *outEvent = (WindowEvent){WINDOW_EVENT_QUIT, WINDOW_KEY_OTHER};
            return true;
        }
        if (event.type == SDL_EVENT_KEY_DOWN) {
            *outEvent = (WindowEvent){WINDOW_EVENT_KEY_DOWN,
                                      key_from_sdl(event.key.key)};
            return true;
        }
    }
    return false;
}

void Window_Close(void) {
    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
}
