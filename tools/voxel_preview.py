#!/usr/bin/env python3
"""Preview sheets for the voxel models (task 05.2): cache/voxels/NAME/preview.png.

Per frame two rows: the original sprite for rotations 1-8, then the model rendered orthographically
from the same 8 directions; and two oblique views of the model from 30 degrees above (front-left
and back-right), which show the depth no sprite has. Palette colours with a little shading from
the voxel normals so the shape reads.

    python3 -I tools/voxel_preview.py [SPRITE ...]    default: all sprites in cache/voxels
"""

import json
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import numpy as np  # noqa: E402
from PIL import Image, ImageDraw  # noqa: E402

import voxelize as V  # noqa: E402
from wad import Wad  # noqa: E402

SCALE = 3
BG = (48, 48, 56)
LIGHT = np.array([0.4, 0.5, 0.75])


def render(solid, index, origin, palette, yaw, pitch, size):
    """The model seen from direction (yaw, pitch): yaw as a sprite rotation angle (0 = from the
    front), pitch up. Returns an RGB image of `size` (w, h) with the origin at (w/2, 3h/4)."""
    sel = np.nonzero(solid)
    p = np.stack(sel, axis=-1).astype(np.float32) + 0.5 - np.array(origin, np.float32)
    cy, sy, cp, sp = math.cos(yaw), math.sin(yaw), math.cos(pitch), math.sin(pitch)
    toward = np.array([cy * cp, sy * cp, sp])
    right = np.array([-sy, cy, 0.0])
    up = np.cross(toward, right)
    w, h = size
    u = np.floor(w / 2 + p @ right).astype(int)
    v = np.floor(h * 3 / 4 - p @ up).astype(int)
    depth = p @ toward
    norm = V.normals(solid)[sel]
    shade = 0.65 + 0.35 * np.clip(norm @ (LIGHT / np.linalg.norm(LIGHT)), 0, 1)
    colour = palette[index[sel]].astype(np.float32) * shade[:, None]
    ok = (u >= 0) & (u < w) & (v >= 0) & (v < h)
    order = np.argsort(depth[ok])  # far to near: nearer voxels overwrite
    img = np.zeros((h, w, 3), np.float32) + np.array(BG, np.float32)
    uu, vv, cc = u[ok][order], v[ok][order], colour[ok][order]
    # Each voxel covers 2x2 pixels, so oblique views have no gaps between voxel centres.
    for du in (0, 1):
        for dv in (0, 1):
            img[np.minimum(vv + dv, h - 1), np.minimum(uu + du, w - 1)] = cc
    return img.clip(0, 255).astype(np.uint8)


def sprite_tile(images, entry, palette, size):
    v = V.view(images, entry)
    idx, mask, lo, to = v.index, v.mask, v.lo, v.to
    w, h = size
    img = np.zeros((h, w, 3), np.uint8) + np.array(BG, np.uint8)
    ys, xs = np.nonzero(mask)
    x = xs + int(w / 2) - lo
    y = ys + int(h * 3 / 4) - to
    ok = (x >= 0) & (x < w) & (y >= 0) & (y < h)
    img[y[ok], x[ok]] = palette[idx[ys[ok], xs[ok]]]
    return img


def preview(name, palette):
    meta, images = V.load_sprite(name)
    d = os.path.join(V.VOXELS, name)
    with open(os.path.join(d, f"{name}.json")) as f:
        vox = json.load(f)
    frames = [k for k, f in vox["frames"].items() if f["kind"] != "billboard"]
    if not frames:
        return None
    size = 0
    for k in frames:
        size = max(size, max(vox["frames"][k]["shape"]))
    w = h = size + 8
    rows = []
    for k in frames:
        data = np.load(os.path.join(d, f"{k}.npz"))
        solid, index, origin = data["solid"], data["index"], data["origin"]
        frame = meta["frames"][k]
        n = 8 if frame["rotate"] else 1
        top = [sprite_tile(images, frame["rotations"][r], palette, (w, h)) for r in range(n)]
        bottom = [render(solid, index, origin, palette, r * math.pi / 4, 0.0, (w, h)) for r in range(n)]
        extra = [render(solid, index, origin, palette, math.radians(a), math.radians(30), (w, h)) for a in (45, 225)]
        blank = np.zeros((h, w, 3), np.uint8) + np.array(BG, np.uint8)
        top += [blank] * (8 - n) + [blank, blank]
        bottom += [blank] * (8 - n) + extra
        rows.append(np.concatenate(top, 1))
        rows.append(np.concatenate(bottom, 1))
    sheet = Image.fromarray(np.concatenate(rows, 0)).resize((10 * w * SCALE, len(rows) * h * SCALE), Image.NEAREST)
    draw = ImageDraw.Draw(sheet)
    for i, k in enumerate(frames):
        f = vox["frames"][k]
        label = f"{name} {k} {f['kind']} IoU {f['iou_mean']}"
        draw.text((4, 2 * i * h * SCALE + 2), label, fill=(230, 230, 230))
    path = os.path.join(d, "preview.png")
    sheet.save(path)
    return path


def main():
    palette = Wad(os.path.join(V.ROOT, "wads", "doom1.wad")).palette()
    names = sys.argv[1:] or sorted(os.listdir(V.VOXELS))
    for name in names:
        path = preview(name, palette)
        if path:
            print(path)


if __name__ == "__main__":
    main()
