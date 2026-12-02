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




