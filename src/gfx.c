/*
 * gfx.c -- drawing primitives. Everything ends up as bytes in fb[][].
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "console.h"
#include "fixed.h"

#define LAMP_RANGE FIX(1.5)   /* full lamp brightness within 1.5 units (1.5 x 256) */
#define TEX_SIZE   64    /* texture is TEX_SIZE x TEX_SIZE, must be a power of two */
#define LIGHT_LEVELS 64

/* Gamma table: linear light (0..1024) -> ramp position x16 (0..2032).
 * The 4 extra bits are the fraction the dither uses. */
static uint16_t shade_lut[1025];

/* Test texture: grayscale, multiplied into the light. */
static uint8_t tex[TEX_SIZE][TEX_SIZE];

/* 4x4 ordered-dither thresholds (0..15). */
static const uint8_t bayer[4][4] = {
    { 0,  8,   2, 10 },
    {12,  4,  14,  6 },
    { 3, 11,   1,  9 },
    {15,  7,  13,  5 }
};

static uint8_t tex_pool[1 << 20];
static size_t tex_used = 0;
static uint32_t pal_src[256];
static uint8_t light_table[LIGHT_LEVELS][256];

static uint8_t* tex_pool_alloc(size_t n) 
{
    if (n > sizeof tex_pool - tex_used) return NULL;
    uint8_t* p = &tex_pool[tex_used];
    tex_used += n;
    return p;
}

bool tex_load(Texture* t, const char* name) 
{
    size_t len = 0;
    uint8_t* f = plat_load_file(name, &len);
    if (!f) return false;

    if (len < 18) {
        plat_free_file(f);
        return false;
    }

    uint8_t id_len  = f[0];
    uint8_t type    = f[2];
    uint8_t bpp     = f[16];
    uint8_t desc    = f[17];

    uint16_t cmap_len = f[5] | ((uint16_t)f[6] << 8);
    uint8_t cmap_bits = f[7];

    uint16_t width = f[12] | ((uint16_t)f[13] << 8);
    uint16_t height = f[14] | ((uint16_t)f[15] << 8);

    if ((type != 1 && type != 3) || bpp != 8 || width != height || width == 0 || (width & (width - 1)) != 0) {
        plat_free_file(f);
        return false;
    }

    size_t cmap_bytes = 0;
    if (f[1] == 1) {
        if (cmap_bits % 8 != 0) {
            plat_free_file(f);
            return false;
        }
        cmap_bytes = (size_t)cmap_len * (cmap_bits / 8);
    }

    size_t pixels = (size_t)width * height;
    size_t offset = 18 + (size_t)id_len + cmap_bytes;

    if (offset > len || pixels > len - offset) {
        plat_free_file(f);
        return false;
    }

    uint8_t* data = tex_pool_alloc(pixels);
    if (!data) {
        plat_free_file(f);
        return false;
    }

    const uint8_t* src = f + offset;

    if (desc & 0x20) {
        memcpy(data, src, pixels);
    }
    else {
        for (int r = 0; r < height; r++) {
            memcpy(
                data + (size_t)(height - 1 - r) * width,
                src + (size_t)r * width,
                width
            );
        }
    }

    plat_free_file(f);

    t->texels   = data;
    t->size     = width;

    return true;
}

static int pal_nearest(int r, int g, int b, int first, int last) {
    int best = first;
    int best_dist = 0x7FFFFFFF;
    for (int i = first; i <= last; i++) {
        uint32_t c = pal_src[i];
        int dr = r - ((c >> 16) & 0xFF);
        int dg = g - ((c >> 8) & 0xFF);
        int db = b - ((c >> 0) & 0xFF);
        int dist = 2 * dr * dr + 4 * dg * dg + 3 * db * db;
        if (dist < best_dist) {
            best_dist = dist;
            best = i;
        }
    }
    return best;
}

