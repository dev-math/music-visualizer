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

// A triangle mesh: the vertex positions, the triangles that connect them,
// and one unit normal per vertex saying which way the surface faces there.
//
// The normals are worked out from the faces rather than read from the file,
// so any OBJ gets them -- most have none, and the ones that do are ignored
// here. Each vertex takes the average of the facets meeting at it, which is
// what makes a curved surface shade smoothly instead of showing its facets.
// The cost is that a genuinely sharp edge is smoothed too; on a low-poly
// model that is a look rather than a fault.
typedef struct {
    Vector3f *vertices;
    Vector3f *normals; // one per vertex, same indices
    int verticesSize;
    Face *faces;
    int facesSize;
} Model;

// Reads the vertex positions and faces of a Wavefront OBJ file and works out
// a normal per vertex; texture coordinates, the file's own normals and
// everything else are ignored. Faces with more than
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
