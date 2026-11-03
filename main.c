#include "draw.h"
#include "framebuffer.h"
#include "model.h"
#include "transform.h"
#include <SDL3/SDL.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_pixels.h>
#include <SDL3/SDL_render.h>
#include <SDL3/SDL_video.h>
#include <bits/time.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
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

// Camera looking down -z at a model that Model_FitToUnitBox has put inside
// [-1, 1]^3. CAMERA_DISTANCE is far enough that the whole box stays within
// the field of view while it spins, so nothing lands off screen.
static const float FIELD_OF_VIEW = 1.0f;
static const float CAMERA_DISTANCE = 6.0f;
static const float NEAR_PLANE = 0.1f;
static const float FAR_PLANE = 100.0f;

static const float SPIN_PER_SECOND = 0.6f;
static const float TILT = 0.35f;

// Stands in for the audio until the FFT lands: the scale that will later be
// driven by the bass is driven by a sine wave for now.
static const float PULSE_DEPTH = 0.12f;
static const float PULSE_PER_SECOND = 2.0f;

// Model -> world -> camera -> clip, as one matrix. Read right to left: the
// model is scaled, spun about y, tilted, pushed away from the camera and
// finally projected.
static Mat4 Scene_Transform(int width, int height, float seconds) {
    float pulse = 1.0f + PULSE_DEPTH * sinf(seconds * PULSE_PER_SECOND);

    Mat4 model =
        Mat4_Multiply(Mat4_RotationX(TILT),
                      Mat4_Multiply(Mat4_RotationY(seconds * SPIN_PER_SECOND),
                                    Mat4_Scale(pulse, pulse, pulse)));
    Mat4 view = Mat4_Translation(0, 0, -CAMERA_DISTANCE);
    Mat4 projection = Mat4_Perspective(FIELD_OF_VIEW, (float)width / height,
                                       NEAR_PLANE, FAR_PLANE);

    return Mat4_Multiply(projection, Mat4_Multiply(view, model));
}

// Clip space [-1, 1] to pixels, keeping z as the depth the z-buffer sorts on.
static Vertex Project_Vertex(Mat4 transform, Vector3f point, int width,
                             int height) {
    Vector3f clip = Mat4_TransformPoint(transform, point);
    Vertex vertex = {{(int)((clip.x + 1.0f) * (width - 1) / 2.0f),
                      (int)((1.0f - clip.y) * (height - 1) / 2.0f)},
                     clip.z};
    return vertex;
}

static bool Vertex_IsOnScreen(Vertex v, int width, int height) {
    return v.position.x >= 0 && v.position.y >= 0 && v.position.x < width &&
           v.position.y < height;
}

// A colour per triangle so the faces can be told apart. This is a flat
// palette, not lighting: shading comes with the illumination model later.
static const Color FACE_PALETTE[] = {0xFF4136, 0xFF851B, 0xFFDC00, 0x2ECC40,
                                     0x0074D9, 0xB10DC9, 0xF012BE, 0x01FF70};
enum { FACE_PALETTE_SIZE = sizeof FACE_PALETTE / sizeof FACE_PALETTE[0] };

static const Color WIREFRAME_COLOR = 0x00FF66;

// Triangles that fall outside the viewport are skipped: the rasteriser
// requires on-screen corners and there is no clipping stage yet.
static void Draw_Model(Framebuffer *fb, const Model *m, Mat4 transform,
                       bool wireframe) {
    for (int i = 0; i < m->facesSize; i++) {
        Vertex a = Project_Vertex(
            transform, m->vertices[m->faces[i].edges[0].positionIndex],
            fb->width, fb->height);
        Vertex b = Project_Vertex(
            transform, m->vertices[m->faces[i].edges[1].positionIndex],
            fb->width, fb->height);
        Vertex c = Project_Vertex(
            transform, m->vertices[m->faces[i].edges[2].positionIndex],
            fb->width, fb->height);

        if (!Vertex_IsOnScreen(a, fb->width, fb->height) ||
            !Vertex_IsOnScreen(b, fb->width, fb->height) ||
            !Vertex_IsOnScreen(c, fb->width, fb->height))
            continue;

        if (wireframe) {
            Draw_TrianglePerimeter(fb, a.position, b.position, c.position,
                                   WIREFRAME_COLOR);
        } else {
            Draw_FilledTriangleDepth(fb, a, b, c,
                                     FACE_PALETTE[i % FACE_PALETTE_SIZE]);
        }
    }
}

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

    State state = {fb};
    int sdl_init_error = Presenter_StartSDL(&state);
    if (sdl_init_error != 0) {
        Presenter_Cleanup();
        Framebuffer_Destroy(fb);
        Model_Destroy(&m);
        return sdl_init_error;
    }

    bool running = true;
    bool wireframe = false;
    timespec previous = GetCurrentTime();
    double lag = 0.0;
    float seconds = 0.0f;

    while (running) {
        timespec current = GetCurrentTime();
        double elapsed = (current.tv_sec - previous.tv_sec) +
                         (current.tv_nsec - previous.tv_nsec) / 1e9;
        lag += elapsed * 1000;
        previous = current;

        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT ||
                (event.type == SDL_EVENT_KEY_DOWN &&
                 event.key.key == SDLK_ESCAPE)) {
                running = false;
            }
            if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_W) {
                wireframe = !wireframe;
            }
        }

        while (lag >= MS_PER_UPDATE) {
            seconds += (float)(MS_PER_UPDATE / 1000.0);
            lag -= MS_PER_UPDATE;
        }

        Framebuffer_Clear(fb, BLACK);
        Draw_Model(fb, &m, Scene_Transform(fb->width, fb->height, seconds),
                   wireframe);
        Presenter_Render(state);
    }

    Presenter_Cleanup();
    Framebuffer_Destroy(fb);
    Model_Destroy(&m);
}
