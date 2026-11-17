#include "core/pipeline.h"
#include "draw/raster.h"
#include "math/mat4.h"
#include <math.h>

// Camera looking down -z at a model that Model_FitToUnitBox has put inside
// [-1, 1]^3. CAMERA_DISTANCE is far enough that the whole box stays within
// the field of view while it spins, so nothing lands off screen.
static const float FIELD_OF_VIEW = 1.0f;
static const float CAMERA_DISTANCE = 6.0f;
static const float NEAR_PLANE = 0.1f;
static const float FAR_PLANE = 100.0f;

static const float SPIN_PER_SECOND = 0.6f;
static const float TILT = 0.35f;

// Stands in for the audio until the FFT lands: the scale that will later be
// driven by the bass is driven by a sine wave for now.
static const float PULSE_DEPTH = 0.12f;
static const float PULSE_PER_SECOND = 2.0f;

// A colour per triangle so the faces can be told apart. This is a flat
// palette, not lighting: shading comes with the illumination model later.
static const Color FACE_PALETTE[] = {0xFF4136, 0xFF851B, 0xFFDC00, 0x2ECC40,
                                     0x0074D9, 0xB10DC9, 0xF012BE, 0x01FF70};
enum { FACE_PALETTE_SIZE = sizeof FACE_PALETTE / sizeof FACE_PALETTE[0] };

static const Color WIREFRAME_COLOR = 0x00FF66;

// Model -> world -> camera -> clip, as one matrix. Read right to left: the
// model is scaled, spun about y, tilted, pushed away from the camera and
// finally projected.
static Mat4 scene_transform(int width, int height, float seconds) {
    float pulse = 1.0f + PULSE_DEPTH * sinf(seconds * PULSE_PER_SECOND);

    Mat4 model =
        Mat4_Multiply(Mat4_RotationX(TILT),
                      Mat4_Multiply(Mat4_RotationY(seconds * SPIN_PER_SECOND),
                                    Mat4_Scale(pulse, pulse, pulse)));
    Mat4 view = Mat4_Translation(0, 0, -CAMERA_DISTANCE);
    Mat4 projection = Mat4_Perspective(FIELD_OF_VIEW, (float)width / height,
                                       NEAR_PLANE, FAR_PLANE);

    return Mat4_Multiply(projection, Mat4_Multiply(view, model));
}

// Clip space [-1, 1] to pixels, keeping z as the depth the z-buffer sorts on.
static Vertex project_vertex(Mat4 transform, Vector3f point, int width,
                             int height) {
    Vector3f clip = Mat4_TransformPoint(transform, point);
    Vertex vertex = {{(int)((clip.x + 1.0f) * (width - 1) / 2.0f),
                      (int)((1.0f - clip.y) * (height - 1) / 2.0f)},
                     clip.z};
    return vertex;
}

static bool vertex_is_on_screen(Vertex v, int width, int height) {
    return v.position.x >= 0 && v.position.y >= 0 && v.position.x < width &&
           v.position.y < height;
}

// Triangles that fall outside the viewport are skipped: the rasteriser
// requires on-screen corners and there is no clipping stage yet.
static void draw_model(Framebuffer *fb, const Model *m, Mat4 transform,
                       bool wireframe) {
    int width = Framebuffer_Width(fb);
    int height = Framebuffer_Height(fb);

    for (int i = 0; i < m->facesSize; i++) {
        Vertex a = project_vertex(
            transform, m->vertices[m->faces[i].edges[0].positionIndex], width,
            height);
        Vertex b = project_vertex(
            transform, m->vertices[m->faces[i].edges[1].positionIndex], width,
            height);
        Vertex c = project_vertex(
            transform, m->vertices[m->faces[i].edges[2].positionIndex], width,
            height);

        if (!vertex_is_on_screen(a, width, height) ||
            !vertex_is_on_screen(b, width, height) ||
            !vertex_is_on_screen(c, width, height))
            continue;

        if (wireframe) {
            Draw_TrianglePerimeter(fb, a.position, b.position, c.position,
                                   WIREFRAME_COLOR);
        } else {
            Draw_FilledTriangleDepth(fb, a, b, c,
                                     FACE_PALETTE[i % FACE_PALETTE_SIZE]);
        }
    }
}

void Pipeline_RenderFrame(Framebuffer *fb, const Model *model, float seconds,
                          bool wireframe) {
    Framebuffer_Clear(fb, BLACK);
    draw_model(
        fb, model,
        scene_transform(Framebuffer_Width(fb), Framebuffer_Height(fb), seconds),
        wireframe);
}
