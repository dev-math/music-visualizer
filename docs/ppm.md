# PPM output

Saves a framebuffer as a PPM image, the simplest common image format, so a frame can be inspected without a window.

Source: `ppm.h`, `ppm.c`, tests in `ppm_test.c`.

## Format

Binary PPM ("P6"): a text header `P6\n<width> <height>\n255\n`, then 3 bytes per pixel (red, green, blue), top row first, left to right. That is the framebuffer's own row-major order, so the writer walks the pixel array from start to end.

## Design

`int ppm_write(const Framebuffer *fb, FILE *out)` writes to a stream the caller opened, and returns 0 on success or -1 on a write error. Keeping file opening out of the writer means:

- tests capture the output in memory (`open_memstream`) and compare exact bytes, with no files on disk; a read-only `fmemopen` stream tests the error path;
- the caller (`main.c`) owns the path and reports errors with that context.

Streams are buffered, so a late error such as a full disk can surface only in `fclose`; callers must check it too (see the example in `ppm.h`).

## Color bytes

Each `0x00RRGGBB` pixel is split with shifts and masks (`(color >> 16) & 0xFF` for red, and so on). Copying the `uint32_t` memory directly would be wrong: x86 is little-endian, so it stores the value lowest byte first and the file would get blue, green, red plus an extra byte.
