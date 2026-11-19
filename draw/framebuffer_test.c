#include "draw/framebuffer_internal.h"
#include "tests/check.h"
#include <limits.h>
#include <math.h>
#include <stdint.h>

typedef struct {
    const char *name;
    int width;
    int height;
} sizesTestCases;

// Its CHECK_AND_FAILs return from here only, so the caller still frees fb.
static int check_all_pixels_black(const Framebuffer *fb) {
    CHECK_AND_FAIL(fb->pixels != NULL);
    for (int index = 0; index < fb->height * fb->width; index++) {
        CHECK_AND_FAIL(fb->pixels[index] == BLACK);
    }
    return CHECK_RESULT();
}

static int should_create_black_framebuffer(const sizesTestCases *tc) {
    Framebuffer *fb = Framebuffer_Create(tc->width, tc->height);
    CHECK_AND_FAIL(fb != NULL);
    CHECK(fb->width == tc->width);
    CHECK(fb->height == tc->height);
    (void)check_all_pixels_black(fb);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

static int should_reject_size(const sizesTestCases *tc) {
    Framebuffer *fb = Framebuffer_Create(tc->width, tc->height);
    CHECK(fb == NULL);
    if (fb != NULL)
        Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

typedef struct {
    const char *name;
    int x;
    int y;
    Color color;
} putPixelTestCases;

static const Color RED = 0xFF0000;
static const Color GREEN = 0x00FF00;
static const Color WHITE = 0xFFFFFF;

static int count_pixels_with_color(const Framebuffer *fb, Color color) {
    int count = 0;
    for (int index = 0; index < fb->width * fb->height; index++) {
        if (fb->pixels[index] == color)
            count++;
    }
    return count;
}

static int should_put_pixel_color(const putPixelTestCases *tc) {
    Framebuffer *fb = Framebuffer_Create(1024, 768);
    CHECK_AND_FAIL(fb != NULL);
    Framebuffer_PutPixel(fb, (Pixel){tc->x, tc->y}, tc->color);
    CHECK(count_pixels_with_color(fb, tc->color) == 1);
    CHECK(count_pixels_with_color(fb, BLACK) == 1024 * 768 - 1);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

typedef struct {
    const char *name;
    int first_x;
    int first_y;
    int second_x;
    int second_y;
} distinctPixelsTestCases;

static int should_keep_distinct_pixels(const distinctPixelsTestCases *tc) {
    Framebuffer *fb = Framebuffer_Create(1024, 768);
    CHECK_AND_FAIL(fb != NULL);
    Framebuffer_PutPixel(fb, (Pixel){tc->first_x, tc->first_y}, RED);
    Framebuffer_PutPixel(fb, (Pixel){tc->second_x, tc->second_y}, GREEN);
    CHECK(count_pixels_with_color(fb, RED) == 1);
    CHECK(count_pixels_with_color(fb, GREEN) == 1);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

static int should_abort_put_pixel_outside(const putPixelTestCases *tc) {
    Framebuffer *fb = Framebuffer_Create(1024, 768);
    CHECK_AND_FAIL(fb != NULL);
    CHECK_ABORTS(Framebuffer_PutPixel(fb, (Pixel){tc->x, tc->y}, tc->color));
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

static int should_overwrite_put_pixel(void) {
    Framebuffer *fb = Framebuffer_Create(1024, 768);
    CHECK_AND_FAIL(fb != NULL);
    Framebuffer_PutPixel(fb, (Pixel){10, 20}, RED);
    Framebuffer_PutPixel(fb, (Pixel){10, 20}, GREEN);
    CHECK(count_pixels_with_color(fb, RED) == 0);
    CHECK(count_pixels_with_color(fb, GREEN) == 1);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

typedef struct {
    const char *name;
    float firstDepth;
    float secondDepth;
    bool expectedSecondWins;
} depthTestCases;

// The second write only lands when it is strictly nearer, so a tie keeps
// whatever was drawn first.
static int should_keep_the_nearest_pixel(const depthTestCases *tc) {
    Framebuffer *fb = Framebuffer_Create(64, 48);
    CHECK_AND_FAIL(fb != NULL);
    Pixel p = {10, 20};

    bool firstWritten = Framebuffer_PutPixelDepth(fb, p, tc->firstDepth, RED);
    bool secondWritten =
        Framebuffer_PutPixelDepth(fb, p, tc->secondDepth, GREEN);

    CHECK(firstWritten);
    CHECK(secondWritten == tc->expectedSecondWins);
    CHECK(count_pixels_with_color(fb, tc->expectedSecondWins ? GREEN : RED) ==
          1);
    CHECK(count_pixels_with_color(fb, tc->expectedSecondWins ? RED : GREEN) ==
          0);
    CHECK(fb->depth[p.y * fb->width + p.x] ==
          (tc->expectedSecondWins ? tc->secondDepth : tc->firstDepth));

    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

static int check_all_depths_infinite(const Framebuffer *fb) {
    CHECK_AND_FAIL(fb->depth != NULL);
    for (int index = 0; index < fb->width * fb->height; index++) {
        CHECK_AND_FAIL(isinf(fb->depth[index]) && fb->depth[index] > 0);
    }
    return CHECK_RESULT();
}

static int should_start_with_nothing_drawn(void) {
    Framebuffer *fb = Framebuffer_Create(64, 48);
    CHECK_AND_FAIL(fb != NULL);
    check_all_depths_infinite(fb);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

static int should_accept_any_depth_on_an_untouched_pixel(void) {
    Framebuffer *fb = Framebuffer_Create(64, 48);
    CHECK_AND_FAIL(fb != NULL);
    CHECK(Framebuffer_PutPixelDepth(fb, (Pixel){0, 0}, 1e30f, RED));
    CHECK(Framebuffer_PutPixelDepth(fb, (Pixel){1, 0}, -1e30f, RED));
    CHECK(count_pixels_with_color(fb, RED) == 2);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

static int should_reset_colour_and_depth_on_clear(void) {
    Framebuffer *fb = Framebuffer_Create(64, 48);
    CHECK_AND_FAIL(fb != NULL);
    Framebuffer_PutPixelDepth(fb, (Pixel){5, 5}, 0.5f, RED);

    Framebuffer_Clear(fb, GREEN);

    CHECK(count_pixels_with_color(fb, RED) == 0);
    CHECK(count_pixels_with_color(fb, GREEN) == fb->width * fb->height);
    check_all_depths_infinite(fb);
    // A pixel rejected before the clear is accepted after it.
    CHECK(Framebuffer_PutPixelDepth(fb, (Pixel){5, 5}, 0.9f, RED));

    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

static int should_abort_put_pixel_depth_outside(const putPixelTestCases *tc) {
    Framebuffer *fb = Framebuffer_Create(1024, 768);
    CHECK_AND_FAIL(fb != NULL);
    CHECK_ABORTS(
        Framebuffer_PutPixelDepth(fb, (Pixel){tc->x, tc->y}, 0.5f, tc->color));
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// Feedback effects keep the previous frame's colours and draw over them, so
// the depths have to be resettable on their own.
static int should_reset_only_the_depth(void) {
    Framebuffer *fb = Framebuffer_Create(64, 48);
    CHECK_AND_FAIL(fb != NULL);
    Framebuffer_Clear(fb, GREEN);
    Framebuffer_PutPixelDepth(fb, (Pixel){5, 5}, 0.5f, RED);

    Framebuffer_ClearDepth(fb);

    CHECK(count_pixels_with_color(fb, RED) == 1);
    CHECK(count_pixels_with_color(fb, GREEN) == fb->width * fb->height - 1);
    check_all_depths_infinite(fb);
    // The pixel that owned the depth can now be overdrawn from any distance.
    CHECK(Framebuffer_PutPixelDepth(fb, (Pixel){5, 5}, 9.0f, WHITE));

    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// Effects rewrite whole images, so they need the buffer itself rather than
// one pixel at a time -- but still without seeing the struct.
static int should_expose_the_pixels_for_writing(void) {
    Framebuffer *fb = Framebuffer_Create(8, 4);
    CHECK_AND_FAIL(fb != NULL);

    Color *pixels = Framebuffer_PixelsMutable(fb);
    CHECK_AND_FAIL(pixels != NULL);
    CHECK(pixels == Framebuffer_Pixels(fb));

    for (int i = 0; i < 8 * 4; i++)
        pixels[i] = WHITE;
    CHECK(count_pixels_with_color(fb, WHITE) == 8 * 4);

    // Writing through the span is the same memory PutPixel writes.
    Framebuffer_PutPixel(fb, (Pixel){3, 2}, RED);
    CHECK(pixels[2 * 8 + 3] == RED);

    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// Additive drawing is how overlapping light behaves: two half-bright sparks
// on the same pixel are one bright spark, and nothing ever wraps around to
// dark. Each channel is clamped on its own, so a red spark over a blue one
// gives magenta rather than one of the two winning.
typedef struct {
    const char *name;
    Color under;
    Color added;
    Color expected;
} additiveCase;

static int should_add_light_into_a_pixel(const additiveCase *c) {
    Framebuffer *fb = Framebuffer_Create(4, 3);
    CHECK_AND_FAIL(fb != NULL);

    Pixel at = {2, 1};
    Framebuffer_PutPixel(fb, at, c->under);
    Framebuffer_AddPixel(fb, at, c->added);

    CHECK(Framebuffer_Pixels(fb)[1 * 4 + 2] == c->expected);
    // Its neighbours are untouched.
    CHECK(Framebuffer_Pixels(fb)[1 * 4 + 1] == BLACK);
    CHECK(Framebuffer_Pixels(fb)[1 * 4 + 3] == BLACK);

    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

typedef struct {
    const char *name;
    Color under;
    Color over;
    int weight;
    Color expected;
} blendCase;

static int should_blend_into_a_pixel(const blendCase *c) {
    Framebuffer *fb = Framebuffer_Create(4, 3);
    CHECK_AND_FAIL(fb != NULL);

    Pixel at = {2, 1};
    Framebuffer_PutPixel(fb, at, c->under);
    Framebuffer_BlendPixel(fb, at, c->over, c->weight);

    CHECK(Framebuffer_Pixels(fb)[1 * 4 + 2] == c->expected);
    CHECK(Framebuffer_Pixels(fb)[1 * 4 + 1] == BLACK);
    CHECK(Framebuffer_Pixels(fb)[1 * 4 + 3] == BLACK);

    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// Blending leaves the depth buffer alone, like adding light does: a picture
// laid over the frame is not a surface anything can be behind.
static int should_blend_without_touching_the_depth(void) {
    Framebuffer *fb = Framebuffer_Create(4, 3);
    CHECK_AND_FAIL(fb != NULL);

    Pixel at = {1, 1};
    Framebuffer_Clear(fb, BLACK);
    Framebuffer_BlendPixel(fb, at, RED, FRAMEBUFFER_OPAQUE);

    CHECK(Framebuffer_PutPixelDepth(fb, at, 0.9f, GREEN));
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

static int should_abort_on_a_bad_blend_weight(void) {
    Framebuffer *fb = Framebuffer_Create(4, 3);
    CHECK_AND_FAIL(fb != NULL);

    CHECK_ABORTS(Framebuffer_BlendPixel(fb, (Pixel){0, 0}, RED, -1));
    CHECK_ABORTS(
        Framebuffer_BlendPixel(fb, (Pixel){0, 0}, RED, FRAMEBUFFER_OPAQUE + 1));
    CHECK_ABORTS(Framebuffer_BlendPixel(fb, (Pixel){-1, 0}, RED, 128));

    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// Light does not care what is in front of it, and it leaves no depth behind
// for the next triangle to be hidden by.
static int should_ignore_depth_when_adding_light(void) {
    Framebuffer *fb = Framebuffer_Create(4, 3);
    CHECK_AND_FAIL(fb != NULL);

    Pixel at = {0, 0};
    CHECK(Framebuffer_PutPixelDepth(fb, at, 1.0f, 0x202020));
    Framebuffer_AddPixel(fb, at, 0x202020);
    CHECK(Framebuffer_Pixels(fb)[0] == 0x404040);

    // Still 1.0 in the depth buffer: a nearer pixel wins, a farther one does
    // not, exactly as before the light was added.
    CHECK(!Framebuffer_PutPixelDepth(fb, at, 2.0f, RED));
    CHECK(Framebuffer_PutPixelDepth(fb, at, 0.5f, RED));

    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

static int should_abort_adding_outside_the_frame(void) {
    Framebuffer *fb = Framebuffer_Create(4, 3);
    CHECK_AND_FAIL(fb != NULL);

    CHECK_ABORTS(Framebuffer_AddPixel(fb, (Pixel){-1, 0}, RED));
    CHECK_ABORTS(Framebuffer_AddPixel(fb, (Pixel){0, -1}, RED));
    CHECK_ABORTS(Framebuffer_AddPixel(fb, (Pixel){4, 0}, RED));
    CHECK_ABORTS(Framebuffer_AddPixel(fb, (Pixel){0, 3}, RED));

    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

// A copy is what lets the pipeline show something it does not feed back.
static int should_copy_every_pixel(void) {
    Framebuffer *from = Framebuffer_Create(4, 3);
    Framebuffer *into = Framebuffer_Create(4, 3);
    CHECK_AND_FAIL(from != NULL && into != NULL);

    Framebuffer_Clear(into, 0x000000);
    for (int y = 0; y < 3; y++)
        for (int x = 0; x < 4; x++)
            Framebuffer_PutPixel(from, (Pixel){x, y},
                                 (Color)(0x010000 * (unsigned)(y * 4 + x)));

    Framebuffer_CopyFrom(into, from);
    for (int i = 0; i < 4 * 3; i++)
        CHECK_AND_FAIL(Framebuffer_Pixels(into)[i] ==
                       Framebuffer_Pixels(from)[i]);

    // Independent afterwards: a copy, not a second name for the same pixels.
    Framebuffer_PutPixel(from, (Pixel){0, 0}, 0xFFFFFF);
    CHECK(Framebuffer_Pixels(into)[0] != 0xFFFFFF);

    Framebuffer_Destroy(into);
    Framebuffer_Destroy(from);
    return CHECK_RESULT();
}

static int should_abort_copying_between_different_sizes(void) {
    Framebuffer *small = Framebuffer_Create(4, 3);
    Framebuffer *large = Framebuffer_Create(8, 3);
    CHECK_AND_FAIL(small != NULL && large != NULL);

    CHECK_ABORTS(Framebuffer_CopyFrom(small, large));
    CHECK_ABORTS(Framebuffer_CopyFrom(NULL, small));
    CHECK_ABORTS(Framebuffer_CopyFrom(small, NULL));

    Framebuffer_Destroy(large);
    Framebuffer_Destroy(small);
    return CHECK_RESULT();
}

int main(void) {
    CHECK_RUN(should_copy_every_pixel);
    CHECK_RUN(should_abort_copying_between_different_sizes);
    static const sizesTestCases invalid_sizes[] = {
        {"zero width", 0, 768},
        {"zero height", 1024, 0},
        {"negative width", -1, 768},
        {"negative height", 1024, -1},
        {"width * height overflows int", INT_MAX, 2},
        {"both INT_MAX", INT_MAX, INT_MAX},
        {"65536x65536 overflows int", 65536, 65536},
        {"46341x46341 just over INT_MAX pixels", 46341, 46341},
    };
    CHECK_EACH_CASE(invalid_sizes, should_reject_size);

    static const sizesTestCases valid_sizes[] = {
        {"typical 1024x768", 1024, 768},
        {"single pixel", 1, 1},
        {"single row", 640, 1},
        {"single column", 1, 480},
    };
    CHECK_EACH_CASE(valid_sizes, should_create_black_framebuffer);

    static const additiveCase additives[] = {
        {"two half greys make one full grey", 0x404040, 0x404040, 0x808080},
        {"onto black is just the light", 0x000000, 0x123456, 0x123456},
        {"white stays white instead of wrapping", 0xFFFFFF, 0xFFFFFF, 0xFFFFFF},
        {"each channel clamps on its own", 0xFF0000, 0x01FF01, 0xFFFF01},
        {"red over blue is magenta", 0x0000FF, 0xFF0000, 0xFF00FF},
        {"adding nothing changes nothing", 0x336699, 0x000000, 0x336699},
    };
    CHECK_EACH_CASE(additives, should_add_light_into_a_pixel);

    static const blendCase blend_cases[] = {
        // A full weight has to give the colour back bit for bit, not
        // 255/256 of it: this is the rounding case the gotchas record.
        {"full weight replaces", 0x000000, 0xFFFFFF, FRAMEBUFFER_OPAQUE,
         0xFFFFFF},
        {"full weight on a colour", 0x112233, 0xFF8800, FRAMEBUFFER_OPAQUE,
         0xFF8800},
        {"no weight leaves it alone", 0x112233, 0xFF8800, 0, 0x112233},
        {"half way between black and white", 0x000000, 0xFFFFFF,
         FRAMEBUFFER_OPAQUE / 2, 0x808080},
        // Channel by channel: a blend of the packed integers would bleed
        // red into green and still look plausible.
        {"red over blue stays out of green", 0x0000FF, 0xFF0000,
         FRAMEBUFFER_OPAQUE / 2, 0x800080},
    };
    CHECK_EACH_CASE(blend_cases, should_blend_into_a_pixel);
    CHECK_RUN(should_blend_without_touching_the_depth);
    CHECK_RUN(should_abort_on_a_bad_blend_weight);
    CHECK_RUN(should_ignore_depth_when_adding_light);
    CHECK_RUN(should_abort_adding_outside_the_frame);

    static const putPixelTestCases paint_pixels_cases[] = {
        {"should paint the pixel 0 0 as red", 0, 0, 0xFF0000},
        {"top-right corner", 1023, 0, RED},
        {"bottom-left corner", 0, 767, GREEN},
        {"bottom-right corner", 1023, 767, WHITE},
        {"middle", 512, 384, RED},
        {"first pixel of the second row", 0, 1, GREEN},
    };
    CHECK_EACH_CASE(paint_pixels_cases, should_put_pixel_color);

    static const distinctPixelsTestCases distinct_pixels_cases[] = {
        {"(1, 0) and (0, 1)", 1, 0, 0, 1},
        {"(2, 1) and (1, 2)", 2, 1, 1, 2},
        {"end of row 0 and start of row 1", 1023, 0, 0, 1},
        {"(767, 0) and (0, 767)", 767, 0, 0, 767},
        {"top-left and bottom-right corners", 0, 0, 1023, 767},
    };
    CHECK_EACH_CASE(distinct_pixels_cases, should_keep_distinct_pixels);

    static const putPixelTestCases outside_cases[] = {
        {"x = -1", -1, 0, WHITE},
        {"y = -1", 0, -1, WHITE},
        {"x = width (would wrap into row 1)", 1024, 0, WHITE},
        {"y = height", 0, 768, WHITE},
        {"both past the end", 1024, 768, WHITE},
        {"far away", INT_MAX, INT_MAX, WHITE},
    };
    CHECK_EACH_CASE(outside_cases, should_abort_put_pixel_outside);

    CHECK_RUN(should_overwrite_put_pixel);

    static const depthTestCases depth_cases[] = {
        {"nearer overwrites", 0.8f, 0.2f, true},
        {"farther is discarded", 0.2f, 0.8f, false},
        {"equal depth keeps the first", 0.5f, 0.5f, false},
        {"negative depth is still nearer", 0.0f, -1.0f, true},
        {"barely nearer still wins", 0.5f, 0.4999f, true},
    };
    CHECK_EACH_CASE(depth_cases, should_keep_the_nearest_pixel);

    CHECK_EACH_CASE(outside_cases, should_abort_put_pixel_depth_outside);

    CHECK_RUN(should_start_with_nothing_drawn);
    CHECK_RUN(should_accept_any_depth_on_an_untouched_pixel);
    CHECK_RUN(should_reset_colour_and_depth_on_clear);
    CHECK_RUN(should_reset_only_the_depth);
    CHECK_RUN(should_expose_the_pixels_for_writing);

    return CHECK_RESULT();
}
