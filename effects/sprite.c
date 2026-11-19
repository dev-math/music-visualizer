#include "effects/sprite.h"
#include <assert.h>
#include <stddef.h>

SpritePlacement Sprite_PlacementFor(int coverWidth, int coverHeight,
                                    int frameWidth, int frameHeight) {
    assert(coverWidth > 0 && coverHeight > 0);
    assert(frameWidth > 0 && frameHeight > 0);

    // Fill, not fit: the larger of the two scales is the one that leaves no
    // gap, and whichever axis then overhangs is cropped by the frame. The
    // other way round would letterbox a square cover into a wide frame, and
    // bars are worse than losing the edges of a picture nobody is reading
    // closely.
    float across = (float)frameWidth / (float)coverWidth;
    float down = (float)frameHeight / (float)coverHeight;
    float scale = across > down ? across : down;

    return (SpritePlacement){
        .centreX = ((float)frameWidth - 1.0f) / 2.0f,
        .centreY = ((float)frameHeight - 1.0f) / 2.0f,
        .halfWidth = (float)coverWidth * scale / 2.0f,
        .halfHeight = (float)coverHeight * scale / 2.0f,
        .weight = (int)(SPRITE_OPACITY * FRAMEBUFFER_OPAQUE + 0.5f),
    };
}

static int lowest_of(float value, int limit) {
    if (value < 0.0f)
        return 0;
    return value > (float)limit ? limit : (int)value;
}

void Sprite_Apply(Framebuffer *fb, const Image *cover,
                  SpritePlacement placement) {
    assert(fb != NULL);

    if (cover == NULL || placement.weight <= 0 || placement.halfWidth <= 0.0f ||
        placement.halfHeight <= 0.0f)
        return;

    int coverWidth = Image_Width(cover);
    int coverHeight = Image_Height(cover);
    if (coverWidth <= 0 || coverHeight <= 0)
        return;

    // Square on, so the box the picture reaches is just its own extent,
    // clipped to the frame. Filling means that is usually the whole frame.
    int left = lowest_of(placement.centreX - placement.halfWidth,
                         Framebuffer_Width(fb) - 1);
    int right = lowest_of(placement.centreX + placement.halfWidth,
                          Framebuffer_Width(fb) - 1);
    int top = lowest_of(placement.centreY - placement.halfHeight,
                        Framebuffer_Height(fb) - 1);
    int bottom = lowest_of(placement.centreY + placement.halfHeight,
                           Framebuffer_Height(fb) - 1);

    // Asking "which part of the cover lands here" fills every pixel exactly
    // once, where drawing the cover forwards would leave gaps between its
    // pixels wherever it was enlarged -- and enlarged it always is, since it
    // fills the frame.
    for (int y = top; y <= bottom; y++) {
        float alongY = (float)y - placement.centreY;
        float downCover = (alongY / placement.halfHeight + 1.0f) / 2.0f *
                          (float)(coverHeight - 1);

        for (int x = left; x <= right; x++) {
            float alongX = (float)x - placement.centreX;
            float acrossCover = (alongX / placement.halfWidth + 1.0f) / 2.0f *
                                (float)(coverWidth - 1);

            Color colour = 0;
            if (!Image_Sample(cover, acrossCover, downCover, &colour))
                continue;
            Framebuffer_BlendPixel(fb, (Pixel){x, y}, colour, placement.weight);
        }
    }
}

static void sprite_render(void *state, Framebuffer *fb,
                          const FrameContext *frame) {
    (void)state;
    assert(fb != NULL && frame != NULL);

    const Image *cover = frame->params.cover;
    if (cover == NULL)
        return;

    Sprite_Apply(fb, cover,
                 Sprite_PlacementFor(Image_Width(cover), Image_Height(cover),
                                     Framebuffer_Width(fb),
                                     Framebuffer_Height(fb)));
}

const Plugin *Sprite_Plugin(void) {
    // Nothing to keep between frames: where the cover goes is worked out
    // from the frame's own time, so there is no state to create or free.
    static const Plugin plugin = {.name = "sprite", .Render = sprite_render};
    return &plugin;
}
