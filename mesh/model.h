#ifndef MESH_MODEL_H
#define MESH_MODEL_H

#include "math/mat4.h"
#include <stdbool.h>

// One edge of a face: which entries of the model's arrays it uses, as
// 0-based indices. Only the position for now.
typedef struct {
    int positionIndex; // into Model.vertices
} FaceEdge;

// A triangle, as its three edges.
typedef struct {
    FaceEdge edges[3];
} Face;

// A triangle mesh: the vertex positions, and the triangles that connect them.
typedef struct {
    Vector3f *vertices;
    int verticesSize;
    Face *faces;
    int facesSize;
} Model;

// Reads the vertex positions and faces of a Wavefront OBJ file; texture
// coordinates, normals and everything else are ignored. Faces with more than
// three corners are split into a fan of triangles. Returns true and fills
// *outModel on success. On failure (unreadable or malformed file) prints the
// reason, leaves *outModel empty ({NULL, 0, NULL, 0}) and returns false.
bool Model_ParseWavefrontObj(const char *filepath, Model *outModel);

// Moves the mesh so its bounding box is centred on the origin and scales it
// uniformly (proportions kept) until its longest side spans 2, i.e. the
// mesh ends up inside [-1, 1]^3. OBJ files come in arbitrary units, so this
// is what lets any model be fed to the same camera. A model with no extent
// in any axis is left where it is.
void Model_FitToUnitBox(Model *model);

void Model_Destroy(Model *model);

#endif // MESH_MODEL_H
