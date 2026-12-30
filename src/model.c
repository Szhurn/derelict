#include <math.h>
#include <stdlib.h>
#include "mesh.h"
#include <string.h>
#include <stdint.h>

#define MAX_MODEL_TEXTURES 64

void mesh_build_normals(Mesh* m) {
    for (int t = 0; t < m->tri_count; t++) {
        int ia = m->tris[t][0];
        int ib = m->tris[t][1];
        int ic = m->tris[t][2];

        Vec3 a = m->verts[ia];
        Vec3 b = m->verts[ib];
        Vec3 c = m->verts[ic];

        Vec3 u = vec_sub(b, a);
        Vec3 v = vec_sub(c, a);

        int64_t nx = (int64_t)u.y * v.z - (int64_t)u.z * v.y;
        int64_t ny = (int64_t)u.z * v.x - (int64_t)u.x * v.z;
        int64_t nz = (int64_t)u.x * v.y - (int64_t)u.y * v.x;

        float fx = (float)nx, fy = (float)ny, fz = (float)nz;
        float length = sqrtf(fx * fx + fy * fy + fz * fz);

        if (length > 0.000001f) {
            m->normals[t].x = (fix)lroundf(nx / length * FIX_SCALE);
            m->normals[t].y = (fix)lroundf(ny / length * FIX_SCALE);
            m->normals[t].z = (fix)lroundf(nz / length * FIX_SCALE);
        }
        else {
            m->normals[t].x = 0;
            m->normals[t].y = 0;
            m->normals[t].z = 0;

        }

    }
}

void mesh_build_uvs(Mesh* m)
{
    for (int t = 0; t < m->tri_count; t++) {
        Vec3 n = m->normals[t];
        int ax = abs(n.x);
        int ay = abs(n.y);
        int az = abs(n.z);

        int sx = (n.x > 0) - (n.x < 0);
        int sz = (n.z > 0) - (n.z < 0);

        for (int k = 0; k < 3; k++) {
            Vec3 p = m->verts[m->tris[t][k]];
            int u, v;
            if (ax >= ay && ax >= az) {
                u = p.z * sx;
                v = -p.y;
            }
            else if (ay >= ax && ay >= az) {
                u = p.x;
                v = p.z;
            }
            else {
                u = p.x * -sz;
                v = -p.y;
            }
            m->uvs[t][k][0] = u * TEXELS_PER_UNIT;
            m->uvs[t][k][1] = v * TEXELS_PER_UNIT;

        }
    }
}

static uint32_t mesh_pool[256 * 1024];
static size_t mesh_used = 0;
static Texture model_textures[MAX_MODEL_TEXTURES];
static char model_texture_names[MAX_MODEL_TEXTURES][32];

static int model_tex_used = 0;

static void *mesh_alloc(size_t bytes) 
{
    if (bytes > SIZE_MAX - 3) return NULL;
    bytes = (bytes + 3) & ~(size_t)3;

    if (bytes > sizeof(mesh_pool) - mesh_used) return NULL;

    void *p = (uint8_t*)mesh_pool + mesh_used;
    mesh_used += bytes;

    return p;
}

static uint16_t rd16(const uint8_t* p) 
{
    return (uint16_t)(
        (uint16_t)p[0] | ((uint16_t)p[1] << 8)
        );
}

static int32_t rd32(const uint8_t *p) {
    uint32_t value =
        (uint32_t)p[0] |
        ((uint32_t)p[1] << 8) |
        ((uint32_t)p[2] << 16) |
        ((uint32_t)p[3] << 24);
    return (int32_t)value;
}
const Texture* tex_get(const char* name) {
    if (!name || strlen(name) > 31) {
        return gfx_checker();
    }
    for (int i = 0; i < model_tex_used; i++) {
        if (strcmp(model_texture_names[i], name) == 0) {
            return &model_textures[i];
        }
    }
    if (model_tex_used < MAX_MODEL_TEXTURES) {
        if (tex_load(&model_textures[model_tex_used], name)) {
            strcpy(model_texture_names[model_tex_used], name);
            const Texture* result = &model_textures[model_tex_used];
            model_tex_used++;
            return result;
        }
    }
    return gfx_checker();
}

