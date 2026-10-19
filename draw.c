#include "draw.h"
#include "framebuffer.h"
#include <assert.h>
#include <stddef.h>
#include <stdlib.h>

static inline int is_inside(const Framebuffer *fb, Point p) {
    return p.x >= 0 && p.y >= 0 && p.x < fb->width && p.y < fb->height;
}

/* bresenham's line algorithm */
void Draw_Line(Framebuffer *fb, Point p0, Point p1, Color color) {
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

    Draw_Line(fb, p0, p1, color);
    Draw_Line(fb, p1, p2, color);
    Draw_Line(fb, p0, p2, color);
}

int sort_points_by_y_axis(const void *a, const void *b) {
    return (*(Point *)a).y - (*(Point *)b).y;
}

void fillBottomFlatTriangle(Framebuffer *fb, Point v0, Point v1, Point v2,
                            Color color) {
    float invslope1 = 1.0 * (v1.x - v0.x) / (v1.y - v0.y);
    float invslope2 = 1.0 * (v2.x - v0.x) / (v2.y - v0.y);

    float curx1 = v0.x;
    float curx2 = v0.x;

    for (int scanlineY = v0.y; scanlineY <= v1.y; scanlineY++) {
        Point p = {curx1, scanlineY, 0};
        Point p1 = {curx2, scanlineY, 0};
        Draw_Line(fb, p, p1, color);
        curx1 += invslope1;
        curx2 += invslope2;
    }
}

void fillTopFlatTriangle(Framebuffer *fb, Point v1, Point v2, Point v3,
                         Color color) {
    float invslope1 = 1.0 * (v3.x - v1.x) / (v3.y - v1.y);
    float invslope2 = 1.0 * (v3.x - v2.x) / (v3.y - v2.y);

    float curx1 = v3.x;
    float curx2 = v3.x;

    for (int scanlineY = v3.y; scanlineY > v1.y; scanlineY--) {
        Point p = {curx1, scanlineY, 0};
        Point p1 = {curx2, scanlineY, 0};
        Draw_Line(fb, p, p1, color);
        curx1 -= invslope1;
        curx2 -= invslope2;
    }
}

// Scanline algorithm
void Draw_FilledTriangle(Framebuffer *fb, Point v0, Point v1, Point v2,
                         Color color) {
    assert(is_inside(fb, v0) && is_inside(fb, v1) && is_inside(fb, v2));
    Point nodes[] = {v0, v1, v2};
    int length = 3;
    qsort(nodes, length, sizeof(Point), sort_points_by_y_axis);

    if (nodes[1].y == nodes[2].y) {
        fillBottomFlatTriangle(fb, nodes[0], nodes[1], nodes[2], color);
    } else if (nodes[0].y == nodes[1].y) {
        fillTopFlatTriangle(fb, nodes[0], nodes[1], nodes[2], color);
    } else {
        Point v3 = {(int)(nodes[0].x + ((float)(nodes[1].y - nodes[0].y) /
                                        (float)(nodes[2].y - nodes[0].y)) *
                                           (nodes[2].x - nodes[0].x)),
                    nodes[1].y, 0};
        fillBottomFlatTriangle(fb, nodes[0], nodes[1], v3, color);
        fillTopFlatTriangle(fb, nodes[1], v3, nodes[2], color);
    }
}

// Barycentric algorithm
// TBD
