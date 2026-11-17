#include "draw/ppm.h"
#include "draw/framebuffer_internal.h"
#include <assert.h>

// Shifts and masks work on the value, not its memory layout, so the bytes
// come out as R, G, B on any machine (a memcpy on x86 would give B, G, R, 0).
static void ppm_split_color(Color color, unsigned char rgb[3]) {
    rgb[0] = (color >> 16) & 0xFF;
    rgb[1] = (color >> 8) & 0xFF;
    rgb[2] = color & 0xFF;
}

int PPM_Write(const Framebuffer *fb, FILE *out) {
    assert(fb != NULL && fb->pixels != NULL && out != NULL);
    if (fprintf(out, "P6\n%d %d\n255\n", fb->width, fb->height) < 0)
        return -1;

    for (int index = 0; index < fb->width * fb->height; index++) {
        unsigned char rgb[3];
        ppm_split_color(fb->pixels[index], rgb);
        if (fwrite(rgb, 1, sizeof rgb, out) != sizeof rgb)
            return -1;
    }
    return 0;
}
