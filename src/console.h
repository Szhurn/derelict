/*
 * console.h -- the "hardware spec" of our imaginary machine.
 *
 * Everything the game is allowed to touch is described here. If it isn't in
 * this file, the game doesn't get to use it. That's the constraint.
 *
 *   Screen:   320 x 200, 1 byte per pixel (an index into the palette)
 *   Palette:  256 colors, each 0xRRGGBB, changeable at any time
 *   Timing:   game logic runs at a fixed 60 ticks per second
 *   Input:    a handful of buttons, read as bits
 */
#ifndef CONSOLE_H
#define CONSOLE_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#define SCREEN_W 640
#define SCREEN_H 400
#define TICKS_PER_SECOND 60

void* plat_load_file(const char* name, size_t* size);
void  plat_free_file(void* data);

/* The framebuffer. fb[y][x] holds a palette index (0..255).
 * This is our "video RAM": the game writes bytes here, and the platform
 * layer turns them into real colors once per frame. */
extern uint8_t fb[SCREEN_H][SCREEN_W];

/* The palette. palette[i] = 0xRRGGBB for color index i. */
extern uint32_t palette[256];

/* Buttons, packed into one integer. Test with: if (input & BTN_LEFT) ... */
enum {
    BTN_FORWARD    = 1 << 0, //W
    BTN_BACK      = 1 << 1, //S
    BTN_STRAFE_L  = 1 << 2, //A
    BTN_STRAFE_R  = 1 << 3, //D
    BTN_A     = 1 << 4,   /* Z key / gamepad south button */
    BTN_B     = 1 << 5,   /* X key / gamepad east button  */
};

typedef struct {
    uint32_t buttons;
    int      look_dx, look_dy;
} Input;

typedef struct {
    int x, y;
    int iz;
    int light;
    int64_t u, v;
} Vtx;

typedef struct {
    int size;
    const uint8_t* texels;
} Texture;

/* ---- gfx.c ---- */
void gfx_clear(uint8_t color);
void gfx_pixel(int x, int y, uint8_t color);
void gfx_line(int x0, int y0, int x1, int y1, uint8_t color);
void gfx_init(void);
void gfx_triangle(const Vtx *a, const Vtx *b, const Vtx *c, uint8_t base, const Texture *tex);
void gfx_clear_depth(void);
bool tex_load(Texture* t, const char* name);
const Texture* gfx_checker(void);
bool pal_load(const char* name);

/* ---- game.c ---- the platform layer calls these */
void game_init(void);
void game_tick(const Input *in);   /* called exactly 60 times per second */
void game_draw(void);             /* called once per displayed frame    */

#endif
