#include "draw/raster.h"
#include "draw/framebuffer_internal.h"
#include <assert.h>
#include <stddef.h>
#include <stdlib.h>

static inline int is_inside(const Framebuffer *fb, Pixel p) {
    return p.x >= 0 && p.y >= 0 && p.x < fb->width && p.y < fb->height;
}

/* bresenham's line algorithm */
void Draw_Line(Framebuffer *fb, Pixel p0, Pixel p1, Color color) {
    assert(is_inside(fb, p0) && is_inside(fb, p1));

    int dx = abs(p1.x - p0.x), step_x = p0.x < p1.x ? 1 : -1;
    int dy = -abs(p1.y - p0.y), step_y = p0.y < p1.y ? 1 : -1;
    int error = dx + dy;

    int x = p0.x;
    int y = p0.y;

    while (1) {
        Framebuffer_PutPixel(fb, (Pixel){x, y}, color);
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

void Draw_TrianglePerimeter(Framebuffer *fb, Pixel p0, Pixel p1, Pixel p2,
                            Color color) {
    assert(is_inside(fb, p0) && is_inside(fb, p1) && is_inside(fb, p2));

    Draw_Line(fb, p0, p1, color);
    Draw_Line(fb, p1, p2, color);
    Draw_Line(fb, p0, p2, color);
}

int sort_points_by_y_axis(const void *a, const void *b) {
    return (*(Pixel *)a).y - (*(Pixel *)b).y;
}

void fillBottomFlatTriangle(Framebuffer *fb, Pixel v0, Pixel v1, Pixel v2,
                            Color color) {
    float invslope1 = 1.0 * (v1.x - v0.x) / (v1.y - v0.y);
    float invslope2 = 1.0 * (v2.x - v0.x) / (v2.y - v0.y);

    float curx1 = v0.x;
    float curx2 = v0.x;

    for (int scanlineY = v0.y; scanlineY <= v1.y; scanlineY++) {
        Pixel p = {curx1, scanlineY};
        Pixel p1 = {curx2, scanlineY};
        Draw_Line(fb, p, p1, color);
        curx1 += invslope1;
        curx2 += invslope2;
    }
}

void fillTopFlatTriangle(Framebuffer *fb, Pixel v1, Pixel v2, Pixel v3,
                         Color color) {
    float invslope1 = 1.0 * (v3.x - v1.x) / (v3.y - v1.y);
    float invslope2 = 1.0 * (v3.x - v2.x) / (v3.y - v2.y);

    float curx1 = v3.x;
    float curx2 = v3.x;

    for (int scanlineY = v3.y; scanlineY > v1.y; scanlineY--) {
        Pixel p = {curx1, scanlineY};
        Pixel p1 = {curx2, scanlineY};
        Draw_Line(fb, p, p1, color);
        curx1 -= invslope1;
        curx2 -= invslope2;
    }
}

// Scanline algorithm
void Draw_FilledTriangle(Framebuffer *fb, Pixel v0, Pixel v1, Pixel v2,
                         Color color) {
    assert(is_inside(fb, v0) && is_inside(fb, v1) && is_inside(fb, v2));
    Pixel nodes[] = {v0, v1, v2};
    int length = 3;
    qsort(nodes, length, sizeof(Pixel), sort_points_by_y_axis);

    if (nodes[1].y == nodes[2].y) {
        fillBottomFlatTriangle(fb, nodes[0], nodes[1], nodes[2], color);
    } else if (nodes[0].y == nodes[1].y) {
        fillTopFlatTriangle(fb, nodes[0], nodes[1], nodes[2], color);
    } else {
        Pixel v3 = {(int)(nodes[0].x + ((float)(nodes[1].y - nodes[0].y) /
                                        (float)(nodes[2].y - nodes[0].y)) *
                                           (nodes[2].x - nodes[0].x)),
                    nodes[1].y};
        fillBottomFlatTriangle(fb, nodes[0], nodes[1], v3, color);
        fillTopFlatTriangle(fb, nodes[1], v3, nodes[2], color);
    }
}

// Twice the signed area of the triangle (a, b, c): positive when the corners
// wind counter-clockwise on screen, negative when clockwise, zero when they
// are collinear. Used both as the edge test and to weight the corners.
static inline long edge_function(Pixel a, Pixel b, Pixel c) {
    return (long)(b.x - a.x) * (c.y - a.y) - (long)(b.y - a.y) * (c.x - a.x);
}

static inline int min3(int a, int b, int c) {
    int smallest = a < b ? a : b;
    return smallest < c ? smallest : c;
}

static inline int max3(int a, int b, int c) {
    int largest = a > b ? a : b;
    return largest > c ? largest : c;
}

// Barycentric algorithm, with depth interpolation and the z-buffer.
void Draw_FilledTriangleDepth(Framebuffer *fb, Vertex v0, Vertex v1, Vertex v2,
                              Color color) {
    assert(is_inside(fb, v0.position) && is_inside(fb, v1.position) &&
           is_inside(fb, v2.position));

    long area = edge_function(v0.position, v1.position, v2.position);
    if (area == 0)
        return;

    // Flip clockwise triangles so the three weights below share one sign and
    // a single ">= 0" test covers both windings.
    if (area < 0) {
        Vertex swap = v1;
        v1 = v2;
        v2 = swap;
        area = -area;
    }

    int minX = min3(v0.position.x, v1.position.x, v2.position.x);
    int maxX = max3(v0.position.x, v1.position.x, v2.position.x);
    int minY = min3(v0.position.y, v1.position.y, v2.position.y);
    int maxY = max3(v0.position.y, v1.position.y, v2.position.y);

    for (int y = minY; y <= maxY; y++) {
        for (int x = minX; x <= maxX; x++) {
            Pixel p = {x, y};
            long w0 = edge_function(v1.position, v2.position, p);
            long w1 = edge_function(v2.position, v0.position, p);
            long w2 = edge_function(v0.position, v1.position, p);
            if (w0 < 0 || w1 < 0 || w2 < 0)
                continue;

            float depth =
                (w0 * v0.depth + w1 * v1.depth + w2 * v2.depth) / (float)area;
            Framebuffer_PutPixelDepth(fb, p, depth, color);
        }
    }
}
