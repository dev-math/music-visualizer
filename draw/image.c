#include "draw/image.h"
#include <assert.h>
#include <math.h>
#include <stdlib.h>

struct Image {
    int width;
    int height;
    Color *pixels;
};

// Blend weights are 0..256 fixed point, as in the feedback warp: whole
// integers through the whole sampler, which is several times quicker than
// unpacking each channel into a float and back.
enum { WEIGHT_ONE = 256, WEIGHT_SHIFT = 8 };

Image *Image_Create(int width, int height) {
    if (width <= 0 || height <= 0)
        return NULL;
    // A cover is at most a few thousand pixels a side, so this only guards
    // against a decoder handing us something absurd.
    if (width > 1 << 15 || height > 1 << 15)
        return NULL;

    Image *image = calloc(1, sizeof *image);
    if (image == NULL)
        return NULL;

    image->pixels = calloc((size_t)width * (size_t)height, sizeof(Color));
    if (image->pixels == NULL) {
        free(image);
        return NULL;
    }
    image->width = width;
    image->height = height;
    return image;
}

Image *Image_FromPixels(const Color *pixels, int width, int height) {
    assert(pixels != NULL);

    Image *image = Image_Create(width, height);
    if (image == NULL)
        return NULL;

    for (int i = 0; i < width * height; i++)
        image->pixels[i] = pixels[i];
    return image;
}

void Image_Destroy(Image *image) {
    if (image == NULL)
        return;
    free(image->pixels);
    free(image);
}

int Image_Width(const Image *image) {
    assert(image != NULL);
    return image->width;
}

int Image_Height(const Image *image) {
    assert(image != NULL);
    return image->height;
}

const Color *Image_Pixels(const Image *image) {
    assert(image != NULL);
    return image->pixels;
}

Color *Image_PixelsMutable(Image *image) {
    assert(image != NULL);
    return image->pixels;
}

// Blends two channels. Rounded rather than truncated: cosf of half a turn
// lands a hair under a whole pixel, and truncating made a pure colour come
// out at 255/256 of itself.
static inline unsigned mix(unsigned a, unsigned b, int weight) {
    return (a * (unsigned)(WEIGHT_ONE - weight) + b * (unsigned)weight +
            WEIGHT_ONE / 2) >>
           WEIGHT_SHIFT;
}

// Each channel on its own, so a bright red can never bleed into green.
static inline Color mix_channels(Color a, Color b, int weight) {
    Color mixed = 0;
    for (int shift = 0; shift <= 16; shift += 8) {
        unsigned channel =
            mix((a >> shift) & 0xFFu, (b >> shift) & 0xFFu, weight);
        mixed |= (Color)channel << shift;
    }
    return mixed;
}

static inline Color pixel_at(const Image *image, int x, int y) {
    return image->pixels[y * image->width + x];
}

bool Image_Sample(const Image *image, float x, float y, Color *outColour) {
    assert(image != NULL && outColour != NULL);

    // Rejected before the floor below, so a huge or NaN coordinate never
    // reaches the cast: (int) of a float past INT_MAX is undefined.
    if (!(x >= -1.0f && x <= (float)image->width) ||
        !(y >= -1.0f && y <= (float)image->height))
        return false;

    float flooredX = floorf(x);
    float flooredY = floorf(y);
    int left = (int)flooredX;
    int top = (int)flooredY;
    int weightX = (int)((x - flooredX) * WEIGHT_ONE + 0.5f);
    int weightY = (int)((y - flooredY) * WEIGHT_ONE + 0.5f);

    // The far edge of the last pixel still belongs to it rather than to a
    // row that does not exist.
    int right = left + 1 < image->width ? left + 1 : left;
    int bottom = top + 1 < image->height ? top + 1 : top;
    if (left < 0 || top < 0 || left >= image->width || top >= image->height)
        return false;

    Color above = mix_channels(pixel_at(image, left, top),
                               pixel_at(image, right, top), weightX);
    Color below = mix_channels(pixel_at(image, left, bottom),
                               pixel_at(image, right, bottom), weightX);
    *outColour = mix_channels(above, below, weightY);
    return true;
}

// Colours are counted in groups of the top BUCKET_BITS of every channel.
// Three bits is eight levels a channel and 512 groups: coarse enough that
// the hundred shades of one sky count as one colour rather than filling the
// whole palette, fine enough to still tell a red from an orange.
enum {
    BUCKET_BITS = 3,
    BUCKET_LEVELS = 1 << BUCKET_BITS,
    BUCKET_COUNT = BUCKET_LEVELS * BUCKET_LEVELS * BUCKET_LEVELS,
};

// The sums are 64-bit because they are sums over every pixel: a 4000 x 4000
// cover of white adds up to four billion in a channel, which a 32-bit
// counter would wrap round without saying so.
typedef struct {
    unsigned long long pixels;
    unsigned long long channelSum[3];
} ColourGroup;

// Channel 0 is RED: Color is 0x00RRGGBB, so the top byte is the first
// channel and an index counted from bit 0 upward would be blue-first.
static inline unsigned channel_at(Color colour, int index) {
    return (colour >> (16 - index * 8)) & 0xFFu;
}

static int group_of(Color colour) {
    int group = 0;
    for (int index = 0; index < 3; index++)
        group = group * BUCKET_LEVELS +
                (int)(channel_at(colour, index) >> (8 - BUCKET_BITS));
    return group;
}

static void tally_colours(const Image *image, ColourGroup *groups) {
    int pixels = image->width * image->height;
    for (int at = 0; at < pixels; at++) {
        Color colour = image->pixels[at];
        ColourGroup *group = &groups[group_of(colour)];
        group->pixels++;
        for (int index = 0; index < 3; index++)
            group->channelSum[index] += channel_at(colour, index);
    }
}

// The fullest group not yet taken, or -1 when none is left. A tie goes to
// the lower group, so one picture always gives one palette in one order --
// a palette that shuffled between runs would make every frame a new look.
static int fullest_group(const ColourGroup *groups) {
    int fullest = -1;
    for (int at = 0; at < BUCKET_COUNT; at++) {
        if (groups[at].pixels == 0)
            continue;
        if (fullest < 0 || groups[at].pixels > groups[fullest].pixels)
            fullest = at;
    }
    return fullest;
}

// The group's own average colour, which is why an entry can be a colour the
// grid has no level for: the group says which colours belong together, the
// average says what they are.
static Color average_of(const ColourGroup *group) {
    assert(group->pixels > 0);

    Color colour = 0;
    for (int index = 0; index < 3; index++) {
        unsigned long long average = group->channelSum[index] / group->pixels;
        colour |= (Color)average << (16 - index * 8);
    }
    return colour;
}

ImagePalette Image_Palette(const Image *image) {
    assert(image != NULL);

    // 16 KB of counters on the stack, zeroed once per track rather than
    // allocated: a palette has no honest "could not" value to return, so
    // there is nothing useful to do with a failed allocation here.
    ColourGroup groups[BUCKET_COUNT] = {0};
    tally_colours(image, groups);

    ImagePalette palette = {0};
    for (int entry = 0; entry < IMAGE_PALETTE_SIZE; entry++) {
        int fullest = fullest_group(groups);
        if (fullest < 0)
            break; // fewer colours than entries; the count says which it is
        palette.colours[palette.count++] = average_of(&groups[fullest]);
        groups[fullest].pixels = 0;
    }
    return palette;
}
