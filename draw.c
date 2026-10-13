#include "draw.h"
#include "framebuffer.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int is_inside(const Framebuffer *fb, Point p) {
    return p.x >= 0 && p.y >= 0 && p.x < fb->width && p.y < fb->height;
}

void draw_line(Framebuffer *fb, Point p0, Point p1, Color color) {
    assert(is_inside(fb, p0) && is_inside(fb, p1));

    if (p0.x == p1.x && p1.y == p0.y) {
        fprintf(stdout,
                "[DEBUG] points p0(%d,%d) and p1(%d,%d) are equal, skiping "
                "draw_line execution...\n",
                p0.x, p0.y, p1.x, p1.y);
        return;
    }

    int dx = p1.x - p0.x;
    int dy = p1.y - p0.y;
    if (abs(dx) > abs(dy)) {
        if (dx == 0)
            return;
        float slope = (float)dy / (float)dx;
        float b = p0.y - slope * p0.x;
        int step = (dx < 0) ? -1 : 1;

        int x = p0.x;

        while (1) {
            framebuffer_put_pixel(fb, x, round(slope * x + b), color);
            if (x == p1.x) {
                break;
            }
            x += step;
        }
    } else {
        if (dy == 0) {
            return;
        }
        float slope = (float)dx / (float)dy;
        float b = p0.x - slope * p0.y;
        int step = (dy < 0) ? -1 : 1;

        int y = p0.y;

        while (1) {
            framebuffer_put_pixel(fb, round(y * slope + b), y, color);
            if (y == p1.y) {
                break;
            }
            y += step;
        }
    }
}
