/*
 * gfx.c -- drawing primitives. Everything ends up as bytes in fb[][].
 */
#include <string.h>
#include "console.h"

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
