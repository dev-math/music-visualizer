#include "draw.h"
#include "framebuffer.h"
#include <assert.h>
#include <stdlib.h>

static inline int is_inside(const Framebuffer *fb, Point p) {
    return p.x >= 0 && p.y >= 0 && p.x < fb->width && p.y < fb->height;
}

/* bresenham's line algorithm */
void draw_line(Framebuffer *fb, Point p0, Point p1, Color color) {
    assert(is_inside(fb, p0) && is_inside(fb, p1));

    int dx = abs(p1.x - p0.x), step_x = p0.x < p1.x ? 1 : -1;
    int dy = -abs(p1.y - p0.y), step_y = p0.y < p1.y ? 1 : -1;
    int error = dx + dy;

    int x = p0.x;
    int y = p0.y;

    while (1) {
        framebuffer_put_pixel(fb, x, y, color);
        if (x == p1.x && y == p1.y)
            break;
        int e2 = 2 * error;
        if (e2 >= dy) {
            error += dy;
            x += step_x;
        }
        if (e2 <= dx) {
            error += dx;
            y += step_y;
        }
    }
}

void Draw_TrianglePerimeter(Framebuffer *fb, Point p0, Point p1, Point p2,
                            Color color) {
    assert(is_inside(fb, p0) && is_inside(fb, p1) && is_inside(fb, p2));

    draw_line(fb, p0, p1, color);
    draw_line(fb, p1, p2, color);
    draw_line(fb, p0, p2, color);
}
