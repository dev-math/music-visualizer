#include "framebuffer.h"
#include "tests/check.h"
#include <limits.h>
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
    Framebuffer *fb = framebuffer_create(tc->width, tc->height);
    CHECK_AND_FAIL(fb != NULL);
    CHECK(fb->width == tc->width);
    CHECK(fb->height == tc->height);
    (void)check_all_pixels_black(fb);
    framebuffer_destroy(fb);
    return CHECK_RESULT();
}

static int should_reject_size(const sizesTestCases *tc) {
    Framebuffer *fb = framebuffer_create(tc->width, tc->height);
    CHECK(fb == NULL);
    if (fb != NULL)
        framebuffer_destroy(fb);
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
    Framebuffer *fb = framebuffer_create(1024, 768);
    CHECK_AND_FAIL(fb != NULL);
    framebuffer_put_pixel(fb, tc->x, tc->y, tc->color);
    CHECK(count_pixels_with_color(fb, tc->color) == 1);
    CHECK(count_pixels_with_color(fb, BLACK) == 1024 * 768 - 1);
    framebuffer_destroy(fb);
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
    Framebuffer *fb = framebuffer_create(1024, 768);
    CHECK_AND_FAIL(fb != NULL);
    framebuffer_put_pixel(fb, tc->first_x, tc->first_y, RED);
    framebuffer_put_pixel(fb, tc->second_x, tc->second_y, GREEN);
    CHECK(count_pixels_with_color(fb, RED) == 1);
    CHECK(count_pixels_with_color(fb, GREEN) == 1);
    framebuffer_destroy(fb);
    return CHECK_RESULT();
}

static int should_abort_put_pixel_outside(const putPixelTestCases *tc) {
    Framebuffer *fb = framebuffer_create(1024, 768);
    CHECK_AND_FAIL(fb != NULL);
    CHECK_ABORTS(framebuffer_put_pixel(fb, tc->x, tc->y, tc->color));
    framebuffer_destroy(fb);
    return CHECK_RESULT();
}

static int should_overwrite_put_pixel(void) {
    Framebuffer *fb = framebuffer_create(1024, 768);
    CHECK_AND_FAIL(fb != NULL);
    framebuffer_put_pixel(fb, 10, 20, RED);
    framebuffer_put_pixel(fb, 10, 20, GREEN);
    CHECK(count_pixels_with_color(fb, RED) == 0);
    CHECK(count_pixels_with_color(fb, GREEN) == 1);
    framebuffer_destroy(fb);
    return CHECK_RESULT();
}

int main(void) {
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

    return CHECK_RESULT();
}
