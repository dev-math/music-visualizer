#ifndef DRAW_RASTER_H
#define DRAW_RASTER_H

#include "draw/framebuffer.h"

// A triangle corner ready to be rasterised: where it lands on the screen,
// how far away it is, and how brightly lit it is. Smaller depth is nearer
// the camera.
//
// `shade` scales the triangle's colour at that corner and is interpolated
// across the face, which is Gouraud shading: brightness worked out per
// corner and blended between them, so a curved surface shades smoothly
// instead of showing a flat tone per facet. 1 is the colour as given, 0 is
// black. Use VERTEX_UNSHADED rather than leaving it zero -- a corner nobody
// lit should be at full brightness, not black.
typedef struct {
    Pixel position;
    float depth;
    float shade;
} Vertex;

// What to put in `shade` when nothing is lighting the triangle.
#define VERTEX_UNSHADED 1.0f

// Whether a draw replaces the pixel it lands on or adds light into it.
// Adding is Milkdrop's additive mode: overlapping sparks and waveforms grow
// brighter and saturate to white instead of the last one simply winning.
typedef enum {
    DRAW_REPLACE,
    DRAW_ADD,
} DrawBlend;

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
// three corners, as is each corner's shade. Covers the same pixels as
// Draw_FilledTriangle but walks a bounding box with barycentric coordinates
// instead of scanlines. A
// zero-area (degenerate) triangle draws nothing.
//
// Unlike the three above, corners outside fb are fine: the triangle is
// clipped to the frame and only its visible part is drawn, so a triangle
// that grows past the viewport loses the part that left rather than
// vanishing. A triangle entirely outside draws nothing. Corners BEHIND the
// camera are a different problem and cannot be fixed here -- the
// perspective divide has already turned them into meaningless coordinates,
// so they have to be dealt with before projection.
void Draw_FilledTriangleDepth(Framebuffer *fb, Vertex v0, Vertex v1, Vertex v2,
                              Color color);

// The same line, but clipped to fb instead of asserting on an endpoint
// outside it, and drawn with the given blend. Leaving the frame is normal
// for the things this is for -- a waveform wider than the screen, a spark
// drifting off the edge -- and inside the frame it draws exactly the pixels
// Draw_Line would. A line entirely outside draws nothing.
void Draw_LineClipped(Framebuffer *fb, Pixel p0, Pixel p1, Color color,
                      DrawBlend blend);

// The three edges of the triangle, each clipped to fb the way
// Draw_LineClipped clips one. This is the wireframe counterpart to
// Draw_FilledTriangleDepth: corners outside fb are fine and only the
// visible part of each edge is drawn.
void Draw_TrianglePerimeterClipped(Framebuffer *fb, Pixel p0, Pixel p1,
                                   Pixel p2, Color color);

// A square dot `size` pixels across (>= 1), clipped to fb. A dot of 1 is
// the single pixel at `centre`; a bigger one grows right and down from it,
// which is how Milkdrop's thick dots sit on their point.
void Draw_Dot(Framebuffer *fb, Pixel centre, int size, Color color,
              DrawBlend blend);

#endif
