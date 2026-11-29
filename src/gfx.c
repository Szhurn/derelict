/*
 * gfx.c -- drawing primitives. Everything ends up as bytes in fb[][].
 */
#include <string.h>
#include "console.h"
#include <stdlib.h>

void gfx_clear(uint8_t color)
{
    memset(fb, color, sizeof fb);
}

/* Plot one pixel. Anything off-screen is ignored ("clipped"), so callers
 * never have to worry about writing outside the framebuffer. */
void gfx_pixel(int x, int y, uint8_t color)
{
    if ((unsigned)x >= SCREEN_W || (unsigned)y >= SCREEN_H) return;
    fb[y][x] = color;
}

/* ===========================================================================
 * EXERCISE 1: draw a line from (x0,y0) to (x1,y1).
 *
 * Rules (this is the constraint, and the point):
 *   - integers only: no float, no double, no division inside the loop
 *   - use gfx_pixel() to plot each point
 *   - must work in ALL directions: steep, shallow, left, right, up, down,
 *     and the single-point case where both ends are the same
 *
 * The algorithm to look up is "Bresenham's line algorithm". Try to
 * understand WHY it works before you write it -- the idea of carrying an
 * "error" term and only adding/subtracting is something you'll reuse for
 * triangle filling later.
 *
 * You'll know it works when the starburst in the top-left of the screen
 * shows evenly spaced, gap-free lines in every direction.
 * =========================================================================== */
void gfx_line(int x0, int y0, int x1, int y1, uint8_t color)
{
    int dx = abs(x1 - x0), sx = (x0 < x1) ? 1 : -1;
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

static int max3(int a, int b, int c) {
    return a > b ? (a > c ? a : c) : (b > c ? b : c);
}

static int min3(int a, int b, int c) {
    return a < b ? (a < c ? a : c) : (b < c ? b : c);
}

static int edge(int ax, int ay, int bx, int by, int cx, int cy)
{
    return (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
}

void gfx_triangle(int x0, int y0, int x1, int y1, int x2, int y2, uint8_t color)
{
    if(edge(x0, y0, x1, y1, x2, y2) <= 0) {
        return;
	}

	int minx = min3(x0, x1, x2);
	int maxx = max3(x0, x1, x2);
	int miny = min3(y0, y1, y2);
	int maxy = max3(y0, y1, y2);

	if (minx <= 0) minx = 0;
	if (maxx >= SCREEN_W) maxx = SCREEN_W - 1;
	if (miny <= 0) miny = 0;
	if (maxy >= SCREEN_H) maxy = SCREEN_H - 1;

    int w0_dx = -(y1 - y0);
    int w0_dy = (x1 - x0);

    int w1_dx = -(y2 - y1);
    int w1_dy = (x2 - x1);

    int w2_dx = -(y0 - y2);
    int w2_dy = (x0 - x2);

    int w0_row = edge(x0, y0, x1, y1, minx, miny);
    int w1_row = edge(x1, y1, x2, y2, minx, miny);
    int w2_row = edge(x2, y2, x0, y0, minx, miny);

	//rasterize triangle
    for (int y = miny; y <= maxy; y++) {

        int w0 = w0_row;
        int w1 = w1_row;
        int w2 = w2_row;

        for (int x = minx; x <= maxx; x++) {

            if ((w0 | w1 | w2) >= 0) {
                fb[y][x] = color;
            }

            // Move one pixel right.
            w0 += w0_dx;
            w1 += w1_dx;
            w2 += w2_dx;
        }

        // Move one row down.
        w0_row += w0_dy;
        w1_row += w1_dy;
        w2_row += w2_dy;
    }
}