static void build_light_table(void)
{
    for (int L = 0; L < LIGHT_LEVELS; L++) {
        for (int c = 0; c < 256; c++) {
            if (c >= 224) {
                light_table[L][c] = (uint8_t)c;
                continue;
            }
            if (c >= 161) {
                light_table[L][c] = 0;
                continue;
            }
            uint32_t col = pal_src[c];
            int r = (int)((col >> 16) & 0xFF) * L / 63;
            int g = (int)((col >> 8) & 0xFF) * L / 63;
            int b = (int)(col & 0xFF) * L / 63;
            light_table[L][c] = (uint8_t)pal_nearest(r, g, b, 0, 160);
        }
    }
}

static Texture checker_tex;
const Texture* gfx_checker(void)
{
    return &checker_tex;
}

void gfx_init(void)
{
    if (!pal_load("palette.gpl")) return;
    build_light_table();
    for (int i = 0; i <= 1024; i++) {
        float linear = (float)i / 1024.0f;
        shade_lut[i] = (uint16_t)lroundf(63.0f * 16.0f * powf(linear, 1.0f / 2.2f));
    }
    for (int y = 0; y < TEX_SIZE; y++) {
        for (int x = 0; x < TEX_SIZE; x++) {
            int checker = ((x / 8) + (y / 8)) & 1;
            tex[y][x] = checker ? 16 : 12;
            
        }
    }
    checker_tex.size = TEX_SIZE;
    checker_tex.texels = &tex[0][0];
    for (int i = 0; i < 256; i++) palette[i] = pal_src[i];
}

void gfx_clear(uint8_t color)
{
    memset(fb, color, sizeof fb);
}

static int32_t zbuf[SCREEN_H][SCREEN_W];   /* depth buffer: 1/z x256, bigger = closer */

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

/* Division that always rounds DOWN (toward minus infinity). b must be > 0.
 * Plain C division rounds toward zero, which is wrong for negative a. */
static int64_t floor_div(int64_t a, int64_t b)
{
    return a >= 0 ? a / b : -((-a + b - 1) / b);
}

/* Narrow the pixel range [*kl, *kr] (pixels counted from minx) to those
 * where this edge's value w + k*d is >= 0, i.e. on the inside. */
static void span_limit(int64_t w, int64_t d, int64_t *kl, int64_t *kr)
{
    if (d > 0) {                                /* rising: limits the left  */
        int64_t k = -floor_div(w, d);           /* round up of -w/d         */
        if (k > *kl) *kl = k;
    } else if (d < 0) {                         /* falling: limits the right */
        int64_t k = floor_div(w, -d);           /* round down of w/-d       */
        if (k < *kr) *kr = k;
    } else if (w < 0) {                         /* flat and outside: empty  */
        *kl = 1;
        *kr = 0;
    }
}

static int read_int(const uint8_t* f, size_t len, size_t* i) {
    while (*i < len && (f[*i] == ' ' || f[*i] == '\t')) {
        (*i)++;
    }

    if(*i >= len || f[*i] < '0' || f[*i] > '9') {
        return -1;
	}

    int value = 0;
    while (*i < len && f[*i] >= '0' && f[*i] <= '9') {
        value = value * 10 + (f[*i] - '0');
		
        if (value > 255) {
            return -1;
        }
		(*i)++;
    }
    return value;
}

bool pal_load(const char* name)
{
    size_t len = 0;
    uint8_t* f = plat_load_file(name, &len);
	if (!f) return false;
	int count = 0;
    size_t i = 0;
    while (i < len) {
        while (i < len && (f[i] == ' ' || f[i] == '\t')) {
            i++;
        }
        if (i < len && f[i] >= '0' && f[i] <= '9') {
            int r = read_int(f, len, &i);
            int g = read_int(f, len, &i);
            int b = read_int(f, len, &i);
            if (r < 0 || g < 0 || b < 0) {
                plat_free_file(f);
                return false;
            }
            if (count >= 256) { plat_free_file(f); return false; }
			pal_src[count++] = (uint32_t)(r << 16 | g << 8 | b);
        }
        while (i < len && f[i] != '\n') {
            i++;
        }
        if (i < len) {
            i++;
        }
    
    }
	plat_free_file(f);
    return count == 256;   
}



