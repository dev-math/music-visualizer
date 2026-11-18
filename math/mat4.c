#include "math/mat4.h"
#include <assert.h>
#include <math.h>
#include <stddef.h>

Mat4 Mat4_Identity(void) {
    Mat4 result = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
    return result;
}

Mat4 Mat4_Scale(float sx, float sy, float sz) {
    Mat4 result = Mat4_Identity();
    result.m[0][0] = sx;
    result.m[1][1] = sy;
    result.m[2][2] = sz;
    return result;
}

Mat4 Mat4_Translation(float tx, float ty, float tz) {
    Mat4 result = Mat4_Identity();
    result.m[0][3] = tx;
    result.m[1][3] = ty;
    result.m[2][3] = tz;
    return result;
}

Mat4 Mat4_RotationX(float radians) {
    Mat4 result = Mat4_Identity();
    float c = cosf(radians), s = sinf(radians);
    result.m[1][1] = c;
    result.m[1][2] = -s;
    result.m[2][1] = s;
    result.m[2][2] = c;
    return result;
}

Mat4 Mat4_RotationY(float radians) {
    Mat4 result = Mat4_Identity();
    float c = cosf(radians), s = sinf(radians);
    result.m[0][0] = c;
    result.m[0][2] = s;
    result.m[2][0] = -s;
    result.m[2][2] = c;
    return result;
}

Mat4 Mat4_RotationZ(float radians) {
    Mat4 result = Mat4_Identity();
    float c = cosf(radians), s = sinf(radians);
    result.m[0][0] = c;
    result.m[0][1] = -s;
    result.m[1][0] = s;
    result.m[1][1] = c;
    return result;
}

Mat4 Mat4_Perspective(float fovRadians, float aspect, float near, float far) {
    assert(fovRadians > 0 && aspect > 0 && near > 0 && far > near);

    Mat4 result = {{{0}}};
    float focal = 1.0f / tanf(fovRadians / 2.0f);
    result.m[0][0] = focal / aspect;
    result.m[1][1] = focal;
    result.m[2][2] = (far + near) / (near - far);
    result.m[2][3] = (2.0f * far * near) / (near - far);
    // Copies -z into w, so dividing by w is the perspective divide.
    result.m[3][2] = -1.0f;
    return result;
}

Mat4 Mat4_Multiply(Mat4 outer, Mat4 inner) {
    Mat4 result = {{{0}}};
    for (int row = 0; row < 4; row++) {
        for (int column = 0; column < 4; column++) {
            float sum = 0;
            for (int k = 0; k < 4; k++)
                sum += outer.m[row][k] * inner.m[k][column];
            result.m[row][column] = sum;
        }
    }
    return result;
}

Vector3f Mat4_TransformDirection(Mat4 m, Vector3f p) {
    float in[3] = {p.x, p.y, p.z};
    float out[3] = {0.0f, 0.0f, 0.0f};
    for (int row = 0; row < 3; row++) {
        for (int k = 0; k < 3; k++)
            out[row] += m.m[row][k] * in[k];
    }

    Vector3f result = {out[0], out[1], out[2]};
    return result;
}

Vector3f Mat4_TransformPointHomogeneous(Mat4 m, Vector3f p, float *outW) {
    assert(outW != NULL);

    float in[4] = {p.x, p.y, p.z, 1.0f};
    float out[4];
    for (int row = 0; row < 4; row++) {
        float sum = 0;
        for (int k = 0; k < 4; k++)
            sum += m.m[row][k] * in[k];
        out[row] = sum;
    }

    *outW = out[3];
    Vector3f result = {out[0], out[1], out[2]};
    return result;
}

Vector3f Mat4_TransformPoint(Mat4 m, Vector3f p) {
    float w;
    Vector3f out = Mat4_TransformPointHomogeneous(m, p, &w);

    assert(w != 0.0f);
    Vector3f result = {out.x / w, out.y / w, out.z / w};
    return result;
}