bool mdl_load(Mesh* m, const char* name)
{
    size_t len = 0;
    uint8_t* f = plat_load_file(name, &len);
    if (!f) return false;

    if (len < 16 || memcmp(f, "DMDL", 4) != 0) {
        plat_free_file(f);
        return false;
    }
    uint16_t version    = rd16(f + 4);
    uint16_t nv         = rd16(f + 6);
    uint16_t nt         = rd16(f + 8);
    uint16_t nx         = rd16(f + 10);

    if (version != 1 || nv == 0 || nt == 0 || nx == 0 || nx > MAX_MESH_TEXTURES || nv > MAX_MESH_VERTS) {
        plat_free_file(f);
        return false;
    }
    
    size_t expected = 16 + (size_t)nx * 32 + (size_t)nv * 12 + (size_t)nt * 32;
    if (len != expected) {
        plat_free_file(f);
        return false;
    }

    const uint8_t *names = f + 16;
    const uint8_t *vp = names + nx * 32;
    const uint8_t *tp = vp + nv * 12;
    //VALIDATE
    for (int t = 0; t < nt; t++) {
        const uint8_t* p = tp + t * 32;
        uint16_t tex_idx = rd16(p + 6);
        if (tex_idx >= nx) {
            plat_free_file(f);
            return false;
        }
        for (int k = 0; k < 3; k++) {
            uint16_t idx = rd16(p + k * 2);
            if (idx >= nv) {
                plat_free_file(f);
                return false;
            }
        }
    }
    //ALLOC MESH ARR
    size_t pool_start = mesh_used;
    Vec3* verts = mesh_alloc(nv * sizeof(Vec3));
    int (*tris)[3] = mesh_alloc(nt * sizeof(int[3]));
    Vec3* normals = mesh_alloc(nt * sizeof(Vec3));
    int (*uvs)[3][2] = mesh_alloc(nt * sizeof(int[3][2]));
    uint8_t* tri_tex = mesh_alloc(nt * sizeof(uint8_t));

    if (!verts || !tris || !normals || !uvs || !tri_tex) {
        mesh_used = pool_start;
        plat_free_file(f);
        return false;
    }
    //LOAD
    const Texture* loaded_textures[MAX_MESH_TEXTURES];
    for (int i = 0; i < nx; i++) {
        char tex_name[32];
        memcpy(tex_name, names + i * 32, 32);
        tex_name[31] = '\0';
        loaded_textures[i] = tex_get(tex_name);
    }

    for (int i = 0; i < nv; i++) {
        const uint8_t* p = vp + i * 12;
        verts[i].x = rd32(p);
        verts[i].y = rd32(p + 4);
        verts[i].z = rd32(p + 8);
    }

    for (int t = 0; t < nt; t++) {
        const uint8_t *p = tp + t * 32;
        uint16_t tex_idx = rd16(p + 6);
        tri_tex[t] = (uint8_t)tex_idx;
        const Texture* tex = loaded_textures[tex_idx];
        for (int k = 0; k < 3; k++) {
            uint16_t idx = rd16(p + k * 2);
            tris[t][k] = idx;

            int32_t u = rd32(p + 8 + k * 8);
            int32_t v = rd32(p + 12 + k * 8);

            uvs[t][k][0] = (int)(((int64_t)u * tex->size) / 256);
            uvs[t][k][1] = (int)(((int64_t)v * tex->size) / 256);
        }
    }

    m->verts = verts;
    m->vert_count = nv;
    m->tris = tris;
    m->tri_count = nt;
    m->normals = normals;
    m->uvs = uvs;
    m->tri_tex = tri_tex;

    for (int i = 0; i < nx; i++) {
        m->textures[i] = loaded_textures[i];
    }
    mesh_build_normals(m);
    plat_free_file(f);
    return true;
}