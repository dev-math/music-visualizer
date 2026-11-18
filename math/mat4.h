#ifndef MATH_MAT4_H
#define MATH_MAT4_H

#include "math/vector.h"

// A 4x4 transformation matrix, row-major: m[row][column]. Points are column
// vectors, so a point is transformed as M * p and matrices compose right to
// left -- Mat4_Multiply(outer, inner) applies inner first.
typedef struct {
    float m[4][4];
} Mat4;

Mat4 Mat4_Identity(void);
Mat4 Mat4_Scale(float sx, float sy, float sz);
Mat4 Mat4_Translation(float tx, float ty, float tz);
Mat4 Mat4_RotationX(float radians);
Mat4 Mat4_RotationY(float radians);
Mat4 Mat4_RotationZ(float radians);

// Right-handed perspective projection looking down -z, mapping the view
// frustum to clip space. fovRadians is the vertical field of view; aspect is
// width / height; near and far are positive distances in front of the camera.
// All of fovRadians, aspect and near must be > 0 and far must exceed near;
// anything else is a caller bug and asserts.
Mat4 Mat4_Perspective(float fovRadians, float aspect, float near, float far);

Mat4 Mat4_Multiply(Mat4 outer, Mat4 inner);

// Transforms p as a point (w = 1) and divides by the resulting w, so a
// projection matrix produces the perspective divide. A point that lands on
// w == 0 has no projection and is a caller bug: clip before projecting.
Vector3f Mat4_TransformPoint(Mat4 m, Vector3f p);

// Transforms p as a DIRECTION (w = 0) rather than a point: no translation,
// no divide. Moving an arrow is not moving its tip -- a surface normal that
// picked up the translation would point somewhere else entirely.
//
// Under a non-uniform scale this is an approximation: squashing a shape
// tilts its normals in a way only the inverse transpose gets exactly right.
// Normalising the result afterwards makes a uniform scale exact, which is
// what every scene here uses.
Vector3f Mat4_TransformDirection(Mat4 m, Vector3f p);

// The same transform WITHOUT the divide, reporting the w the point landed
// on. A caller that has to decide whether a point can be projected at all
// needs w first: under a perspective matrix w is the distance in front of
// the camera, so w <= 0 is a point level with or behind it. After the divide
// that point is indistinguishable from one in front -- the two signs cancel
// -- which is why anything wanting to reject it has to ask here.
Vector3f Mat4_TransformPointHomogeneous(Mat4 m, Vector3f p, float *outW);

#endif
