/*
 * game.c -- the game. Right now: a test screen and a cube you can rotate.
 */
#include <math.h>
#include "console.h"

/* ---- Palette layout -------------------------------------------------------
 * We decide what each color index means. Keeping it organized now saves
 * pain later, and lets us do tricks like flashing the whole screen red during
 * a magnetar flare just by rewriting a few palette entries.
 *   0        black
 *   1..63    a dim green phosphor ramp (dark -> bright), our instrument color
 *   64..127  an amber ramp, for warnings
 *   255      pure white
 */
#define COL_BLACK  0
#define COL_GREEN(n) (1 + (n))      /* n = 0..62 */
#define COL_AMBER(n) (64 + (n))     /* n = 0..63 */
#define COL_WHITE  255


static void build_palette(void)
{
    palette[COL_BLACK] = 0x000000;
    for (int i = 0; i < 63; i++) {
        int g = 20 + i * 235 / 62;
        palette[COL_GREEN(i)] = (uint32_t)((g / 6) << 16 | g << 8 | (g / 4));
    }
    for (int i = 0; i < 64; i++) {
        int a = 20 + i * 235 / 63;
        palette[COL_AMBER(i)] = (uint32_t)(a << 16 | (a * 3 / 5) << 8 | (a / 8));
    }
    palette[COL_WHITE] = 0xFFFFFF;
}


/*------ Fixed-point math ----------------------------------------------------*/
#define FIX_SHIFT 8
#define FIX_SCALE (1 << FIX_SHIFT)

typedef uint32_t angle;  /* 2^32 = one full turn; MUST be unsigned so it wraps */

#define DEG(d) ((angle)((d) / 360.0 * 4294967296.0))  /* degrees -> angle, at compile time */
#define FIX(n) ((fix)((n) * FIX_SCALE))

typedef int32_t fix;  /* 24.8 fixed point */                               
static fix fix_mul(fix a, fix b)
{
    return (int32_t)(((int64_t)a * b) >> FIX_SHIFT);
}

static fix sin_table[1024];  /* sin over one full turn, in 24.8 fixed point */
static fix fix_sin(angle a)  /* top 10 bits of the angle index the table */
{
    return sin_table[a >> 22];
}
static fix fix_cos(angle a)  /* sin, a quarter turn (2^30) ahead */
{
    return sin_table[(a + (1u << 30)) >> 22];
}

/*matrix*/
typedef struct { fix m[3][3]; } Mat3;  /* m[row][col] */

