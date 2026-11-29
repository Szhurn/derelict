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

typedef int32_t fix;  /* 24.8 fixed point */
static fix fix_mul(fix a, fix b)
{
    return (int32_t)(((int64_t)a * b) >> FIX_SHIFT);
}

static fix sin_table[1024];  /* 1024 samples of sin() from 0..2pi */
static fix fix_sin(int angle)  /* any angle; 1024 units = one full turn */
{
    return sin_table[angle & 1023];
}
static fix fix_cos(int angle)  /* angle = 0..1023 */
{
    return sin_table[(angle + 256) & 1023];
}

/* ---- The cube -------------------------------------------------------------
 * 8 corners in 3D, centered on the origin, and 12 edges joining them.
 * Coordinates are in "world units"; the cube is 2 units on each side. */
typedef struct { float x, y, z; } Vec3;

static const Vec3 cube_verts[8] = {
    {-1,-1,-1}, { 1,-1,-1}, { 1, 1,-1}, {-1, 1,-1},
    {-1,-1, 1}, { 1,-1, 1}, { 1, 1, 1}, {-1, 1, 1},
};
static const int cube_edges[12][2] = {
    {0,1},{1,2},{2,3},{3,0},   /* back face  */
    {4,5},{5,6},{6,7},{7,4},   /* front face */
    {0,4},{1,5},{2,6},{3,7},   /* connectors */
};

static float angle_x = 0.4f;   /* radians: tilt up/down    */
static float angle_y = 0.6f;   /* radians: spin left/right */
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
    float cy = cosf(angle_y);
    float sy = sinf(angle_y);

    float x1 = v.x * cy + v.z * sy;
    float y1 = v.y;
    float z1 = -v.x * sy + v.z * cy;

    //Rotate X
    float cx = cosf(angle_x);
    float sx = sinf(angle_x);

    float new_x = x1;
    float new_y = y1 * cx - z1 * sx;
    float new_z = y1 * sx + z1 * cx;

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
#define CAMERA_DIST 5.0f
#define FOCAL       320.0f

static void project(Vec3 v, int *sx, int *sy)
{
    float z = v.z + CAMERA_DIST;

    *sx = (int)((v.x / z) * FOCAL + SCREEN_W / 2);
    *sy = (int)(-(v.y / z) * FOCAL + SCREEN_H / 2);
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
    const float speed = 0.03f;   /* radians per tick */

    if (input & BTN_LEFT)  angle_y -= speed;
    if (input & BTN_RIGHT) angle_y += speed;
    if (input & BTN_UP)    angle_x -= speed;
    if (input & BTN_DOWN)  angle_x += speed;

    /* Z toggles auto-spin. Only act on the moment it's PRESSED, not held. */
    int a_down = (input & BTN_A) != 0;
    if (a_down && !a_was_down) auto_spin = !auto_spin;
    a_was_down = a_down;

    if (auto_spin) angle_y += 0.01f;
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

    /* Transform all 8 corners once, then draw the 12 edges between them. */
    int sx[8], sy[8];
    for (int i = 0; i < 8; i++)
        project(rotate(cube_verts[i]), &sx[i], &sy[i]);

    for (int e = 0; e < 12; e++) {
        int a = cube_edges[e][0], b = cube_edges[e][1];
        gfx_line(sx[a], sy[a], sx[b], sy[b], COL_GREEN(60));
    }
}
