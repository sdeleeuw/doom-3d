#!/usr/bin/env python3
"""Triangle meshes from the voxel models, as GLB files (task 05.3).

Greedy meshing: per face direction, per slice, visible voxel faces with the same palette index are
merged into rectangles (two triangles each). Every frame of cache/voxels/NAME becomes
cache/models/NAME/<F>.glb:
  POSITION   float VEC3, map units, origin at the thing's feet; glTF axes = the level's GL axes
             (thing x forward, y left, z up -> glTF (x, z, -y)), so the engine places a model with
             the same transform as the level plus the thing's angle about Y
  NORMAL     float VEC3
  COLOR_0    RGB from PLAYPAL (unsigned byte, normalized), for standard viewers
  _PALINDEX  the palette index (unsigned byte), for the engine's COLORMAP lighting
  extras     sprite, frame, kind, fullbright, IoU (on the mesh)
Billboard frames get no file. cache/models/index.json lists the files with their triangle counts.

    python3 -I tools/mesh_voxels.py [SPRITE ...]    default: all sprites in cache/voxels
"""

import json
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import numpy as np  # noqa: E402

from wad import Wad  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VOXELS = os.path.join(ROOT, "cache", "voxels")
MODELS = os.path.join(ROOT, "cache", "models")

ARRAY_BUFFER, ELEMENT_ARRAY_BUFFER = 34962, 34963
FLOAT, UNSIGNED_BYTE, UNSIGNED_SHORT, UNSIGNED_INT = 5126, 5121, 5123, 5125


def greedy(labels):
    """Rectangles (u0, v0, u1, v1, label) covering the non-zero cells of a 2D label array, each
    of one label."""
    used = np.zeros(labels.shape, bool)
    h, w = labels.shape
    rects = []
    for u, v in zip(*np.nonzero(labels)):
        if used[u, v]:
            continue
        label = labels[u, v]
        v1 = v + 1
        while v1 < w and labels[u, v1] == label and not used[u, v1]:
            v1 += 1
        u1 = u + 1
        while u1 < h and np.all(labels[u1, v:v1] == label) and not used[u1, v:v1].any():
            u1 += 1
        used[u:u1, v:v1] = True
        rects.append((u, v, u1, v1, label))
    return rects


def mesh(solid, index):
    """Quads of the visible faces: (corners (n, 4, 3) in voxel units, normals (n, 3), labels (n,))."""
    corners, normals, labels = [], [], []
    padded = np.pad(solid, 1)
    for a in range(3):
        b, c = (a + 1) % 3, (a + 2) % 3
        for s in (1, -1):
            neighbour = np.roll(padded, -s, axis=a)[1:-1, 1:-1, 1:-1]
            faces = solid & ~neighbour
            # Slices along axis a, laid out as [b, c] so rectangles run along b (u) and c (v).
            lab = np.where(faces, index.astype(np.int16) + 1, 0).transpose(a, b, c)
            normal = np.zeros(3)
            normal[a] = s
            for t in range(lab.shape[0]):
                if not lab[t].any():
                    continue
                plane = t + 1 if s > 0 else t
                for u0, v0, u1, v1, label in greedy(lab[t]):
                    quad = []
                    for uu, vv in ((u0, v0), (u1, v0), (u1, v1), (u0, v1)):
                        p = [0.0, 0.0, 0.0]
                        p[a], p[b], p[c] = plane, uu, vv
                        quad.append(p)
                    if s < 0:  # counterclockwise seen from outside: e_b x e_c = e_a
                        quad.reverse()
                    corners.append(quad)
                    normals.append(normal)
                    labels.append(label - 1)
    return np.array(corners, np.float32).reshape(-1, 4, 3), np.array(normals, np.float32), \
        np.array(labels, np.uint8)


def to_gltf(v):
    """Thing space (x forward, y left, z up) to glTF / the level's GL axes: (x, z, -y)."""
    return np.stack([v[..., 0], v[..., 2], -v[..., 1]], axis=-1)


