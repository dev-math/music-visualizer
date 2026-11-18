#include "mesh/model.h"
#include <assert.h>
#include <ctype.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Returns the file's contents followed by a '\0' (not counted in outSize),
// or NULL if it can't be read. The caller frees the buffer.
static char *read_entire_file(const char *filepath, size_t *outSize) {
    FILE *file = fopen(filepath, "rb");
    if (!file)
        return NULL;

    fseek(file, 0, SEEK_END);
    long fileLength = ftell(file);
    fseek(file, 0, SEEK_SET);
    if (fileLength < 0) {
        fclose(file);
        return NULL;
    }

    char *buffer = malloc(fileLength + 1);
    if (!buffer) {
        fclose(file);
        return NULL;
    }

    size_t bytesRead = fread(buffer, 1, fileLength, file);
    buffer[bytesRead] = '\0';
    fclose(file);

    if (outSize)
        *outSize = bytesRead;
    return buffer;
}

static const char *skip_whitespace(const char *text) {
    while (*text != '\0' && isspace((unsigned char)*text))
        text++;
    return text;
}

static const char *skip_to_next_whitespace(const char *text) {
    while (*text != '\0' && !isspace((unsigned char)*text))
        text++;
    return text;
}

// True if the line starts with the one-letter OBJ keyword ('v', 'f', ...)
// followed by whitespace, so "v 1 2 3" matches 'v' but "vt 0.5 0.5" doesn't.
static bool line_starts_with_keyword(const char *line, char keyword) {
    return line[0] == keyword && (line[1] == ' ' || line[1] == '\t');
}

static bool is_vertex_line(const char *line) {
    return line_starts_with_keyword(line, 'v');
}

static bool is_face_line(const char *line) {
    return line_starts_with_keyword(line, 'f');
}

// Number of corners in the rest of a face line, e.g. 4 for "1 2 3 4".
static int count_face_corners(const char *cornersText) {
    int cornerCount = 0;
    for (const char *corner = skip_whitespace(cornersText); *corner != '\0';
         corner = skip_whitespace(skip_to_next_whitespace(corner))) {
        cornerCount++;
    }
    return cornerCount;
}

// Parses one face corner such as "7", "7/2" or "7/2/5" at *cursor and moves
// *cursor past it. Only the position index is kept, converted to a 0-based
// index. OBJ indices are 1-based, or negative to count back from the last
// vertex read so far (-1 is the latest); both may only refer to vertices
// already read.
static bool parse_face_corner(const char **cursor, int verticesReadSoFar,
                              int *outVertexIndex) {
    const char *numberStart = skip_whitespace(*cursor);
    char *numberEnd;
    long objIndex = strtol(numberStart, &numberEnd, 10);
    if (numberEnd == numberStart)
        return false;
    // Skips the "/2/5" texture and normal indices we don't use.
    *cursor = skip_to_next_whitespace(numberEnd);

    long vertexIndex;
    if (objIndex > 0) {
        vertexIndex = objIndex - 1;
    } else if (objIndex < 0) {
        vertexIndex = verticesReadSoFar + objIndex;
    } else {
        return false;
    }
    if (vertexIndex < 0 || vertexIndex >= verticesReadSoFar)
        return false;

    *outVertexIndex = (int)vertexIndex;
    return true;
}

// Parses the "x y z" after a "v " keyword.
static bool parse_vertex_position(const char *positionText,
                                  Vector3f *outPosition) {
    float coordinates[3];
    for (int axis = 0; axis < 3; axis++) {
        char *numberEnd;
        coordinates[axis] = strtof(positionText, &numberEnd);
        if (numberEnd == positionText)
            return false;
        positionText = numberEnd;
    }
    *outPosition = (Vector3f){coordinates[0], coordinates[1], coordinates[2]};
    return true;
}

static Vector3f subtract(Vector3f a, Vector3f b) {
    return (Vector3f){a.x - b.x, a.y - b.y, a.z - b.z};
}

static Vector3f cross(Vector3f a, Vector3f b) {
    return (Vector3f){a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z,
                      a.x * b.y - a.y * b.x};
}

// The direction a facet faces, its length twice the facet's area. Not
// normalised on purpose: added up at a shared vertex, that weights each
// facet by how much surface it actually contributes, so one big face is not
// outvoted by a cluster of slivers.
static Vector3f facet_normal(const Model *model, const Face *face) {
    Vector3f a = model->vertices[face->edges[0].positionIndex];
    Vector3f b = model->vertices[face->edges[1].positionIndex];
    Vector3f c = model->vertices[face->edges[2].positionIndex];
    return cross(subtract(b, a), subtract(c, a));
}

// One normal per vertex: every facet adds its own to each of its three
// corners, then each corner is made unit length. A vertex no face mentions,
// or one whose faces cancel out exactly, keeps a zero normal; lighting reads
// that as facing away, which is the safe answer for a vertex with no
// surface to speak of.
static bool compute_normals(Model *model) {
    if (model->verticesSize == 0)
        return true;

    model->normals = calloc((size_t)model->verticesSize, sizeof(Vector3f));
    if (model->normals == NULL)
        return false;

    for (int index = 0; index < model->facesSize; index++) {
        Vector3f normal = facet_normal(model, &model->faces[index]);
        for (int corner = 0; corner < 3; corner++) {
            Vector3f *at =
                &model
                     ->normals[model->faces[index].edges[corner].positionIndex];
            at->x += normal.x;
            at->y += normal.y;
            at->z += normal.z;
        }
    }

    for (int index = 0; index < model->verticesSize; index++) {
        Vector3f n = model->normals[index];
        float length = sqrtf(n.x * n.x + n.y * n.y + n.z * n.z);
        if (length <= 0.0f)
            continue;
        model->normals[index].x = n.x / length;
        model->normals[index].y = n.y / length;
        model->normals[index].z = n.z / length;
    }
    return true;
}

