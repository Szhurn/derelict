#!/usr/bin/env python3
"""
make_palette.py -- builds assets/palette.gpl, the game's single 256-color palette.

Edit the RAMPS and FULLBRIGHT lists below and rerun:
    python tools/make_palette.py

Writes two files with the SAME 256 indices:
    assets/palette.gpl      the real palette, used by the game and for anything
                            that is meant to glow (screens, stars, warning lights)
    assets/palette_lit.gpl  for converting LIT surfaces (walls, panels, props):
                            spare and fullbright slots are set to a garish magenta
                            that no real image is ever nearest to, so GIMP can
                            only pick real lit ramp colors

Layout:
    0           black
    ramps       16 shades each, dark -> bright, in list order from index 1
    (spare)     unused slots, black, for ramps added later
    224..255    fullbright: never darkened by lighting (screens, LEDs, glows)

Each ramp blends from its dark color to its bright color. The dark end should
be cooler and less saturated than the bright end, so shadows read as gloomy
instead of muddy.
"""
import os

STEPS = 16
FULLBRIGHT_START = 224
UNPICKABLE = (255, 0, 255)   # stands in for spare/fullbright in palette_lit.gpl

# name, dark (r, g, b), bright (r, g, b)
RAMPS = [
    ("steel_cold",   (6, 8, 14),    (140, 156, 178)),   # main hull plating
    ("steel_dark",   (4, 5, 8),     (88, 94, 106)),     # gunmetal, frames, shadows-heavy
    ("steel_pale",   (10, 12, 18),  (188, 194, 206)),   # bright worn metal, edges
    ("cabin_blue",   (3, 6, 16),    (84, 120, 176)),    # cabin paint, space backdrops
    ("rust",         (12, 6, 5),    (164, 88, 52)),     # interior corrosion
    ("rad_brown",    (10, 7, 3),    (196, 140, 64)),    # radiation-browned glass, yellowed plastics
    ("heat_tint",    (10, 6, 16),   (176, 150, 96)),    # oxide film near vents / the tear
    ("amber",        (18, 8, 2),    (250, 176, 66)),    # warning lights, accretion disks
    ("red",          (14, 2, 4),    (222, 52, 42)),     # warnings, red nebulae
    ("phosphor",     (2, 8, 4),     (110, 240, 130)),   # legacy screens (dark tube)
]

# name, dark (r, g, b), bright (r, g, b), number of shades
FULLBRIGHT = [
    ("fb_phosphor",  (60, 200, 90),  (190, 255, 200), 6),   # bright screen text
    ("fb_amber",     (200, 110, 20), (255, 225, 150), 6),   # indicator / accretion glow
    ("fb_red",       (180, 20, 20),  (255, 120, 100), 6),   # alarms, warning LEDs
    ("fb_cherenkov", (40, 90, 255),  (190, 225, 255), 6),   # radiation glow
    ("fb_white",     (170, 175, 185),(255, 255, 255), 4),   # bare bulbs, stars
    ("fb_spare",     (0, 0, 0),      (0, 0, 0),       4),   # reserved
]


def blend(a, b, t):
    return tuple(round(a[i] + (b[i] - a[i]) * t) for i in range(3))


def write_gpl(path, title, colors):
    with open(path, "w", newline="\n") as f:
        f.write(f"GIMP Palette\nName: {title}\nColumns: 16\n#\n")
        for i, ((r, g, b), name) in enumerate(colors):
            f.write(f"{r:3d} {g:3d} {b:3d}\t{i:3d} {name}\n")
    print(f"wrote {os.path.normpath(path)}")


def main():
    colors = [((0, 0, 0), "black")]

    for name, dark, bright in RAMPS:
        for s in range(STEPS):
            colors.append((blend(dark, bright, s / (STEPS - 1)), f"{name}_{s:02d}"))

    if len(colors) > FULLBRIGHT_START:
        raise SystemExit(f"too many ramps: {len(colors)} colors before fullbright")
    while len(colors) < FULLBRIGHT_START:
        colors.append(((0, 0, 0), "spare"))

    for name, dark, bright, n in FULLBRIGHT:
        for s in range(n):
            t = s / (n - 1) if n > 1 else 1
            colors.append((blend(dark, bright, t), f"{name}_{s}"))

    if len(colors) != 256:
        raise SystemExit(f"palette has {len(colors)} colors, must be exactly 256")

    # The lit version: only real ramp colors (and black) can be picked.
    lit = [(UNPICKABLE, name) if (i >= FULLBRIGHT_START or name == "spare") else (c, name)
           for i, (c, name) in enumerate(colors)]

    here = os.path.dirname(os.path.abspath(__file__))
    assets = os.path.join(here, "..", "assets")
    write_gpl(os.path.join(assets, "palette.gpl"), "DERELICT", colors)
    write_gpl(os.path.join(assets, "palette_lit.gpl"), "DERELICT lit", lit)

    # Index map, for reference when writing code.
    print(f"  0       black")
    for k, (name, _, _) in enumerate(RAMPS):
        a = 1 + k * STEPS
        print(f"  {a:3d}-{a + STEPS - 1:3d} {name}")
    i = FULLBRIGHT_START
    for name, _, _, n in FULLBRIGHT:
        print(f"  {i:3d}-{i + n - 1:3d} {name} (fullbright)")
        i += n


if __name__ == "__main__":
    main()