def write_glb(path, positions, normals, colours, palindex, indices, extras):
    n = len(positions)
    index_type = UNSIGNED_SHORT if n < 65536 else UNSIGNED_INT
    index_bytes = indices.astype(np.uint16 if index_type == UNSIGNED_SHORT else np.uint32).tobytes()
    # Vertex attributes 4-byte aligned: colours and indices padded to 4 bytes per vertex.
    colour4 = np.zeros((n, 4), np.uint8)
    colour4[:, :3] = colours
    pal4 = np.zeros((n, 4), np.uint8)
    pal4[:, 0] = palindex
    parts = [positions.astype(np.float32).tobytes(), normals.astype(np.float32).tobytes(),
             colour4.tobytes(), pal4.tobytes(), index_bytes]
    views, blob = [], b""
    for i, data in enumerate(parts):
        view = {"buffer": 0, "byteOffset": len(blob), "byteLength": len(data),
                "target": ELEMENT_ARRAY_BUFFER if i == 4 else ARRAY_BUFFER}
        if i in (2, 3):
            view["byteStride"] = 4
        views.append(view)
        blob += data + b"\0" * (-len(data) % 4)
    accessors = [
        {"bufferView": 0, "componentType": FLOAT, "count": n, "type": "VEC3",
         "min": positions.min(0).tolist(), "max": positions.max(0).tolist()},
        {"bufferView": 1, "componentType": FLOAT, "count": n, "type": "VEC3"},
        {"bufferView": 2, "componentType": UNSIGNED_BYTE, "normalized": True, "count": n, "type": "VEC3"},
        {"bufferView": 3, "componentType": UNSIGNED_BYTE, "count": n, "type": "SCALAR"},
        {"bufferView": 4, "componentType": index_type, "count": len(indices), "type": "SCALAR"},
    ]
    gltf = {
        "asset": {"version": "2.0", "generator": "doom-3d tools/mesh_voxels.py"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"mesh": 0, "name": extras["sprite"] + extras["frame"]}],
        "meshes": [{"name": extras["sprite"] + extras["frame"], "extras": extras, "primitives": [{
            "attributes": {"POSITION": 0, "NORMAL": 1, "COLOR_0": 2, "_PALINDEX": 3},
            "indices": 4, "mode": 4, "material": 0}]}],
        "materials": [{"name": "palette", "pbrMetallicRoughness": {"metallicFactor": 0.0, "roughnessFactor": 1.0}}],
        "accessors": accessors,
        "bufferViews": views,
        "buffers": [{"byteLength": len(blob)}],
    }
    js = json.dumps(gltf, separators=(",", ":")).encode()
    js += b" " * (-len(js) % 4)
    total = 12 + 8 + len(js) + 8 + len(blob)
    with open(path, "wb") as f:
        f.write(struct.pack("<4sII", b"glTF", 2, total))
        f.write(struct.pack("<I4s", len(js), b"JSON") + js)
        f.write(struct.pack("<I4s", len(blob), b"BIN\0") + blob)


def export_sprite(name, palette, index_out):
    with open(os.path.join(VOXELS, name, f"{name}.json")) as f:
        meta = json.load(f)
    out_dir = os.path.join(MODELS, name)
    os.makedirs(out_dir, exist_ok=True)
    for letter, info in meta["frames"].items():
        if info["kind"] == "billboard":
            continue
        data = np.load(os.path.join(VOXELS, name, f"{letter}.npz"))
        corners, normals, labels = mesh(data["solid"], data["index"])
        corners = corners - data["origin"].astype(np.float32)
        positions = to_gltf(corners.reshape(-1, 3))
        nrm = np.repeat(to_gltf(normals), 4, axis=0)
        pal = np.repeat(labels, 4)
        quads = np.arange(len(labels), dtype=np.uint32)[:, None] * 4
        indices = (quads + np.array([0, 1, 2, 0, 2, 3], np.uint32)).reshape(-1)
        extras = {"sprite": name, "frame": letter, "kind": info["kind"], "fullbright": info["fullbright"],
                  "iou": info.get("iou_mean"), "units": "map units, origin at the thing's feet"}
        path = os.path.join(out_dir, f"{letter}.glb")
        write_glb(path, positions, nrm, palette[pal], pal, indices, extras)
        index_out[f"{name}/{letter}"] = {"file": os.path.relpath(path, MODELS), "triangles": len(indices) // 3,
                                         "kind": info["kind"], "fullbright": info["fullbright"]}


def main():
    palette = Wad(os.path.join(ROOT, "wads", "doom1.wad")).palette()
    names = sys.argv[1:] or sorted(d for d in os.listdir(VOXELS) if os.path.isdir(os.path.join(VOXELS, d)))
    os.makedirs(MODELS, exist_ok=True)
    index_path = os.path.join(MODELS, "index.json")
    index = {}
    if sys.argv[1:] and os.path.exists(index_path):
        with open(index_path) as f:
            index = json.load(f)
    for name in names:
        index = {k: v for k, v in index.items() if not k.startswith(name + "/")}
        export_sprite(name, palette, index)
        tris = [v["triangles"] for k, v in index.items() if k.startswith(name + "/")]
        if tris:
            print(f"{name}: {len(tris)} models, {min(tris)}-{max(tris)} triangles")
    with open(index_path, "w") as f:
        json.dump(dict(sorted(index.items())), f, indent=1)
    print(f"{len(index)} models, {sum(v['triangles'] for v in index.values())} triangles in total")


if __name__ == "__main__":
    main()
