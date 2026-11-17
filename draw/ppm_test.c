#include "draw/framebuffer_internal.h"
#include "draw/ppm.h"
#include "tests/check.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// Bytes of a string literal that may contain \x00, without the terminator.
#define BYTES(literal) literal, sizeof(literal) - 1

typedef struct {
    char *bytes;
    size_t length;
} capturedOutput;

static int write_to_memory(const Framebuffer *fb, capturedOutput *output) {
    FILE *stream = open_memstream(&output->bytes, &output->length);
    if (stream == NULL)
        return -1;
    int status = PPM_Write(fb, stream);
    fclose(stream);
    return status;
}

typedef struct {
    const char *name;
    int width;
    int height;
    Color colors[4];
    const char *expected;
    size_t expected_length;
} pixelBytesTestCases;

static int should_write_bytes(const pixelBytesTestCases *tc) {
    Framebuffer *fb = Framebuffer_Create(tc->width, tc->height);
    CHECK_AND_FAIL(fb != NULL);
    for (int index = 0; index < tc->width * tc->height; index++) {
        Framebuffer_PutPixel(fb, (Pixel){index % tc->width, index / tc->width},
                             tc->colors[index]);
    }

    capturedOutput output = {0};
    CHECK(write_to_memory(fb, &output) == 0);
    CHECK(output.length == tc->expected_length);
    CHECK(output.length == tc->expected_length &&
          memcmp(output.bytes, tc->expected, output.length) == 0);

    free(output.bytes);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

typedef struct {
    const char *name;
    int width;
    int height;
    const char *expected_header;
} headerTestCases;

static int should_write_header_and_size(const headerTestCases *tc) {
    Framebuffer *fb = Framebuffer_Create(tc->width, tc->height);
    CHECK_AND_FAIL(fb != NULL);

    capturedOutput output = {0};
    size_t header_length = strlen(tc->expected_header);
    CHECK(write_to_memory(fb, &output) == 0);
    CHECK(output.length ==
          header_length + (size_t)tc->width * (size_t)tc->height * 3);
    CHECK(output.length >= header_length &&
          memcmp(output.bytes, tc->expected_header, header_length) == 0);

    free(output.bytes);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

static int should_report_write_failure(void) {
    Framebuffer *fb = Framebuffer_Create(2, 2);
    CHECK_AND_FAIL(fb != NULL);
    char storage[64] = {0};
    FILE *read_only = fmemopen(storage, sizeof storage, "r");
    CHECK_AND_FAIL(read_only != NULL);

    CHECK(PPM_Write(fb, read_only) == -1);

    fclose(read_only);
    Framebuffer_Destroy(fb);
    return CHECK_RESULT();
}

int main(void) {
    static const pixelBytesTestCases pixel_bytes_cases[] = {
        {"1x1 red", 1, 1, {0xFF0000}, BYTES("P6\n1 1\n255\n\xFF\x00\x00")},
        {"channels stay in R, G, B order",
         1,
         1,
         {0x123456},
         BYTES("P6\n1 1\n255\n\x12\x34\x56")},
        {"left pixel before right",
         2,
         1,
         {0xFF0000, 0x0000FF},
         BYTES("P6\n2 1\n255\n\xFF\x00\x00\x00\x00\xFF")},
        {"top row before bottom",
         1,
         2,
         {0x00FF00, 0xFFFFFF},
         BYTES("P6\n1 2\n255\n\x00\xFF\x00\xFF\xFF\xFF")},
        {"2x2 is written row by row",
         2,
         2,
         {0xFF0000, 0x00FF00, 0x0000FF, 0xFFFFFF},
         BYTES(
             "P6\n2 2\n255\n\xFF\x00\x00\x00\xFF\x00\x00\x00\xFF\xFF\xFF\xFF")},
    };
    CHECK_EACH_CASE(pixel_bytes_cases, should_write_bytes);

    static const headerTestCases header_cases[] = {
        {"multi-digit width", 12, 3, "P6\n12 3\n255\n"},
        {"typical 1024x768", 1024, 768, "P6\n1024 768\n255\n"},
    };
    CHECK_EACH_CASE(header_cases, should_write_header_and_size);

    CHECK_RUN(should_report_write_failure);

    return CHECK_RESULT();
}
