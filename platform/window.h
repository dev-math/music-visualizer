#ifndef PLATFORM_WINDOW_H
#define PLATFORM_WINDOW_H

#include <stdbool.h>
#include <stdint.h>

// The desktop window and its input, the only place (with main.c) that talks
// to SDL. It knows nothing about the framebuffer, the scene or the
// rasteriser: a frame reaches the screen as a raw span of width * height
// pixels packed 0x00RRGGBB, row-major, top row first.

typedef enum {
    WINDOW_KEY_OTHER,
    WINDOW_KEY_ESCAPE,
    WINDOW_KEY_W,
    WINDOW_KEY_N,
    WINDOW_KEY_C,
} WindowKey;

typedef enum {
    WINDOW_EVENT_QUIT,
    WINDOW_EVENT_KEY_DOWN,
} WindowEventType;

typedef struct {
    WindowEventType type;
    WindowKey key; // only meaningful for WINDOW_EVENT_KEY_DOWN
} WindowEvent;

// Opens a resizable window showing frames of width x height pixels, with the
// window itself `scale` times that size: the effects cost enough per pixel
// that the frame is rendered smaller than the window and stretched to fit.
// SDL does that stretch, and keeps the aspect ratio when the window is
// resized (letterboxed). Prints the reason and returns false if SDL, the
// window or the texture can't be created; Window_Close is safe to call
// either way.
bool Window_Open(const char *title, int width, int height, int scale);

// Copies one frame to the screen: width * height pixels in the layout
// described above, as passed to Window_Open.
void Window_Present(const uint32_t *pixels);

// Takes the next pending event, or returns false when the queue is empty.
// Events the app can't act on (mouse, resize, other keys) never surface.
bool Window_PollEvent(WindowEvent *outEvent);

void Window_Close(void);

#endif
