#!/usr/bin/env python3
"""
make_model.py -- converts a Blender OBJ export into the game's .mdl format.

    python tools/make_model.py models/test0/testingdere.obj
    python tools/make_model.py models/test0/testingdere.obj assets/console.mdl

Blender export settings (File > Export > Wavefront .obj):
    Forward: -Z, Up: Y (the defaults), Triangulate Faces: ON,
    UV Coordinates: ON, Materials: ON.

What it does:
  - reads positions, UVs, faces and materials (.obj + its .mtl)
  - converts Blender's right-handed coordinates to the engine's left-handed
    ones (negates z) and reverses each triangle so faces still point outward
  - flips v (OBJ's v=0 is the image BOTTOM, the engine's row 0 is the TOP)
  - converts positions to 24.8 fixed point and UVs to 16.16
  - maps each material to a texture: the .mtl's image (map_Kd) if it has one,
    otherwise "<material name>.tga"
  - checks limits and warns about anything suspicious

.mdl layout (all little-endian):
  header, 16 bytes:
    char[4]  magic "DMDL"
    u16      version (1)
    u16      vert_count
    u16      tri_count
    u16      tex_count
    u32      reserved (0)
  tex_count  x char[32]                    texture file names, zero-padded
  vert_count x i32[3]                      x, y, z in 24.8 fixed point
  tri_count  x { u16 v[3]; u16 tex;        vertex indices, texture index
                 i32 uv[3][2] }            u, v per corner in 16.16 (1.0 = 65536)
"""
import os
import struct
import sys

VERSION = 1
NAME_LEN = 32


def fail(msg):
    raise SystemExit(f"make_model: {msg}")


def parse_mtl(path):
    """material name -> texture file name (from map_Kd), when present."""
    textures = {}
    if not os.path.exists(path):
        print(f"  note: no .mtl at {path}; textures will be named after materials")
        return textures
    current = None
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            parts = line.split()
            if not parts:
                continue
            if parts[0] == "newmtl":
                current = " ".join(parts[1:])
            elif parts[0] == "map_Kd" and current is not None:
                # last token is the file; keep just its name
                textures[current] = os.path.basename(parts[-1].replace("\\", "/"))
    return textures


def obj_index(token, count):
    """OBJ indices are 1-based; negative ones count back from the end."""
    i = int(token)
    return i - 1 if i > 0 else count + i


def parse_obj(path):
    positions, uvs = [], []
    faces = []                 # (material, [(v, vt or None), ...])
    material = "default"
    mtllib = None
    with open(path, encoding="utf-8", errors="replace") as f:
        for n, line in enumerate(f, 1):
            parts = line.split()
            if not parts or parts[0].startswith("#"):
                continue
            tag = parts[0]
            if tag == "v":
                positions.append(tuple(float(x) for x in parts[1:4]))
            elif tag == "vt":
                uvs.append((float(parts[1]), float(parts[2]) if len(parts) > 2 else 0.0))
            elif tag == "usemtl":
                material = " ".join(parts[1:])
            elif tag == "mtllib":
                mtllib = " ".join(parts[1:])
            elif tag == "f":
                corners = []
                for c in parts[1:]:
                    fields = c.split("/")
                    v = obj_index(fields[0], len(positions))
                    vt = obj_index(fields[1], len(uvs)) if len(fields) > 1 and fields[1] else None
                    corners.append((v, vt))
                if len(corners) < 3:
                    fail(f"{path}:{n}: face with fewer than 3 corners")
                faces.append((material, corners))
    return positions, uvs, faces, mtllib


def to_fix(x, scale, what):
    v = round(x * scale)
    if not -2**31 <= v < 2**31:
        fail(f"{what} value {x} is out of range")
    return v


