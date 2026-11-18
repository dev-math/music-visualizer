#include "draw/raster.h"
#include "draw/framebuffer_internal.h"
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>

static inline int is_inside(const Framebuffer *fb, Pixel p) {
    return p.x >= 0 && p.y >= 0 && p.x < fb->width && p.y < fb->height;
}

static inline void put_blended(Framebuffer *fb, Pixel p, Color color,
                               DrawBlend blend) {
    if (blend == DRAW_ADD)
        Framebuffer_AddPixel(fb, p, color);
    else
        Framebuffer_PutPixel(fb, p, color);
}

/* bresenham's line algorithm */
static void line_blended(Framebuffer *fb, Pixel p0, Pixel p1, Color color,
                         DrawBlend blend) {
    int dx = abs(p1.x - p0.x), step_x = p0.x < p1.x ? 1 : -1;
    int dy = -abs(p1.y - p0.y), step_y = p0.y < p1.y ? 1 : -1;
    int error = dx + dy;

    int x = p0.x;
    int y = p0.y;

    while (1) {
        put_blended(fb, (Pixel){x, y}, color, blend);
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

void Draw_Line(Framebuffer *fb, Pixel p0, Pixel p1, Color color) {
    assert(is_inside(fb, p0) && is_inside(fb, p1));
    line_blended(fb, p0, p1, color, DRAW_REPLACE);
}

// Liang-Barsky: the line is p0 + t * (p1 - p0), and each edge of the frame
// narrows the range of t over which it is visible. Done in floats and
// rounded once at the end, so the integer version's repeated clipping
// cannot oscillate on a pixel boundary.
//
// For an edge written as p * t <= q, a negative p means the line is entering
// across it (so the crossing raises the earliest visible t) and a positive p
// means it is leaving (so the crossing lowers the latest).
static bool narrow(float p, float q, float *enter, float *leave) {
    if (p == 0.0f)
        return q >= 0.0f; // parallel to this edge: inside it, or nowhere

    float crossing = q / p;
    if (p < 0.0f) {
        if (crossing > *leave)
            return false;
        if (crossing > *enter)
            *enter = crossing;
    } else {
        if (crossing < *enter)
            return false;
        if (crossing < *leave)
            *leave = crossing;
    }
    return true;
}

static int rounded_between(float value, int limit) {
    int rounded = (int)(value + 0.5f);
    if (rounded < 0)
        return 0;
    return rounded > limit ? limit : rounded;
}

static bool clip_to_frame(const Framebuffer *fb, Pixel *p0, Pixel *p1) {
    float maxX = (float)(fb->width - 1);
    float maxY = (float)(fb->height - 1);
    float x = (float)p0->x, y = (float)p0->y;
    float dx = (float)(p1->x - p0->x), dy = (float)(p1->y - p0->y);

    float enter = 0.0f, leave = 1.0f;
    if (!narrow(-dx, x, &enter, &leave) ||
        !narrow(dx, maxX - x, &enter, &leave) ||
        !narrow(-dy, y, &enter, &leave) ||
        !narrow(dy, maxY - y, &enter, &leave))
        return false;

    *p0 = (Pixel){rounded_between(x + enter * dx, fb->width - 1),
                  rounded_between(y + enter * dy, fb->height - 1)};
    *p1 = (Pixel){rounded_between(x + leave * dx, fb->width - 1),
                  rounded_between(y + leave * dy, fb->height - 1)};
    return true;
}

void Draw_LineClipped(Framebuffer *fb, Pixel p0, Pixel p1, Color color,
                      DrawBlend blend) {
    assert(fb != NULL);

    if (clip_to_frame(fb, &p0, &p1))
        line_blended(fb, p0, p1, color, blend);
}

void Draw_TrianglePerimeterClipped(Framebuffer *fb, Pixel p0, Pixel p1,
                                   Pixel p2, Color color) {
    assert(fb != NULL);

    Draw_LineClipped(fb, p0, p1, color, DRAW_REPLACE);
    Draw_LineClipped(fb, p1, p2, color, DRAW_REPLACE);
    Draw_LineClipped(fb, p0, p2, color, DRAW_REPLACE);
}

void Draw_Dot(Framebuffer *fb, Pixel centre, int size, Color color,
              DrawBlend blend) {
    assert(fb != NULL && size >= 1);

    int left = centre.x - (size - 1) / 2;
    int top = centre.y - (size - 1) / 2;
    for (int y = top; y < top + size; y++) {
        for (int x = left; x < left + size; x++) {
            if (is_inside(fb, (Pixel){x, y}))
                put_blended(fb, (Pixel){x, y}, color, blend);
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

// The colour at `shade` of its full brightness, each channel rounded rather
// than truncated so a shade of 1 gives the colour back exactly.
static inline Color shaded(Color color, float shade) {
    if (shade <= 0.0f)
        return 0;

    Color result = 0;
    for (int shift = 0; shift <= 16; shift += 8) {
        unsigned channel = (color >> shift) & 0xFFu;
        unsigned lit = (unsigned)((float)channel * shade + 0.5f);
        result |= (Color)(lit > 0xFFu ? 0xFFu : lit) << shift;
    }
    return result;
}

static inline int clamped(int value, int lowest, int highest) {
    if (value < lowest)
        return lowest;
    return value > highest ? highest : value;
}

// Barycentric algorithm, with depth interpolation and the z-buffer.
void Draw_FilledTriangleDepth(Framebuffer *fb, Vertex v0, Vertex v1, Vertex v2,
                              Color color) {
    assert(fb != NULL);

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

    // Clipping the box is all the clipping a bounding-box rasteriser needs:
    // the barycentric test already decides coverage per pixel, so dropping
    // the rows and columns outside the frame leaves exactly the visible part
    // of the triangle and every write lands in bounds. No new corners, and
    // nothing to interpolate along a cut edge.
    bool flat = v0.shade == VERTEX_UNSHADED && v1.shade == VERTEX_UNSHADED &&
                v2.shade == VERTEX_UNSHADED;

    int minX = clamped(min3(v0.position.x, v1.position.x, v2.position.x), 0,
                       fb->width - 1);
    int maxX = clamped(max3(v0.position.x, v1.position.x, v2.position.x), 0,
                       fb->width - 1);
    int minY = clamped(min3(v0.position.y, v1.position.y, v2.position.y), 0,
                       fb->height - 1);
    int maxY = clamped(max3(v0.position.y, v1.position.y, v2.position.y), 0,
                       fb->height - 1);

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
            // Interpolated with the same weights as the depth, and skipped
            // altogether when no corner is shaded -- surfaces and waveforms
            // never are, and this is the inner loop of the whole renderer.
            Color lit = color;
            if (!flat) {
                float shade = (w0 * v0.shade + w1 * v1.shade + w2 * v2.shade) /
                              (float)area;
                lit = shaded(color, shade);
            }
            Framebuffer_PutPixelDepth(fb, p, depth, lit);
        }
    }
}
