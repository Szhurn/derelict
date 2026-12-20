/*
 * game.c -- the game: currently a fixed-point 3D test scene.
 */
#include <math.h>
#include <stdbool.h>
#include "console.h"

/* ---- Palette ----------------------------------------------------------------
 * We decide what each color index means. Keeping it organized now saves
 * pain later, and lets us do tricks like flashing the whole screen red during
 * a magnetar flare just by rewriting a few palette entries.
 *   0        black
 *   1..63    a dim green phosphor ramp (dark -> bright), our instrument color
 *   64..127  an amber ramp, for warnings
 *   255      pure white
 */
#define COL_BLACK       0
#define RAMP_STEPS      128
#define COL_RAMP(n)     (1 + (n))
#define COL_AMBER(n)    (129 + (n))    /* n = 0..63 */
#define COL_GREEN(n)    (193 + (n))     /* n = 0..61 */
#define COL_WHITE       255

static void build_palette(void)
{
    palette[COL_BLACK] = 0x000000;

    for (int i = 0; i < RAMP_STEPS; i++) {
        int r = 150 * i / 127;
        int g = 175 * i / 127;
        int b = 210 * i / 127;

        palette[COL_RAMP(i)] = (uint32_t)(r << 16 | g << 8 | b);
    }
    for (int i = 0; i < 64; i++) {
        int a = 20 + i * 235 / 63;
        palette[COL_AMBER(i)] = (uint32_t)(a << 16 | (a * 3 / 5) << 8 | (a / 8));
    }
    for (int i = 0; i < 62; i++) {
        int g = 20 + i * 235 / 61;
        palette[COL_GREEN(i)] = (uint32_t)((g / 6) << 16 | g << 8 | (g / 4));
    }
    palette[COL_WHITE] = 0xFFFFFF;
}

/* ---- Fixed-point math -------------------------------------------------------
 * fix:   24.8 fixed point, so FIX(1) = 256 means 1.0
 * angle: 2^32 = one full turn
 */
#define FIX_SHIFT  8
#define FIX_SCALE  (1 << FIX_SHIFT)

typedef int32_t  fix;     /* 24.8 fixed point */
typedef uint32_t angle;   /* 2^32 = one full turn; MUST be unsigned so it wraps */

#define FIX(n)  ((fix)((n) * FIX_SCALE))                     /* number  -> fix   */
#define DEG(d)  ((angle)((d) / 360.0 * 4294967296.0))        /* degrees -> angle */


static fix fix_mul(fix a, fix b)
{
    return (int32_t)(((int64_t)a * b) >> FIX_SHIFT);
}

static fix sin_table[1024];   /* sin over one full turn, in 24.8 fixed point */

static fix fix_sin(angle a)   /* top 10 bits of the angle index the table */
{
    return sin_table[a >> 22];
}

static fix fix_cos(angle a)   /* sin, a quarter turn (2^30) ahead */
{
    return sin_table[(a + (1u << 30)) >> 22];
}

/* ---- 3D math ---------------------------------------------------------------- */
typedef struct { fix x, y, z; } Vec3;
typedef struct { fix m[3][3]; } Mat3;   /* m[row][col] */



/* Rotate around Y by ay, then around X by ax. */
static Mat3 mat_rotation(angle ax, angle ay)
{
    fix cx = fix_cos(ax), sx = fix_sin(ax);
    fix cy = fix_cos(ay), sy = fix_sin(ay);
    Mat3 r;

    r.m[0][0] =  cy;               r.m[0][1] = 0;    r.m[0][2] =  sy;
    r.m[1][0] =  fix_mul(sx, sy);  r.m[1][1] = cx;   r.m[1][2] = -fix_mul(sx, cy);
    r.m[2][0] = -fix_mul(cx, sy);  r.m[2][1] = sx;   r.m[2][2] =  fix_mul(cx, cy);
    return r;
}

