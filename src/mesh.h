#ifndef MESH_H
#define MESH_H

#include "fixed.h"
#include "console.h"

#define MAX_MESH_VERTS 4096
#define TEXELS_PER_UNIT 32
#define MAX_MESH_TEXTURES 8


typedef struct { fix x, y, z; } Vec3;
typedef struct { fix m[3][3]; } Mat3;   /* m[row][col] */

static inline fix vec_dot(Vec3 a, Vec3 b)
{
    return fix_mul(a.x, b.x) + fix_mul(a.y, b.y) + fix_mul(a.z, b.z);
}

static inline Vec3 vec_add(Vec3 a, Vec3 b)
{
    Vec3 r;
    r.x = a.x + b.x;
    r.y = a.y + b.y;
    r.z = a.z + b.z;
    return r;
}

static inline Vec3 vec_sub(Vec3 a, Vec3 b)
{
    Vec3 r;
    r.x = a.x - b.x;
    r.y = a.y - b.y;
    r.z = a.z - b.z;
    return r;
}

typedef struct {
    const Vec3* verts; int vert_count;
    const int (*tris)[3]; int tri_count; //a pointer to rows of 3 ints
    Vec3* normals;
    int (*uvs)[3][2];
    const Texture* textures[MAX_MESH_TEXTURES];
    uint8_t* tri_tex;
} Mesh;

void mesh_build_normals(Mesh* m);
void mesh_build_uvs(Mesh* m);
const Texture* tex_get(const char* name);
bool mdl_load(Mesh* m, const char* name);

#endif