static Mat3 mat_rotation (angle ax, angle ay)
{
    fix cx = fix_cos(ax), sx = fix_sin(ax);
    fix cy = fix_cos(ay), sy = fix_sin(ay);
    Mat3 r;
    r.m[0][0] = cy;               r.m[0][1] = 0;       r.m[0][2] = sy;
    r.m[1][0] = fix_mul(sx, sy);  r.m[1][1] = cx;      r.m[1][2] = -fix_mul(sx, cy);
    r.m[2][0] = -fix_mul(cx, sy); r.m[2][1] = sx;      r.m[2][2] = fix_mul(cx, cy);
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

/* ---- The cube -------------------------------------------------------------
 * 8 corners in 3D, centered on the origin, and 12 edges joining them.
 * Coordinates are in "world units"; the cube is 2 units on each side. */
typedef struct { fix x, y, z; } Vec3;

static const Vec3 cube_verts[8] = {
    {FIX(-1),FIX(-1),FIX(-1)}, {FIX(1),FIX(-1),FIX(-1)}, {FIX(1), FIX(1),FIX(-1)}, {FIX(-1), FIX(1),FIX(-1)},
    {FIX(-1),FIX(-1),FIX(1)}, {FIX(1),FIX(-1),FIX(1)}, {FIX(1), FIX(1),FIX(1)}, {FIX(-1),FIX(1),FIX(1)},
};
static const int cube_edges[12][2] = {
    {0,1},{1,2},{2,3},{3,0},   /* back face  */
    {4,5},{5,6},{6,7},{7,4},   /* front face */
    {0,4},{1,5},{2,6},{3,7},   /* connectors */
};

static angle angle_x = DEG(22.9);   /* tilt up/down    */
static angle angle_y = DEG(34.4);   /* spin left/right */
static int   auto_spin = 1;
static int   a_was_down = 0;

/* ===========================================================================
 * EXERCISE 2a: rotate a point.
 *
 * Rotate v around the Y axis by angle_y (spins it left/right), THEN around
 * the X axis by angle_x (tilts it up/down). Return the rotated point.
 *
 * You need sinf() and cosf(). For a rotation around Y, only x and z change;
 * y stays the same. Around X, only y and z change. Work out the formulas on
 * paper first: rotate the point (1,0) by 90 degrees in 2D and check you get
 * (0,1). That 2D rotation is all a 3D rotation around one axis is.
 * =========================================================================== */
static Vec3 rotate(Vec3 v)
{
    //Rotate Y
    fix cy = fix_cos(angle_y);
    fix sy = fix_sin(angle_y);

    fix x1 = fix_mul(v.x, cy) + fix_mul(v.z, sy);
    fix y1 = v.y;
    fix z1 = fix_mul(-v.x, sy) + fix_mul(v.z, cy);

    //Rotate X
    fix cx = fix_cos(angle_x);
    fix sx = fix_sin(angle_x);

    fix new_x = x1;
    fix new_y = fix_mul(y1, cx) - fix_mul(z1, sx);
    fix new_z = fix_mul(y1, sx) + fix_mul(z1, cx);

    Vec3 r = { .x = new_x, .y = new_y, .z = new_z };

    return r;
}

/* ===========================================================================
 * EXERCISE 2b: project a 3D point onto the 2D screen.
 *
 * The camera sits at the origin looking down +Z. Before projecting, push
 * the cube away from the camera by adding CAMERA_DIST to z, or it would be
 * wrapped around your head.
 *
 * Perspective is one idea: things twice as far away look half as big.
 * So screen position = (x / z, y / z), scaled up by a "focal length" and
 * shifted so (0,0) lands in the middle of the screen. Remember that on screen
 * y grows DOWNWARD, while in our world y grows UPWARD.
 *
 * Write the result into *sx, *sy.
 * Try changing FOCAL afterwards and watch what happens to the perspective.
 * =========================================================================== */
#define CAMERA_DIST FIX(5)
#define FOCAL       320

static void project(Vec3 v, int *sx, int *sy)
{
    fix z = v.z + CAMERA_DIST;

    *sx = v.x * FOCAL / z + SCREEN_W / 2;
    *sy = -v.y * FOCAL / z + SCREEN_H / 2;
}

/* ---- Game hooks ---------------------------------------------------------- */

void game_init(void)
{
    build_palette();
    for (int i = 0; i < 1024; i++)
        sin_table[i] = (fix)lroundf(sinf((float)i * 6.2831853f / 1024.0f) * FIX_SCALE);

}

void game_tick(uint32_t input)
{
    const angle speed = DEG(1.72);   /* per tick, while a key is held */

    if (input & BTN_LEFT)  angle_y -= speed;
    if (input & BTN_RIGHT) angle_y += speed;
    if (input & BTN_UP)    angle_x -= speed;
    if (input & BTN_DOWN)  angle_x += speed;

    /* Z toggles auto-spin. Only act on the moment it's PRESSED, not held. */
    int a_down = (input & BTN_A) != 0;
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
    for (int x = 0; x < 63 * 2; x++)
        for (int y = SCREEN_H - 6; y < SCREEN_H; y++) {
            gfx_pixel(4 + x,       y, (uint8_t)COL_GREEN(x / 2));
            gfx_pixel(4 + 130 + x, y, (uint8_t)COL_AMBER(x / 2));
        }
}

void game_draw(void)
{
    gfx_clear(COL_BLACK);
    draw_test_pattern();

	Mat3 rot = mat_rotation(angle_x, angle_y);

    /* Transform all 8 corners once, then draw the 12 edges between them. */
    int sx[8], sy[8];
    for (int i = 0; i < 8; i++)
        project(mat_apply(&rot, cube_verts[i]), &sx[i], &sy[i]);

    for (int e = 0; e < 12; e++) {
        int a = cube_edges[e][0], b = cube_edges[e][1];
        gfx_line(sx[a], sy[a], sx[b], sy[b], COL_GREEN(60));
    }
}
