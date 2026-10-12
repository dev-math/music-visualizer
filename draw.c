#include "draw.h"
#include "framebuffer.h"
#include <assert.h>
#include <stdio.h>

void draw_line(Framebuffer *fb, Point p0, Point p1, Color color) {
    if (p0.x == p1.x && p1.y == p0.y) {
        fprintf(stdout,
                "[DEBUG] points p0(%d,%d) and p1(%d,%d) are equal, skiping "
                "draw_line execution...\n",
                p0.x, p0.y, p1.x, p1.y);
        return;
    }

    int dx = p1.x - p0.x;
    int dy = p1.y - p0.y;

    if (dx == 0) {
        fprintf(stderr, "error: division by zero, p0(%d,%d) and p1(%d,%d)\n",
                p0.x, p0.y, p1.x, p1.y);
        return;
    }
    double slop = (double)dy / dx;

    if (slop > 1 || slop < 0) {
        fprintf(
            stderr,
            "for now only slops in the interval 0 <= slop <= 1 is supported\n");
        return;
    }

    Point greater = p1;
    Point lesser = p0;
    if (p0.x > p1.x) {
        greater = p0;
        lesser = p1;
    }

    int y = lesser.y;
    double error = slop - 1;

    for (int x = lesser.x; x <= greater.x; x++) {
        framebuffer_put_pixel(fb, x, y, color);
        if (error >= 0) {
            y += 1;
            error -= 1;
        }

        error += slop;
    }
}
