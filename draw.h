#ifndef DRAW_H
#define DRAW_H

#include "framebuffer.h"

typedef struct {
    int x, y, z;
} Vector3;

typedef Vector3 Point;

// Both endpoints must be inside fb (0 <= x < width, 0 <= y < height); an
// endpoint outside is a caller bug and asserts. Off-screen geometry has to be
// clipped before it gets here.
void Draw_Line(Framebuffer *fb, Point p0, Point p1, Color color);
void Draw_TrianglePerimeter(Framebuffer *fb, Point p0, Point p1, Point p2,
                            Color color);
void Draw_FilledTriangle(Framebuffer *fb, Point p0, Point p1, Point p2,
                         Color color);

#endif
