#ifndef MATH_VECTOR_H
#define MATH_VECTOR_H

// The vocabulary types every other module speaks in. Plain values: copy
// them, compare them, put them in arrays; nothing here owns a resource.

typedef struct {
    int x, y;
} Vector2;

// A point or direction in 3D space, in whatever space the caller is working
// in (model, world or camera).
typedef struct {
    float x, y, z;
} Vector3f;

#endif