bool Model_ParseWavefrontObj(const char *filepath, Model *outModel) {
    *outModel = (Model){0};
    Model model = {0};
    size_t bufferSize;
    char *buffer = read_entire_file(filepath, &bufferSize);
    if (buffer == NULL) {
        fprintf(stderr, "ERROR: Couldn't open file %s\n", filepath);
        return false;
    }

    // Line endings become '\0', so each line is its own C string and number
    // parsing can't run on into the next line. "\r\n" leaves an empty line
    // in between, which is skipped like any other.
    for (size_t position = 0; position < bufferSize; position++) {
        if (buffer[position] == '\n' || buffer[position] == '\r') {
            buffer[position] = '\0';
        }
    }
    const char *bufferEnd = buffer + bufferSize;

    // Pass 1: count vertices and triangles so both arrays are allocated once,
    // at their exact size.
    int vertexCount = 0;
    int triangleCount = 0;
    for (const char *line = buffer; line < bufferEnd;
         line += strlen(line) + 1) {
        if (is_vertex_line(line)) {
            vertexCount++;
        } else if (is_face_line(line)) {
            int cornerCount = count_face_corners(line + 2);
            if (cornerCount < 3) {
                fprintf(stderr,
                        "ERROR: %s: face with fewer than 3 corners: %s\n",
                        filepath, line);
                free(buffer);
                return false;
            }
            triangleCount += cornerCount - 2;
        }
    }

    if (triangleCount == 0) {
        fprintf(stderr, "ERROR: %s has no faces\n", filepath);
        free(buffer);
        return false;
    }

    model.vertices = malloc(sizeof(Vector3f) * vertexCount);
    model.faces = malloc(sizeof(Face) * triangleCount);
    if (model.vertices == NULL || model.faces == NULL) {
        fprintf(stderr, "ERROR: Out of memory loading %s\n", filepath);
        free(buffer);
        Model_Destroy(&model);
        return false;
    }

    // Pass 2: fill the arrays. A face "a b c d" becomes the fan (a, b, c),
    // (a, c, d), which is correct for the convex polygons OBJ files use.
    for (const char *line = buffer; line < bufferEnd;
         line += strlen(line) + 1) {
        if (is_vertex_line(line)) {
            if (!parse_vertex_position(line + 2,
                                       &model.vertices[model.verticesSize])) {
                fprintf(stderr, "ERROR: %s: bad vertex: %s\n", filepath, line);
                free(buffer);
                Model_Destroy(&model);
                return false;
            }
            model.verticesSize++;
        } else if (is_face_line(line)) {
            const char *cursor = line + 2;
            int fanFirstCorner, previousCorner, currentCorner;
            bool parsedOk =
                parse_face_corner(&cursor, model.verticesSize,
                                  &fanFirstCorner) &&
                parse_face_corner(&cursor, model.verticesSize, &previousCorner);
            while (parsedOk && *skip_whitespace(cursor) != '\0') {
                parsedOk = parse_face_corner(&cursor, model.verticesSize,
                                             &currentCorner);
                if (parsedOk) {
                    model.faces[model.facesSize++] =
                        (Face){.edges = {
                                   {.positionIndex = fanFirstCorner},
                                   {.positionIndex = previousCorner},
                                   {.positionIndex = currentCorner},
                               }};
                    previousCorner = currentCorner;
                }
            }
            if (!parsedOk) {
                fprintf(stderr, "ERROR: %s: bad face: %s\n", filepath, line);
                free(buffer);
                Model_Destroy(&model);
                return false;
            }
        }
    }

    free(buffer);

    if (!compute_normals(&model)) {
        fprintf(stderr, "ERROR: %s: out of memory for normals\n", filepath);
        Model_Destroy(&model);
        return false;
    }

    *outModel = model;
    return true;
}

void Model_FitToUnitBox(Model *model) {
    assert(model != NULL && model->vertices != NULL && model->verticesSize > 0);

    Vector3f lowest = model->vertices[0], highest = model->vertices[0];
    for (int index = 1; index < model->verticesSize; index++) {
        Vector3f v = model->vertices[index];
        lowest.x = fminf(lowest.x, v.x);
        lowest.y = fminf(lowest.y, v.y);
        lowest.z = fminf(lowest.z, v.z);
        highest.x = fmaxf(highest.x, v.x);
        highest.y = fmaxf(highest.y, v.y);
        highest.z = fmaxf(highest.z, v.z);
    }

    float longestSide =
        fmaxf(highest.x - lowest.x,
              fmaxf(highest.y - lowest.y, highest.z - lowest.z));
    if (longestSide <= 0)
        return;

    float scale = 2.0f / longestSide;
    Vector3f centre = {(lowest.x + highest.x) / 2, (lowest.y + highest.y) / 2,
                       (lowest.z + highest.z) / 2};
    for (int index = 0; index < model->verticesSize; index++) {
        model->vertices[index].x =
            (model->vertices[index].x - centre.x) * scale;
        model->vertices[index].y =
            (model->vertices[index].y - centre.y) * scale;
        model->vertices[index].z =
            (model->vertices[index].z - centre.z) * scale;
    }
}

void Model_Destroy(Model *model) {
    free(model->vertices);
    free(model->normals);
    free(model->faces);
    *model = (Model){0};
}
