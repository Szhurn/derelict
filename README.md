# DERELICT — engine starter

A 320×200, 256-color software-rendered "console" running on SDL3.
You write the game; `main.c` plays the part of the hardware.

## Building

You need **CMake** (3.16+), **Git** and a C compiler. SDL3 is downloaded and
built automatically the first time you configure (takes a few minutes, once).

**Windows (recommended for Steam):** install Visual Studio 2022 Community with
the "Desktop development with C++" workload, which includes CMake. Then in a
terminal in this folder:

```
cmake -S . -B build
cmake --build build --config Release
build\Release\derelict.exe
```

Or open the folder directly in Visual Studio and press F5.

**Linux / macOS:**

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/derelict
```

## Controls

| Key | Action |
|---|---|
| Arrows / WASD | Rotate the cube |
| Z | Toggle auto-spin |
| F11 | Fullscreen |
| Esc | Quit |

Gamepads work too (D-pad, south/east buttons).

## The files

| File | What it is | You edit it? |
|---|---|---|
| `src/console.h` | The hardware spec: screen, palette, buttons | Rarely, and only on purpose |
| `src/main.c` | Platform layer: window, input, fixed 60 Hz loop | Read it, don't need to change it |
| `src/gfx.c` | Drawing primitives | **Yes — Exercise 1** |
| `src/game.c` | The game | **Yes — Exercise 2** |

## Exercises

When you first run it you'll see scattered dots: the line endpoints, with
everything else missing. That's expected.

1. **`gfx_line` in gfx.c** — Bresenham's line algorithm, integers only.
   Done when the orange starburst top-left has 16 clean, gap-free lines.
2. **`rotate` and `project` in game.c** — the 3D core. Done when a green
   wireframe cube appears in the middle and turns with the arrow keys.

Full instructions and hints are in the comments above each function.

Ground rules for getting the most out of this:

- Work it out on paper before typing. Draw the pixels, draw the triangle.
- No copying solutions from the internet. Reading about the *idea* is fine.
- When stuck, ask for a hint, not the answer.
- When it works, explain to yourself why each line is there.

## Coming next

3. Replace every `float` in the 3D code with **fixed-point integers** (how the
   original PlayStation and Doom did their math).
4. Filled triangles — the cube becomes solid.
5. Your first **assembly routine**: `resolve_palette` in x86-64, checked
   against the C version pixel for pixel.
