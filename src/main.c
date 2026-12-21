/*
 * main.c -- the platform layer.
 *
 * This is the only file that knows SDL exists. It plays the role of the
 * physical hardware: it opens a window, reads the keyboard and gamepad,
 * keeps time, and copies 640x400 framebuffer to the screen.
 *
 */
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include "console.h"
#include <string.h>

#ifdef _MSC_VER
void resolve_palette_asm(const uint8_t* src, uint32_t* dst, const uint32_t* pal, size_t count);
#endif

uint8_t  fb[SCREEN_H][SCREEN_W];
uint32_t palette[256];

/* Real colors after palette lookup, handed to SDL each frame. */
static uint32_t rgb_frame[SCREEN_H][SCREEN_W];

static SDL_Gamepad *gamepad = NULL;

static uint32_t read_input(void)
{
    const bool *key = SDL_GetKeyboardState(NULL);
    uint32_t in = 0;

    if (key[SDL_SCANCODE_UP]    || key[SDL_SCANCODE_W]) in |= BTN_FORWARD;
    if (key[SDL_SCANCODE_DOWN]  || key[SDL_SCANCODE_S]) in |= BTN_BACK;
    if (key[SDL_SCANCODE_LEFT]  || key[SDL_SCANCODE_A]) in |= BTN_STRAFE_L;
    if (key[SDL_SCANCODE_RIGHT] || key[SDL_SCANCODE_D]) in |= BTN_STRAFE_R;
    if (key[SDL_SCANCODE_Z]) in |= BTN_A;
    if (key[SDL_SCANCODE_X]) in |= BTN_B;

    if (gamepad) {
        if (SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_UP))    in |= BTN_FORWARD;
        if (SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_DOWN))  in |= BTN_BACK;
        if (SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_LEFT))  in |= BTN_STRAFE_L;
        if (SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) in |= BTN_STRAFE_R;
        if (SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_SOUTH))      in |= BTN_A;
        if (SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_EAST))       in |= BTN_B;
    }
    return in;
}

/* Palette lookup: turn each 1-byte pixel into a 4-byte real color.
 * This loop runs 256,000 times per frame -- a future candidate for assembly. */
static void resolve_palette(void)
{
    for (int y = 0; y < SCREEN_H; y++)
        for (int x = 0; x < SCREEN_W; x++)
            rgb_frame[y][x] = palette[fb[y][x]];
}


void* plat_load_file(const char* name, size_t* size)
{
    char path[1024];
    /* SDL_GetBasePath() = the folder the .exe is in, ending in a slash */
    SDL_snprintf(path, sizeof path, "%sassets/%s", SDL_GetBasePath(), name);

    void* data = SDL_LoadFile(path, size);
    if (!data)
        SDL_Log("plat_load_file: can't load %s: %s", path, SDL_GetError());
    return data;
}

void plat_free_file(void* data)
{
    SDL_free(data);
}

