#ifndef DRAW_RASTER_H
#define DRAW_RASTER_H

#include "draw/framebuffer.h"

// A triangle corner ready to be rasterised: where it lands on the screen,
// plus how far away it is. Smaller depth is nearer the camera.
typedef struct {
    Pixel position;
    float depth;
} Vertex;

// Both endpoints must be inside fb (0 <= x < width, 0 <= y < height); an
// endpoint outside is a caller bug and asserts. Off-screen geometry has to be
// clipped before it gets here.
void Draw_Line(Framebuffer *fb, Pixel p0, Pixel p1, Color color);
void Draw_TrianglePerimeter(Framebuffer *fb, Pixel p0, Pixel p1, Pixel p2,
                            Color color);
void Draw_FilledTriangle(Framebuffer *fb, Pixel p0, Pixel p1, Pixel p2,
                         Color color);

// Fills the triangle with the z-buffer on: each pixel is drawn only where
// this surface is nearer than whatever was drawn before, so faces may be
// passed in any order. Depth is interpolated across the triangle from the
// three corners. Covers the same pixels as Draw_FilledTriangle but walks a
// bounding box with barycentric coordinates instead of scanlines. A
// zero-area (degenerate) triangle draws nothing. Corners outside fb are a
// caller bug and assert.
void Draw_FilledTriangleDepth(Framebuffer *fb, Vertex v0, Vertex v1, Vertex v2,
                              Color color);

#endif