def main():
    if len(sys.argv) not in (2, 3):
        fail("usage: make_model.py input.obj [output.mdl]")
    src = sys.argv[1]
    here = os.path.dirname(os.path.abspath(__file__))
    out = sys.argv[2] if len(sys.argv) == 3 else os.path.join(
        here, "..", "assets", os.path.splitext(os.path.basename(src))[0] + ".mdl")

    positions, uvs, faces, mtllib = parse_obj(src)
    mtl_textures = parse_mtl(os.path.join(os.path.dirname(src), mtllib)) if mtllib else {}

    # Materials -> texture list, in order of first use.
    tex_names, tex_index = [], {}
    tris = []
    missing_uv = 0
    for material, corners in faces:
        if material not in tex_index:
            name = mtl_textures.get(material, material + ".tga")
            if len(name.encode()) >= NAME_LEN:
                fail(f"texture name too long (max {NAME_LEN - 1}): {name}")
            tex_index[material] = len(tex_names)
            tex_names.append(name)
        t = tex_index[material]
        # Fan-triangulate, in case the export wasn't triangulated.
        for k in range(1, len(corners) - 1):
            tri = [corners[0], corners[k], corners[k + 1]]
            tri = [tri[0], tri[2], tri[1]]          # reverse: z gets negated below
            for _, vt in tri:
                if vt is None:
                    missing_uv += 1
            tris.append((t, tri))

    if len(positions) > 65535 or len(tris) > 65535:
        fail(f"too big: {len(positions)} vertices / {len(tris)} triangles (max 65535 each)")

    # Positions: right-handed Y-up -> left-handed Y-up (negate z), 24.8 fixed.
    verts = [(to_fix(x, 256, "position"), to_fix(y, 256, "position"), to_fix(-z, 256, "position"))
             for (x, y, z) in positions]

    # Degenerate check: triangles with (almost) no area give no normal.
    degenerate = 0
    for _, tri in tris:
        a, b, c = (verts[v] for v, _ in tri)
        ux, uy, uz = b[0]-a[0], b[1]-a[1], b[2]-a[2]
        vx, vy, vz = c[0]-a[0], c[1]-a[1], c[2]-a[2]
        if (uy*vz - uz*vy, uz*vx - ux*vz, ux*vy - uy*vx) == (0, 0, 0):
            degenerate += 1

    # Flat UVs: all three corners on one line in the texture. The face then
    # smears a single line of texels across itself (streaks that shimmer).
    flat_uv = 0
    for _, tri in tris:
        if any(vt is None for _, vt in tri):
            continue
        (u0, v0), (u1, v1), (u2, v2) = (uvs[vt] for _, vt in tri)
        if abs((u1 - u0) * (v2 - v0) - (u2 - u0) * (v1 - v0)) < 1e-9:
            flat_uv += 1

    data = bytearray()
    data += struct.pack("<4sHHHHI", b"DMDL", VERSION, len(verts), len(tris), len(tex_names), 0)
    for name in tex_names:
        data += name.encode().ljust(NAME_LEN, b"\0")
    for x, y, z in verts:
        data += struct.pack("<iii", x, y, z)
    for t, tri in tris:
        data += struct.pack("<HHHH", tri[0][0], tri[1][0], tri[2][0], t)
        for _, vt in tri:
            u, v = uvs[vt] if vt is not None else (0.0, 0.0)
            data += struct.pack("<ii", to_fix(u, 65536, "UV"), to_fix(1.0 - v, 65536, "UV"))

    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    with open(out, "wb") as f:
        f.write(data)

    print(f"wrote {os.path.normpath(out)}: {len(verts)} vertices, {len(tris)} triangles, "
          f"{len(data)} bytes")
    for i, name in enumerate(tex_names):
        print(f"  texture {i}: {name}")
    if missing_uv:
        print(f"  WARNING: {missing_uv} triangle corners have no UV (set to 0,0) -- unwrap in Blender")
    if flat_uv:
        print(f"  WARNING: {flat_uv} of {len(tris)} triangles have zero-area UVs "
              f"(texture will streak) -- re-unwrap in Blender (Edit Mode, A, U)")
    if degenerate:
        print(f"  WARNING: {degenerate} degenerate (zero-area) triangles")


if __name__ == "__main__":
    main()
