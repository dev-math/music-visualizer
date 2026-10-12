#ifndef DRAW_H
#define DRAW_H

#include "framebuffer.h"

typedef struct {
    int x, y, z;
} Vector3;

typedef Vector3 Point;

void draw_line(Framebuffer *fb, Point p0, Point p1, Color color);

#endif