/* Filled triangle using edge functions.
 * Only draws triangles wound clockwise on screen; anything else is a
 * back face (or has zero area) and is skipped -- that's back-face culling. */
void gfx_triangle(const Vtx *a, const Vtx *b, const Vtx *c, uint8_t base, const Texture *tex)
{
    int x0 = a->x, y0 = a->y;
    int x1 = b->x, y1 = b->y;
    int x2 = c->x, y2 = c->y;
    int iz0 = a->iz, iz1 = b->iz, iz2 = c->iz;
    int i0 = a->light, i1 = b->light, i2 = c->light;
    int64_t u0 = a->u, u1 = b->u, u2 = c->u;
    int64_t v0 = a->v, v1 = b->v, v2 = c->v;

    int mask = tex->size - 1;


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

        /* Where is this row inside the triangle? Pixels counted from minx. */
        int64_t kl = 0, kr = maxx - minx;
        span_limit(w0_row, w0_dx, &kl, &kr);
        span_limit(w1_row, w1_dx, &kl, &kr);
        span_limit(w2_row, w2_dx, &kl, &kr);

        if (kl <= kr) {                                 /* row not empty */
            int xl = minx + (int)kl;
            int xr = minx + (int)kr;

            /* Jump every blended value to the span's first pixel. */
            int64_t z = z_row + kl * z_dx;
            int64_t i = i_row + kl * i_dx;
            int64_t u = u_row + kl * u_dx;
            int64_t v = v_row + kl * v_dx;

            /* Exact texture coordinates (texels x256), refreshed every 16 pixels. */
            int64_t us = 0, vs = 0, us_step = 0, vs_step = 0;

            for (int x = xl; x <= xr; x++) {

                /* Start of a 16-pixel run: real perspective divide here and
                 * 16 pixels ahead, then step evenly in between. */
                if (((x - xl) & 15) == 0) {
                    int64_t z_start = z > 0 ? z : 1;    /* may be extrapolated */
                    us = (u * 65536) / z_start;
                    vs = (v * 65536) / z_start;

                    int64_t z_end = z + 16 * z_dx;
                    if (z_end <= 0) z_end = 1;
                    int64_t us_end = ((u + 16 * u_dx) * 65536) / z_end;
                    int64_t vs_end = ((v + 16 * v_dx) * 65536) / z_end;
                    us_step = (us_end - us) / 16;
                    vs_step = (vs_end - vs) / 16;
                }

                if (z > zbuf[y][x] && z > 0) {
                    zbuf[y][x] = (int32_t)z;

                    /* Lamp falloff with distance (1/z), capped at full. */
                    int64_t light = (z * LAMP_RANGE) >> 24;
                    if (light > 256) light = 256;

                    /* Face angle, blended across the triangle (Gouraud). */
                    int64_t intensity = i >> 8;
                    if (intensity < 0)   intensity = 0;
                    if (intensity > 256) intensity = 256;

                    int64_t lit = intensity * light;    /* 0..65536 */
                    uint8_t texel = tex->texels[((vs >> 8) & mask) * tex->size + ((us >> 8) & mask)];

                    /* Gamma lookup + ordered dither onto the 128-step ramp. */
                    int level = (shade_lut[lit >> 6] + bayer[y & 3][x & 3]) >> 4;
                    if (level > LIGHT_LEVELS - 1) level = LIGHT_LEVELS - 1;
                    fb[y][x] = light_table[level][texel];
                }

                z  += z_dx;     /* one pixel right */
                i  += i_dx;
                u  += u_dx;
                v  += v_dx;
                us += us_step;
                vs += vs_step;
            }
        }

        w0_row += w0_dy;        /* one row down (even for empty rows) */
        w1_row += w1_dy;
        w2_row += w2_dy;
        z_row  += z_dy;
        i_row  += i_dy;
        u_row  += u_dy;
        v_row  += v_dy;
    }
}

