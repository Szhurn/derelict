/*
 * gfx.c -- drawing primitives. Everything ends up as bytes in fb[][].
 */
#include <stdlib.h>
#include <string.h>
#include "console.h"
#include <math.h>

#define LAMP_RANGE 384 //FIX(1.5)
#define TEX_SIZE 64

static uint16_t shade_lut[1025];

static uint8_t tex[TEX_SIZE][TEX_SIZE];

static const uint8_t bayer[4][4] = {
    { 0,  8,   2, 10 },
    {12,  4,  14,  6 },
    { 3, 11,   1,  9 },
    {15,  7,  13,  5 }
};

void gfx_init(void)
{
    for (int i = 0; i <= 1024; i++) {
        float linear = (float)i / 1024.0f;
        shade_lut[i] = (uint16_t)lroundf(127.0f * 16.0f * powf(linear, 1.0f / 2.2f));
    }
    for (int y = 0; y < TEX_SIZE; y++) {
        for (int x = 0; x < TEX_SIZE; x++) {
            int checker = ((x / 8) + (y / 8)) & 1;
            tex[y][x] = checker ? 160 : 255;
        }
    }
}

void gfx_clear(uint8_t color)
{
    memset(fb, color, sizeof fb);
}

static int32_t zbuf[SCREEN_H][SCREEN_W];   /* z-buffer for 3D triangles */
void gfx_clear_depth(void)
{
    memset(zbuf, 0, sizeof zbuf);   
}

/* Plot one pixel. Anything off-screen is ignored ("clipped"), so callers
 * never have to worry about writing outside the framebuffer. */
void gfx_pixel(int x, int y, uint8_t color)
{
    if ((unsigned)x >= SCREEN_W || (unsigned)y >= SCREEN_H) return;
    fb[y][x] = color;
}

/* Bresenham's line algorithm, all directions, integers only.
 * err tracks the distance from the true line in both axes at once;
 * each step moves x, y, or both, whichever keeps the line closest. */