int main(int argc, char** argv)
{
    (void)argc; (void)argv;

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }

    SDL_Window* window;
    SDL_Renderer* renderer;
    /* 2x(1280x800) = 540x400 scaled 4x, which is exactly the Steam Deck screen. */
    if (!SDL_CreateWindowAndRenderer("DERELICT", SCREEN_W * 2, SCREEN_H * 2,
        SDL_WINDOW_RESIZABLE, &window, &renderer)) {
        SDL_Log("Window creation failed: %s", SDL_GetError());
        return 1;
    }
    SDL_SetRenderVSync(renderer, 1);

    /* Whatever size the window is, show our 320x200 image at the largest
     * whole-number scale that fits, with black borders. Pixels stay crisp. */
    SDL_SetRenderLogicalPresentation(renderer, SCREEN_W, SCREEN_H,
        SDL_LOGICAL_PRESENTATION_INTEGER_SCALE);

    SDL_Texture* screen = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_XRGB8888,
        SDL_TEXTUREACCESS_STREAMING,
        SCREEN_W, SCREEN_H);
    SDL_SetTextureScaleMode(screen, SDL_SCALEMODE_NEAREST);

    SDL_SetWindowRelativeMouseMode(window, true);

    game_init();

    /* ---- The main loop ----
     * Logic runs at a FIXED 60 ticks/second no matter how fast the monitor is.
     * We measure real time passed, and run as many ticks as needed to catch up.
     * This keeps the game identical on a 60 Hz laptop and a 144 Hz monitor. */
    const Uint64 tick_ns = 1000000000ull / TICKS_PER_SECOND;
    Uint64 previous = SDL_GetTicksNS();
    Uint64 lag = 0;
    bool running = true;
    //vars
    const Uint64 frequency = SDL_GetPerformanceFrequency();
    const Uint64 report_interval = 1000000000ull;
    Uint64 last_report = SDL_GetTicksNS();
    Uint64 draw_ticks = 0;
    int frames = 0;
    //vars
    float mouse_dx = 0, mouse_dy = 0;

    while (running) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) running = false;
            if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) SDL_SetWindowRelativeMouseMode(window, true);
            if (e.type == SDL_EVENT_KEY_DOWN) {
                if (e.key.key == SDLK_ESCAPE) SDL_SetWindowRelativeMouseMode(window, false);
                if (e.key.key == SDLK_F11) {
                    bool fs = (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0;
                    SDL_SetWindowFullscreen(window, !fs);
                }
            }
            if (e.type == SDL_EVENT_GAMEPAD_ADDED && !gamepad)
                gamepad = SDL_OpenGamepad(e.gdevice.which);
            if (e.type == SDL_EVENT_GAMEPAD_REMOVED && gamepad &&
                e.gdevice.which == SDL_GetGamepadID(gamepad)) {
                SDL_CloseGamepad(gamepad);
                gamepad = NULL;
            }
            if (e.type == SDL_EVENT_MOUSE_MOTION) {
                mouse_dx += e.motion.xrel;
                mouse_dy += e.motion.yrel;
            }
        }

        Uint64 now = SDL_GetTicksNS();
        lag += now - previous;
        previous = now;
        if (lag > tick_ns * 10) lag = tick_ns * 10;   /* don't spiral after a stall */

        Input in = { read_input(), (int)mouse_dx, (int)mouse_dy };
        mouse_dx = mouse_dy = 0;
        while (lag >= tick_ns) {
            game_tick(&in);
            in.look_dx = in.look_dy = 0;   /* movement already used this frame */
            lag -= tick_ns;
        }

        Uint64 t0 = SDL_GetPerformanceCounter();
        game_draw();

        Uint64 t1 = SDL_GetPerformanceCounter();
        draw_ticks += t1 - t0;
        frames++;

        if (now - last_report >= report_interval) {

            // Calculate average drawing time in milliseconds
            double avg_ms =
                ((double)draw_ticks / frames) / frequency * 1000.0;

            // Build window title
            char title[128];

            SDL_snprintf(
                title,
                sizeof(title),
                "DERELICT - draw %.2f ms",
                avg_ms
            );

            // Update window title
            SDL_SetWindowTitle(window, title);

            // Reset measurements
            draw_ticks = 0;
            frames = 0;

            // Remember when we reported
            last_report = now;
        }

#ifdef _MSC_VER
        resolve_palette_asm(&fb[0][0], &rgb_frame[0][0], palette, SCREEN_W * SCREEN_H);
#ifndef NDEBUG
        /* Debug builds: verify the assembly against the C version every frame. */
        static uint32_t check[SCREEN_H][SCREEN_W];
        memcpy(check, rgb_frame, sizeof check);
        resolve_palette();
        if (memcmp(check, rgb_frame, sizeof check) != 0) {
                    SDL_Log("resolve_palette_asm MISMATCH");
        }
#endif
#else
        resolve_palette();
#endif

        SDL_UpdateTexture(screen, NULL, rgb_frame, SCREEN_W * sizeof(uint32_t));
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        SDL_RenderTexture(renderer, screen, NULL, NULL);
        SDL_RenderPresent(renderer);
    }

    SDL_Quit();
    return 0;
}