static Vec3 mat_apply(const Mat3 *m, Vec3 v)
{
    Vec3 r;
    r.x = fix_mul(m->m[0][0], v.x) + fix_mul(m->m[0][1], v.y) + fix_mul(m->m[0][2], v.z);
    r.y = fix_mul(m->m[1][0], v.x) + fix_mul(m->m[1][1], v.y) + fix_mul(m->m[1][2], v.z);
    r.z = fix_mul(m->m[2][0], v.x) + fix_mul(m->m[2][1], v.y) + fix_mul(m->m[2][2], v.z);
    return r;
}

static fix vec_dot(Vec3 a, Vec3 b)
{
    return fix_mul(a.x, b.x) + fix_mul(a.y, b.y) + fix_mul(a.z, b.z);
}

static Vec3 vec_add(Vec3 a, Vec3 b)
{
    Vec3 r;
    r.x = a.x + b.x;
    r.y = a.y + b.y;
    r.z = a.z + b.z;
    return r;
}

static Vec3 vec_sub(Vec3 a, Vec3 b)
{
    Vec3 r;
    r.x = a.x - b.x;
    r.y = a.y - b.y;
    r.z = a.z - b.z;
    return r;
}

static uint32_t isqrt64(uint64_t n) {
    uint32_t r = 0;

    for (int bit = 31; bit >= 0; bit--) {
        uint32_t c = r | (1u << bit);
        if ((uint64_t)c * c <= n) {
            r = c;
        }
    }
    return r;
}


/* ---- Meshes ---------------------------------------------------------------- */
#define MAX_MESH_VERTS 256

typedef struct {
    const Vec3* verts; int vert_count;
    const int (*tris)[3]; int tri_count; //a pointer to rows of 3 ints
    Vec3* normals;
} Mesh;

Vec3 vec_cross(Vec3 a, Vec3 b) {
    Vec3 result;

    result.x = fix_mul(a.y, b.z) - fix_mul(a.z, b.y);
    result.y = fix_mul(a.z, b.x) - fix_mul(a.x, b.z);
    result.z = fix_mul(a.x, b.y) - fix_mul(a.y, b.x);

    return result;
}

