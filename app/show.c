#include "app/show.h"
#include <assert.h>
#include <stddef.h>

static const double MS_PER_FRAME = 1000.0 / SHOW_FPS;

// A frame boundary measured through a float clock does not land exactly:
// one frame of wall time can arrive as a hair under MS_PER_FRAME, and
// without this a loop running at exactly 30 fps would advance scene time
// every other frame and play at half speed. A microsecond is 0.003% of a
// frame, far below anything visible.
static const double FRAME_EPSILON_MS = 0.001;

void FrameClock_Start(FrameClock *clock, double now) {
    assert(clock != NULL);
    *clock = (FrameClock){.previous = now};
}

// Time that has not added up to a whole frame yet is kept in lag, so it is
// not lost: thirty 20 ms frames still make one second of scene time.
float FrameClock_Advance(FrameClock *clock, double now) {
    assert(clock != NULL);

    clock->lag += (now - clock->previous) * 1000.0;
    clock->previous = now;
    while (clock->lag + FRAME_EPSILON_MS >= MS_PER_FRAME) {
        clock->seconds += (float)(MS_PER_FRAME / 1000.0);
        clock->lag -= MS_PER_FRAME;
    }
    return clock->seconds;
}

bool Show_Run(Pipeline *pipeline, const ShowScene *scene,
              const FrameSource *source, const FrameSink *sink) {
    assert(pipeline != NULL && scene != NULL);
    assert(scene->root != NULL && scene->camera != NULL);
    assert(source != NULL && source->Next != NULL);
    assert(sink != NULL && sink->Present != NULL);

    bool wireframe = false;

    while (true) {
        // Declared inside the loop, so a source that pointed at a window of
        // samples last frame cannot leave that pointer behind for the next
        // frame to draw from.
        FrameParams params = {0};
        if (!source->Next(source->state, &params))
            return true;

        // The source says what the music is doing; what the scene wants done
        // with it, and what the viewer has asked for on top of that, is the
        // loop's own business.
        params.visual = scene->visual;
        params.wireframe = wireframe;
        const Framebuffer *frame =
            Pipeline_RenderFrame(pipeline, scene->root, scene->camera, &params);

        ShowInput input = {0};
        if (!sink->Present(sink->state, frame, &params, &input))
            return false;
        if (input.quit)
            return true;
        if (input.toggleWireframe)
            wireframe = !wireframe;
    }
}
