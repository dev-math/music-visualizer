#include "draw/image.h"
#include "tests/check.h"
#include <stddef.h>

enum { WIDTH = 4, HEIGHT = 3 };

static const Color BLACK_PIXEL = 0x000000;
static const Color WHITE = 0xFFFFFF;
static const Color RED = 0xFF0000;
static const Color GREEN = 0x00FF00;
static const Color BLUE = 0x0000FF;
static const Color DARK_GREY = 0x404040;

static void paint(Image *image, int x, int y, Color colour) {
    Image_PixelsMutable(image)[y * Image_Width(image) + x] = colour;
}

static unsigned channel(Color colour, int shift) {
    return (colour >> shift) & 0xFFu;
}

static int should_create_a_black_image_of_the_asked_size(void) {
    Image *image = Image_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(image != NULL);

    CHECK(Image_Width(image) == WIDTH);
    CHECK(Image_Height(image) == HEIGHT);
    for (int i = 0; i < WIDTH * HEIGHT; i++)
        CHECK_AND_FAIL(Image_Pixels(image)[i] == BLACK_PIXEL);

    Image_Destroy(image);
    return CHECK_RESULT();
}

typedef struct {
    const char *name;
    int width, height;
} BadSizeCase;

static int should_refuse_an_impossible_size(const BadSizeCase *tc) {
    Image *image = Image_Create(tc->width, tc->height);
    CHECK(image == NULL);
    Image_Destroy(image);
    return CHECK_RESULT();
}

// Destroying nothing is allowed, so a failed decode can clean up without
// first working out how far it got.
// The pixels are copied, not adopted: the decoder that produced them frees
// its own allocation, and an image that sometimes owns its memory and
// sometimes does not cannot be freed correctly.
static int should_copy_the_pixels_it_is_given(void) {
    Color source[WIDTH * HEIGHT];
    for (int i = 0; i < WIDTH * HEIGHT; i++)
        source[i] = (Color)(i * 0x010101u);

    Image *image = Image_FromPixels(source, WIDTH, HEIGHT);
    CHECK_AND_FAIL(image != NULL);
    CHECK(Image_Width(image) == WIDTH);
    CHECK(Image_Height(image) == HEIGHT);
    CHECK(Image_Pixels(image) != source);
    for (int i = 0; i < WIDTH * HEIGHT; i++)
        CHECK_AND_FAIL(Image_Pixels(image)[i] == source[i]);

    // Changing the source afterwards must not reach into the image.
    source[0] = WHITE;
    CHECK(Image_Pixels(image)[0] != WHITE);

    Image_Destroy(image);
    return CHECK_RESULT();
}

static int should_destroy_nothing_quietly(void) {
    Image_Destroy(NULL);
    return CHECK_RESULT();
}

// Right on a pixel's middle, the sample is that pixel and nothing else: a
// sampler that was off by half a pixel would blend in a neighbour here.
static int should_sample_a_pixel_centre_exactly(void) {
    Image *image = Image_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(image != NULL);
    paint(image, 1, 1, RED);
    paint(image, 2, 1, BLUE);

    Color colour = BLACK_PIXEL;
    CHECK_AND_FAIL(Image_Sample(image, 1.0f, 1.0f, &colour));
    CHECK(colour == RED);
    CHECK_AND_FAIL(Image_Sample(image, 2.0f, 1.0f, &colour));
    CHECK(colour == BLUE);

    Image_Destroy(image);
    return CHECK_RESULT();
}

// Halfway between two pixels is their average. Checked channel by channel,
// because a sampler that blended the packed integers rather than each
// channel would bleed red into green and still look plausible.
static int should_blend_between_two_pixels(void) {
    Image *image = Image_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(image != NULL);
    paint(image, 1, 0, RED);
    paint(image, 2, 0, BLUE);

    Color colour = BLACK_PIXEL;
    CHECK_AND_FAIL(Image_Sample(image, 1.5f, 0.0f, &colour));

    CHECK(channel(colour, 16) == 0x80u); // half the red
    CHECK(channel(colour, 8) == 0x00u);  // and no green from either side
    CHECK(channel(colour, 0) == 0x80u);  // half the blue
    Image_Destroy(image);
    return CHECK_RESULT();
}

// A flat colour has to come back exactly, at any position inside it. This is
// the rounding case from the gotchas: truncating the blend weights made a
// pure white sample come back as 254 or 255 rather than 255.
static int should_keep_a_flat_colour_exact(void) {
    Image *image = Image_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(image != NULL);
    for (int y = 0; y < HEIGHT; y++)
        for (int x = 0; x < WIDTH; x++)
            paint(image, x, y, WHITE);

    for (int step = 0; step <= 10; step++) {
        float along = 1.0f + (float)step / 10.0f;
        Color colour = BLACK_PIXEL;
        CHECK_AND_FAIL(Image_Sample(image, along, along, &colour));
        CHECK_AND_FAIL(colour == WHITE);
    }

    Image_Destroy(image);
    return CHECK_RESULT();
}

typedef struct {
    const char *name;
    float x, y;
} OutsideCase;

// Outside is "nothing here", not black: the caller leaves the pixel alone.
// A sampler returning black instead would give a sprite a dark halo
// everywhere its edges fall between pixels.
static int should_report_nothing_outside_the_image(const OutsideCase *tc) {
    Image *image = Image_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(image != NULL);
    for (int i = 0; i < WIDTH * HEIGHT; i++)
        Image_PixelsMutable(image)[i] = WHITE;

    Color colour = RED;
    CHECK(!Image_Sample(image, tc->x, tc->y, &colour));
    CHECK(colour == RED); // untouched, so the caller can tell

    Image_Destroy(image);
    return CHECK_RESULT();
}

