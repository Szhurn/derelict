# derelict

A small software-rendered 3D engine written in C, with hot paths in hand-written
x86-64 assembly. SDL3 is used only as a platform layer: window, input, timing,
and presenting the finished frame.

## Design constraints

- **640×400 framebuffer, 8-bit indexed color.** One byte per pixel, resolved
  through a 256-entry palette each frame. Palette entries can be rewritten at
  runtime.
- **Software rendering only.** The GPU just displays the finished frame at an
  integer scale with nearest-neighbor filtering (2× = 1280×800).
- **Fixed 60 Hz simulation tick**, decoupled from the display refresh rate.
- **Integer-only 3D pipeline.** No floating point at runtime in the renderer.

## Renderer

| Stage | Implementation |
|---|---|
| Numbers | 24.8 signed fixed point; 64-bit intermediate for multiplies |
| Angles | 32-bit unsigned binary angles (2³² = one turn), wrap on overflow |
| Trig | 1024-entry sine table built at startup; cosine via quarter-turn offset |
| Transforms | 3×3 rotation matrices; model → world → view chain |
| Projection | Perspective divide, multiply-before-divide for precision |
| Near plane | Triangles with any vertex behind the near plane are rejected (no clipping yet) |
| Rasterization | Edge functions over a screen-clamped bounding box, stepped incrementally |
| Culling | Back faces rejected by winding (signed area) |
| Visibility | Per-pixel depth buffer storing 1/z (linear in screen space) |
| Shading | Flat, one directional light |
| Lines | Bresenham, all octants |

## Assembly

| Routine | File | Notes |
|---|---|---|
| Palette resolve | `src/palette_x64.asm` | MASM, Windows x64 calling convention |

Every assembly routine has a C reference implementation. Debug builds run both
each frame and log any mismatch. Builds without MSVC use the C path.

## Building

Requires **CMake** 3.16+, **Git**, and a C compiler. SDL3 is fetched and built
statically on the first configure (a few minutes, once).

**Windows:** Visual Studio 2022 with the "Desktop development with C++"
workload (includes CMake and MASM). Open the folder and press F5, or:

```
cmake -S . -B build
cmake --build build --config Release
build\Release\derelict.exe
```

**Linux / macOS** (C path only):

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/derelict
```

## Controls (current test scene)

| Input | Action |
|---|---|
| Up / Down (W / S) | Move forward / back |
| Left / Right (A / D) | Turn |
| Z | Toggle object spin |
| F11 | Fullscreen |
| Esc | Quit |

Gamepads: D-pad and south button.

## Source layout

| File | Contents |
|---|---|
| `src/console.h` | The "hardware" spec: framebuffer, palette, input bits, shared prototypes |
| `src/main.c` | Platform layer: SDL, input, fixed-tick loop, palette resolve, frame present |
| `src/gfx.c` | Raster primitives: clear, pixel, line, triangle, depth buffer |
| `src/game.c` | Fixed-point math, 3D transforms, scene, update and draw |
| `src/palette_x64.asm` | Assembly palette resolve |