static void mesh_build_normals(Mesh* m) {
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

/* ---- Camera and projection ------------------------------------------------- */
#define FOCAL  480         /* focal length in pixels: bigger = narrower view */
#define NEAR   FIX(0.1)    /* nothing closer than this to the camera is drawn */

static Vec3  cam_pos   = { 0, 0, 0 };
static angle cam_yaw   = 0;   /* turn left/right; increasing turns right */
static angle cam_pitch = 0;   /* look up/down */

#define MOUSE_SENS DEG(0.1)

/* Perspective projection: view-space point -> screen pixel.
 * Multiply before dividing to keep precision. v.z must be >= NEAR. */
static void project(Vec3 v, int *sx, int *sy)
{
    *sx =  v.x * FOCAL / v.z + SCREEN_W / 2;
    *sy = -v.y * FOCAL / v.z + SCREEN_H / 2;
}




/* ---- The cube ----------------------------------------------------------------
 * 8 corners, 2 units on each side, centered on its own origin.
 * 12 triangles, 2 per face, wound clockwise on screen when facing the camera.
 */
static const Vec3 cube_verts[8] = {
    { FIX(-1), FIX(-1), FIX(-1) }, { FIX( 1), FIX(-1), FIX(-1) },
    { FIX( 1), FIX( 1), FIX(-1) }, { FIX(-1), FIX( 1), FIX(-1) },
    { FIX(-1), FIX(-1), FIX( 1) }, { FIX( 1), FIX(-1), FIX( 1) },
    { FIX( 1), FIX( 1), FIX( 1) }, { FIX(-1), FIX( 1), FIX( 1) },
};

static const int cube_tris[12][3] = {
    { 0, 2, 1 }, { 0, 3, 2 },   /* back   (z-) */
    { 4, 5, 6 }, { 4, 6, 7 },   /* front  (z+) */
    { 0, 7, 3 }, { 0, 4, 7 },   /* left   (x-) */
    { 1, 2, 6 }, { 1, 6, 5 },   /* right  (x+) */
    { 3, 6, 2 }, { 3, 7, 6 },   /* top    (y+) */
    { 0, 1, 5 }, { 0, 5, 4 },   /* bottom (y-) */
};

/* One normal per triangle, same order as cube_tris. */
static Vec3 cube_normals[12];

static Mesh cube_mesh = { cube_verts, 8, cube_tris, 12, cube_normals };

static Vec3  cube_pos   = { 0, 0, FIX(1) };
static Vec3  cube2_pos   = { FIX(1.5), FIX(0.5), FIX(-1) };
static angle angle_x    = DEG(22.9);   /* cube tilt */
static angle angle_y    = DEG(34.4);   /* cube spin */
static int   auto_spin  = 1;
static int   a_was_down = 0;

/* ---- Room ----------------------------------------------------------------*/
#define ROOM_X 4            //half width, -4 to 4
#define ROOM_Z 2            //same
#define ROOM_Y_LO (-1.2)    //floor
#define ROOM_Y_HI 1.2       //celings
#define PLAYER_RADIUS FIX(0.3)

static const Vec3 room_verts[8] = {
    { FIX(-ROOM_X), FIX(ROOM_Y_LO), FIX(-ROOM_Z) }, { FIX( ROOM_X), FIX(ROOM_Y_LO), FIX(-ROOM_Z) },
    { FIX( ROOM_X), FIX(ROOM_Y_HI), FIX(-ROOM_Z) }, { FIX(-ROOM_X), FIX(ROOM_Y_HI), FIX(-ROOM_Z) },
    { FIX(-ROOM_X), FIX(ROOM_Y_LO), FIX( ROOM_Z) }, { FIX( ROOM_X), FIX(ROOM_Y_LO), FIX( ROOM_Z) },
    { FIX( ROOM_X), FIX(ROOM_Y_HI), FIX( ROOM_Z) }, { FIX(-ROOM_X), FIX(ROOM_Y_HI), FIX( ROOM_Z) },
};

static const int room_tris[12][3] = {
    { 0, 1, 2 }, { 0, 2, 3 },   /* back   (z-) */
    { 4, 6, 5 }, { 4, 7, 6 },   /* front  (z+) */
    { 0, 3, 7 }, { 0, 7, 4 },   /* left   (x-) */
    { 1, 6, 2 }, { 1, 5, 6 },   /* right  (x+) */
    { 3, 2, 6 }, { 3, 6, 7 },   /* top    (y+) */
    { 0, 5, 1 }, { 0, 4, 5 },   /* bottom (y-) */
};

static Vec3 room_normals[12];
static Mesh room_mesh = { room_verts, 8, room_tris, 12, room_normals };


/* Clip a view-space triangle against z = NEAR.
 * Writes 0, 3 or 4 points to out[], in order. Returns how many. */
static int clip_near(const Vec3 in[3], Vec3 out[4]) {

    int count = 0;

    for (int i = 0; i < 3; i++) {
        Vec3 cur = in[i];
        Vec3 next = in[(i + 1) % 3];

        bool cur_in = cur.z >= NEAR;
        bool next_in = next.z >= NEAR;

        if (cur_in) {
            out[count++] = cur;
        }

        if (cur_in != next_in) {
            Vec3 pin = cur_in ? cur : next;   /* the corner in front  */
            Vec3 pout = cur_in ? next : cur;    /* the corner behind    */
            int32_t dz = pin.z - pout.z;
            int32_t t_num = pin.z - NEAR;

            Vec3 intersection;

            intersection.x = pin.x +
                (int32_t)(((int64_t)(pout.x - pin.x) * t_num) / dz);

            intersection.y = pin.y +
                (int32_t)(((int64_t)(pout.y - pin.y) * t_num) / dz);

            intersection.z = NEAR;

            out[count++] = intersection;
        }
    }

    return count;
}

static int lamp(Vec3 n, Vec3 p)
{
    Vec3 dir = {
        -p.x,
        -p.y,
        -p.z
    };
    uint64_t len_sq =
        (int64_t)dir.x * dir.x +
        (int64_t)dir.y * dir.y +
        (int64_t)dir.z * dir.z;

    uint32_t length = isqrt64(len_sq);
    fix dp = 0;
    if (length != 0) {
        int64_t dot =
            (int64_t)n.x * dir.x +
            (int64_t)n.y * dir.y +
            (int64_t)n.z * dir.z;
        dp = (fix)(dot / length);
    }
    if (dp < 0) dp = 0;
    return dp;
}


/* ---- Game hooks ------------------------------------------------------------ */

void game_init(void)
{
    build_palette();
    for (int i = 0; i < 1024; i++) {
        sin_table[i] = (fix)lroundf(sinf((float)i * 6.2831853f / 1024.0f) * FIX_SCALE);
    }
    gfx_init();
    mesh_build_normals(&cube_mesh);
    mesh_build_normals(&room_mesh);
}

void game_tick(const Input *in)
{
    const fix   walk = FIX(0.05);   /* per tick, while a key is held */

    cam_yaw += (angle)((int64_t)in->look_dx * MOUSE_SENS);

    int64_t p = (int32_t)cam_pitch;
    p += (int64_t)in->look_dy * MOUSE_SENS;
    if (p > (int64_t)DEG(89)) p = (int64_t)DEG(89);
    if (p < -(int64_t)DEG(89)) p = -(int64_t)DEG(89);
    cam_pitch = (angle)p;

    if (in->buttons & BTN_STRAFE_L) {
        cam_pos.x -= fix_mul(fix_cos(cam_yaw), walk);
        cam_pos.z += fix_mul(fix_sin(cam_yaw), walk);
    }
    if (in->buttons & BTN_STRAFE_R) {
        cam_pos.x += fix_mul(fix_cos(cam_yaw), walk);
        cam_pos.z -= fix_mul(fix_sin(cam_yaw), walk);
    }

    /* Forward is (sin yaw, 0, cos yaw): at yaw 0 the camera looks down +z. */
    if (in->buttons & BTN_FORWARD) {
        cam_pos.x += fix_mul(fix_sin(cam_yaw), walk);
        cam_pos.z += fix_mul(fix_cos(cam_yaw), walk);
    }
    if (in->buttons & BTN_BACK) {
        cam_pos.x -= fix_mul(fix_sin(cam_yaw), walk);
        cam_pos.z -= fix_mul(fix_cos(cam_yaw), walk);
    }

    if (cam_pos.x > FIX(ROOM_X) - PLAYER_RADIUS) cam_pos.x = FIX(ROOM_X) - PLAYER_RADIUS;
    if (cam_pos.x < -FIX(ROOM_X) + PLAYER_RADIUS) cam_pos.x = -FIX(ROOM_X) + PLAYER_RADIUS;
    if (cam_pos.z > FIX(ROOM_Z) - PLAYER_RADIUS) cam_pos.z = FIX(ROOM_Z) - PLAYER_RADIUS;
    if (cam_pos.z < -FIX(ROOM_Z) + PLAYER_RADIUS) cam_pos.z = -FIX(ROOM_Z) + PLAYER_RADIUS;

    /* Z toggles auto-spin. Only act on the moment it's PRESSED, not held. */
    int a_down = (in->buttons & BTN_A) != 0;
    if (a_down && !a_was_down) auto_spin = !auto_spin;
    a_was_down = a_down;

    if (auto_spin) angle_y += DEG(0.57);
}

static void draw_test_pattern(void)
{
    /* Starburst for testing gfx_line: 16 lines out from one center point. */
    const int cx = 40, cy = 40, r = 32;
    for (int i = 0; i < 16; i++) {
        float a = (float)i * 6.2831853f / 16.0f;
        int x = cx + (int)lroundf(cosf(a) * r);
        int y = cy + (int)lroundf(sinf(a) * r);
        gfx_line(cx, cy, x, y, COL_AMBER(50));
    }

    /* Palette strip along the bottom so you can see the color ramps. */
    for (int x = 0; x < 62 * 2; x++)
        for (int y = SCREEN_H - 6; y < SCREEN_H; y++) {
            gfx_pixel(4 + x,       y, (uint8_t)COL_GREEN(x / 2));
            gfx_pixel(4 + 130 + x, y, (uint8_t)COL_AMBER(x / 2));
        }
}

static void draw_mesh(const Mesh *m, Vec3 pos, const Mat3* rot, const Mat3* view) {

    Vec3 vv[MAX_MESH_VERTS];

    for (int i = 0; i < m->vert_count; i++) {
        Vec3 p = mat_apply(rot, m->verts[i]);   /* spin the cube     */
        p = vec_add(p, pos);                    /* place it in world */
        p = vec_sub(p, cam_pos);                /* camera to origin  */
        vv[i] = mat_apply(view, p);             /* undo camera turn  */
    }

    for (int t = 0; t < m->tri_count; t++) {

        Vec3 in[3] = { vv[m->tris[t][0]], vv[m->tris[t][1]], vv[m->tris[t][2]] };

        /* Lamp at eye: brightness from how directly the face points towards camera */
        Vec3 n = mat_apply(rot, m->normals[t]);
        n = mat_apply(view, n);
        uint8_t base = COL_RAMP(0);
        Vec3 out[4];
        int  count = clip_near(in, out);
        if (count == 0) continue;

        int lit[4];
        for (int k = 0; k < count; k++) {
            Vec3 dir = {
                -out[k].x,
                -out[k].y,
                -out[k].z
            };

            uint64_t len_sq =
                (int64_t)dir.x * dir.x +
                (int64_t)dir.y * dir.y +
                (int64_t)dir.z * dir.z;
            uint32_t length = isqrt64(len_sq);
            int dp = 0;
            if (length != 0) {
                int64_t dot =
                    (int64_t)n.x * dir.x +
                    (int64_t)n.y * dir.y +
                    (int64_t)n.z * dir.z;
                dp = (int)(dot / length);
            }
            lit[k] = lamp(n, out[k]);
        }
        int sx[4], sy[4], iz[4];

        for (int k = 0; k < count; k++) {
            project(out[k], &sx[k], &sy[k]);
            iz[k] = (1 << 24) / out[k].z;
        }

        gfx_triangle(sx[0], sy[0], sx[1], sy[1], sx[2], sy[2],
            iz[0], iz[1], iz[2], base, lit[0], lit[1], lit[2]);
        if (count == 4)
            gfx_triangle(sx[0], sy[0], sx[2], sy[2], sx[3], sy[3],
                iz[0], iz[2], iz[3], base, lit[0], lit[2], lit[3]);
    }
}

void game_draw(void)
{
    gfx_clear(COL_BLACK);
    gfx_clear_depth();
    draw_test_pattern();

    Mat3 rot  = mat_rotation(angle_x, angle_y);         /* the cube's own spin */
    Mat3 view = mat_rotation(-cam_pitch, -cam_yaw);     /* undo the camera     */
    Mat3 still = mat_rotation(0, 0);

    draw_mesh(&cube_mesh, cube_pos, &rot, &view);
    draw_mesh(&cube_mesh, cube2_pos, &rot, &view);

    draw_mesh(&room_mesh, (Vec3) { 0, 0, 0 }, & still, & view);
}