// A strip is the clearest way to say "this many pixels of that colour": the
// palette does not care where a colour is, only how much of the picture it
// is, so the shape of the picture is noise in these tests.
static Image *strip_of(const Color *colours, int count) {
    return Image_FromPixels(colours, count, 1);
}

// One colour is one entry, not four: the count is what the picture has, so a
// caller can tell a flat cover from a colourful one. The entry is the colour
// itself, which also pins the averaging -- an entry reported as its bucket
// would come back 0xE0E0E0 here.
static int should_take_one_entry_from_a_flat_picture(void) {
    static const Color flat[] = {WHITE, WHITE, WHITE, WHITE, WHITE, WHITE};
    Image *image = strip_of(flat, 6);
    CHECK_AND_FAIL(image != NULL);

    ImagePalette palette = Image_Palette(image);
    CHECK(palette.count == 1);
    CHECK(palette.colours[0] == WHITE);

    Image_Destroy(image);
    return CHECK_RESULT();
}

// Most of the picture first, and only as many entries as there is room for:
// the five counts here are all different, so the order is not a tie and the
// single dark pixel is the one that has to be left out. A palette that
// reported the colours in the order it met them, or the rarest first, would
// come back in a different order every one of these slots.
static int should_order_by_how_much_of_the_picture_is_that_colour(void) {
    static const Color mixed[] = {
        RED,       RED,   RED,   RED,  RED, // five
        BLUE,      BLUE,  BLUE,  BLUE,      // four
        GREEN,     GREEN, GREEN,            // three
        WHITE,     WHITE,                   // two
        DARK_GREY,                          // one, and so left out
    };
    Image *image = strip_of(mixed, 15);
    CHECK_AND_FAIL(image != NULL);

    ImagePalette palette = Image_Palette(image);
    CHECK_AND_FAIL(palette.count == IMAGE_PALETTE_SIZE);
    CHECK(palette.colours[0] == RED);
    CHECK(palette.colours[1] == BLUE);
    CHECK(palette.colours[2] == GREEN);
    CHECK(palette.colours[3] == WHITE);

    Image_Destroy(image);
    return CHECK_RESULT();
}

// Two reds a hair apart are one colour, or a photograph of anything would
// spend all four entries on one gradient. Grouped, they come back as their
// average rather than as the group they fell in: (5 * 255 + 249) / 6 is 254,
// where the group itself starts at 224.
static int should_group_near_identical_colours(void) {
    static const Color shades[] = {
        RED, RED, RED, RED, RED, 0xF90000, BLUE, BLUE,
    };
    Image *image = strip_of(shades, 8);
    CHECK_AND_FAIL(image != NULL);

    ImagePalette palette = Image_Palette(image);
    CHECK_AND_FAIL(palette.count == 2);
    CHECK(channel(palette.colours[0], 16) == 254u);
    CHECK(channel(palette.colours[0], 8) == 0u);
    CHECK(channel(palette.colours[0], 0) == 0u);
    CHECK(palette.colours[1] == BLUE);

    Image_Destroy(image);
    return CHECK_RESULT();
}

static int should_abort_without_an_image(void) {
    Color colour = BLACK_PIXEL;
    CHECK_ABORTS(Image_Sample(NULL, 0.0f, 0.0f, &colour));
    CHECK_ABORTS(Image_Width(NULL));
    CHECK_ABORTS(Image_Palette(NULL));

    Image *image = Image_Create(WIDTH, HEIGHT);
    CHECK_AND_FAIL(image != NULL);
    CHECK_ABORTS(Image_Sample(image, 0.0f, 0.0f, NULL));
    Image_Destroy(image);
    return CHECK_RESULT();
}

int main(void) {
    CHECK_RUN(should_create_a_black_image_of_the_asked_size);

    static const BadSizeCase bad_sizes[] = {
        {"no width", 0, HEIGHT},
        {"no height", WIDTH, 0},
        {"negative width", -4, HEIGHT},
        {"negative height", WIDTH, -3},
        {"absurdly wide", 1 << 20, HEIGHT},
    };
    CHECK_EACH_CASE(bad_sizes, should_refuse_an_impossible_size);

    CHECK_RUN(should_copy_the_pixels_it_is_given);
    CHECK_RUN(should_destroy_nothing_quietly);
    CHECK_RUN(should_sample_a_pixel_centre_exactly);
    CHECK_RUN(should_blend_between_two_pixels);
    CHECK_RUN(should_keep_a_flat_colour_exact);

    static const OutsideCase outside[] = {
        {"left of the first column", -2.0f, 1.0f},
        {"above the first row", 1.0f, -2.0f},
        {"right of the last column", WIDTH + 1.0f, 1.0f},
        {"below the last row", 1.0f, HEIGHT + 1.0f},
        {"far away", 1.0e9f, 1.0e9f},
    };
    CHECK_EACH_CASE(outside, should_report_nothing_outside_the_image);

    CHECK_RUN(should_take_one_entry_from_a_flat_picture);
    CHECK_RUN(should_order_by_how_much_of_the_picture_is_that_colour);
    CHECK_RUN(should_group_near_identical_colours);
    CHECK_RUN(should_abort_without_an_image);
    return CHECK_RESULT();
}