void gfx_line(int x0, int y0, int x1, int y1, uint8_t color)
{
    int dx =  abs(x1 - x0), sx = (x0 < x1) ? 1 : -1;
    int dy = -abs(y1 - y0), sy = (y0 < y1) ? 1 : -1;
    int err = dx + dy, e2;

    for (;;) {
        gfx_pixel(x0, y0, color);
        if (x0 == x1 && y0 == y1) break;
        e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

static int max3(int a, int b, int c)
{
    return a > b ? (a > c ? a : c) : (b > c ? b : c);
}

static int min3(int a, int b, int c)
{
    return a < b ? (a < c ? a : c) : (b < c ? b : c);
}

/* Which side of the line A->B is point P on?
 * Positive on one side, negative on the other, zero exactly on the line. */
static int edge(int ax, int ay, int bx, int by, int px, int py)
{
    return (bx - ax) * (py - ay) - (by - ay) * (px - ax);
}



/* Filled triangle using edge functions.
 * Only draws triangles wound clockwise on screen; anything else is a
 * back face (or has zero area) and is skipped -- that's back-face culling. */
void gfx_triangle(const Vtx *a, const Vtx *b, const Vtx *c, uint8_t base)
{
    int x0 = a->x, y0 = a->y;
    int x1 = b->x, y1 = b->y;
    int x2 = c->x, y2 = c->y;
    int iz0 = a->iz, iz1 = b->iz, iz2 = c->iz;
    int i0 = a->light, i1 = b->light, i2 = c->light;
    int64_t u0 = a->u, u1 = b->u, u2 = c->u;
    int64_t v0 = a->v, v1 = b->v, v2 = c->v;

    int area = edge(x0, y0, x1, y1, x2, y2);
    if (area <= 0) return;

    /* Bounding box, clamped to the screen. */
    int minx = min3(x0, x1, x2);
    int maxx = max3(x0, x1, x2);
    int miny = min3(y0, y1, y2);
    int maxy = max3(y0, y1, y2);

    if (minx < 0)         minx = 0;
    if (maxx >= SCREEN_W) maxx = SCREEN_W - 1;
    if (miny < 0)         miny = 0;
    if (maxy >= SCREEN_H) maxy = SCREEN_H - 1;

    /* Edge functions are linear, so stepping one pixel adds a constant. */
    int w0_dx = -(y1 - y0), w0_dy = x1 - x0;
    int w1_dx = -(y2 - y1), w1_dy = x2 - x1;
    int w2_dx = -(y0 - y2), w2_dy = x0 - x2;

    /* Edge values at the top-left corner of the box. */
    int w0_row = edge(x0, y0, x1, y1, minx, miny);
    int w1_row = edge(x1, y1, x2, y2, minx, miny);
    int w2_row = edge(x2, y2, x0, y0, minx, miny);

    /*depth*/
    int64_t z_row = ((((int64_t)w1_row * iz0
                     + (int64_t)w2_row * iz1
                     + (int64_t)w0_row * iz2) * 256) / area);

    int64_t z_dx = ((((int64_t)w1_dx * iz0
                    + (int64_t)w2_dx * iz1
                    + (int64_t)w0_dx * iz2) * 256) / area);

    int64_t z_dy = ((((int64_t)w1_dy * iz0
                    + (int64_t)w2_dy * iz1
                    + (int64_t)w0_dy * iz2) * 256) / area);

    /*brightness*/
    int64_t i_row = (((int64_t)w1_row * i0
                    + (int64_t)w2_row * i1
                    + (int64_t)w0_row * i2) * 256) / area;

    int64_t i_dx =  (((int64_t)w1_dx * i0
                    + (int64_t)w2_dx * i1
                    + (int64_t)w0_dx * i2) * 256) / area;

    int64_t i_dy =  (((int64_t)w1_dy * i0
                    + (int64_t)w2_dy * i1
                    + (int64_t)w0_dy * i2) * 256) / area;

    /* Texture U */
    int64_t u_row = (((int64_t)w1_row * u0
                    + (int64_t)w2_row * u1
                    + (int64_t)w0_row * u2)) / area;

    int64_t u_dx =  (((int64_t)w1_dx * u0
                    + (int64_t)w2_dx * u1
                    + (int64_t)w0_dx * u2)) / area;

    int64_t u_dy =  (((int64_t)w1_dy * u0
                    + (int64_t)w2_dy * u1
                    + (int64_t)w0_dy * u2)) / area;

    /* Texture V */
    int64_t v_row = (((int64_t)w1_row * v0
                    + (int64_t)w2_row * v1
                    + (int64_t)w0_row * v2)) / area;

    int64_t v_dx =  (((int64_t)w1_dx * v0
                    + (int64_t)w2_dx * v1
                    + (int64_t)w0_dx * v2)) / area;

    int64_t v_dy =  (((int64_t)w1_dy * v0
                    + (int64_t)w2_dy * v1
                    + (int64_t)w0_dy * v2)) / area;

    for (int y = miny; y <= maxy; y++) {
        int w0 = w0_row, w1 = w1_row, w2 = w2_row;

        int64_t z = z_row;
        int64_t i = i_row;
        int64_t u = u_row, v = v_row;

        for (int x = minx; x <= maxx; x++) {
            if ((w0 | w1 | w2) >= 0) {
                if (z > zbuf[y][x] && z > 0) {
                    zbuf[y][x] = (int32_t)z;
                    int64_t light = (z * LAMP_RANGE) >> 24;
                    if (light > 256) light = 256;

                    int64_t intensity = (i >> 8);
                    if (intensity < 0) intensity = 0;
                    if (intensity > 256) intensity = 256;
                    int64_t lit = intensity * light;

                    int64_t u_real = (u * 65536) / z;
                    int64_t v_real = (v * 65536) / z;
                    uint8_t texel = tex[(v_real >> 8) & (TEX_SIZE - 1)][(u_real >> 8) & (TEX_SIZE - 1)];
                    lit = (lit * texel) >> 8;
                    int idx = (shade_lut[lit >> 6] + bayer[y & 3][x & 3]) >> 4;
                    if (idx > 127) idx = 127;
                    fb[y][x] = base + idx;
                }
            }

            w0  += w0_dx;   /* one pixel right */
            w1  += w1_dx;
            w2  += w2_dx;
            z   += z_dx;
            i   += i_dx;
            u   += u_dx;
            v   += v_dx;
        }

        w0_row  += w0_dy;   /* one row down */
        w1_row  += w1_dy;
        w2_row  += w2_dy;
        z_row   += z_dy;
        i_row   += i_dy;
        u_row   += u_dy;
        v_row   += v_dy;
    }
}
