#!/usr/bin/env python3
"""Depth sprites: a depth per sprite pixel from the voxel models (task 05.4).

The engine draws the original sprite images, each pixel moved toward the viewer by its depth, so
the pixel art stays exactly as drawn while the glasses show real depth. The depth of a pixel is
the front surface of the voxel model (tools/voxelize.py) seen from that sprite's rotation, with
the registration found there, then filled in where the model misses the silhouette and smoothed.

For every sprite lump of a frame with a voxel model, cache/depth_sprites/<LUMP>.png (grey + alpha,
the lump's size and orientation): grey = 128 + DEPTH_SCALE * depth in map units toward the viewer,
positive in front of the thing's vertical axis; alpha = the sprite's mask. index.json lists the
lumps with their depth range; preview/<SPRITE>.png shows each depth image beside a view of the
relief from 40 degrees to the side.

    python3 -I tools/depth_sprites.py [SPRITE ...]    default: all sprites in cache/voxels
"""

import json
import math
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import numpy as np  # noqa: E402
from PIL import Image  # noqa: E402

import voxelize as vx  # noqa: E402
from wad import Wad  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VOXELS = os.path.join(ROOT, "cache", "voxels")
OUT = os.path.join(ROOT, "cache", "depth_sprites")

DEPTH_SCALE = 2  # grey levels per map unit: depths from -64 to +63.5
SMOOTH_PASSES = 2  # binomial 5-tap blur within the mask, against the voxels' staircase


def front_depth(solid, origin, v, rotation):
    """Per pixel of view v (as displayed), the largest depth toward the viewer of the solid voxels
    projecting there (NaN where none does)."""
    idx = np.nonzero(solid)
    p = [idx[a] + 0.5 - origin[a] for a in range(3)]
    toward, right = vx.axes(rotation)
    col = np.floor(v.lo + p[0] * right[0] + p[1] * right[1]).astype(int)
    row = np.floor(v.to - p[2]).astype(int)
    # The voxel's face toward the viewer rather than its centre.
    depth = p[0] * toward[0] + p[1] * toward[1] + 0.5
    h, w = v.mask.shape
    ok = (col >= 0) & (col < w) & (row >= 0) & (row < h)
    out = np.full(h * w, -np.inf)
    np.maximum.at(out, row[ok] * w + col[ok], depth[ok])
    out = out.reshape(h, w)
    out[np.isinf(out)] = np.nan
    return out


def fill(depth, mask):
    """Pixels of the mask without a depth take the mean of their neighbours that have one,
    growing inward from the known ones; with none known at all, 0 (flat)."""
    d = np.where(mask, depth, np.nan)
    if np.all(np.isnan(d[mask])):
        return np.where(mask, 0.0, np.nan)
    while True:
        missing = mask & np.isnan(d)
        if not missing.any():
            return d
        p = np.pad(d, 1, constant_values=np.nan)
        nb = np.stack([p[:-2, 1:-1], p[2:, 1:-1], p[1:-1, :-2], p[1:-1, 2:],
                       p[:-2, :-2], p[:-2, 2:], p[2:, :-2], p[2:, 2:]])
        known = ~np.isnan(nb)
        count = known.sum(0)
        mean = np.where(known, nb, 0).sum(0) / np.maximum(count, 1)
        grow = missing & (count > 0)
        if not grow.any():  # pieces the model doesn't reach at all: the mean depth
            d[missing] = np.nanmean(d[mask])
            return d
        d[grow] = mean[grow]


def smooth(depth, mask, passes=SMOOTH_PASSES):
    """Normalized binomial blur inside the mask."""
    k = np.array([1, 4, 6, 4, 1], np.float64)
    d = np.where(mask, depth, 0.0)
    m = mask.astype(np.float64)
    for _ in range(passes):
        for axis in (0, 1):
            pad = [(0, 0), (0, 0)]
            pad[axis] = (2, 2)
            dp, mp = np.pad(d * m, pad), np.pad(m, pad)
            n = d.shape[axis]
            sl = lambda i: tuple(slice(i, i + n) if a == axis else slice(None) for a in (0, 1))  # noqa: E731
            num = sum(k[i] * dp[sl(i)] for i in range(5))
            den = sum(k[i] * mp[sl(i)] for i in range(5))
            d = np.where(mask, num / np.maximum(den, 1e-9), 0.0)
    return np.where(mask, d, np.nan)


def relief_preview(index, mask, depth, palette, angle_deg=40, scale=3):
    """The relief seen from angle_deg to the side (viewer's right), lit flat: a check of the depth."""
    h, w = mask.shape
    rows, cols = np.nonzero(mask)
    a = math.radians(angle_deg)
    sub = 3  # samples per pixel and axis, so the turned relief has no holes
    o = (np.arange(sub) + 0.5) / sub
    du, dv = np.meshgrid(o, o)
    u = (cols[:, None] + du.reshape(1, -1)).reshape(-1)
    v = (rows[:, None] + dv.reshape(1, -1)).reshape(-1)
    z = np.repeat(depth[rows, cols], sub * sub)
    col_src = np.repeat(index[rows, cols], sub * sub)
    x = u * math.cos(a) + z * math.sin(a)
    zz = -u * math.sin(a) + z * math.cos(a)
    x0 = x.min()
    W = int(math.ceil((x.max() - x0) * scale)) + 2
    H = h * scale + 2
    img = np.zeros((H, W, 3), np.uint8)
    xi = ((x - x0) * scale).astype(int)
    yi = (v * scale).astype(int)
    order = np.argsort(zz)  # far to near: the nearest is written last
    for dy in range(scale):
        for dx in range(scale):
            img[yi[order] + dy, xi[order] + dx] = palette[col_src[order]]
    return img


def depth_image(depth, mask):
    g = np.clip(np.round(128 + DEPTH_SCALE * np.nan_to_num(depth)), 0, 255).astype(np.uint8)
    return np.stack([np.where(mask, g, 0), np.where(mask, 255, 0).astype(np.uint8)], -1)


def process(name, palette, index_out):
    meta, images = vx.load_sprite(name)
    with open(os.path.join(VOXELS, name, f"{name}.json")) as f:
        vox = json.load(f)
    tiles = []
    for letter, frame in meta["frames"].items():
        info = vox["frames"].get(letter)
        if not info or info["kind"] == "billboard":
            continue
        data = np.load(os.path.join(VOXELS, name, f"{letter}.npz"))
        solid, origin = data["solid"], data["origin"]
        entries = frame["rotations"] if frame["rotate"] else frame["rotations"][:1]
        done = set()
        # Non-mirrored uses first: a lump's depth comes from the rotation it is drawn as is.
        order = sorted(range(len(entries)), key=lambda r: entries[r]["mirror"])
        for r in order:
            entry = entries[r]
            if entry["image"] in done:
                continue
            done.add(entry["image"])
            v = vx.view(images, entry)
            if info["kind"] == "carved":
                reg = info["registration"][r]
                v = v._replace(lo=reg["leftoffset"], to=reg["topoffset"])
            d = smooth(fill(front_depth(solid, origin, v, r + 1), v.mask), v.mask)
            index = v.index
            if entry["mirror"]:  # back to the lump's own orientation
                d, index = d[:, ::-1], index[:, ::-1]
            mask = images[entry["image"]]["mask"]
            lump = images[entry["image"]]["lump"]
            Image.fromarray(depth_image(d, mask), "LA").save(os.path.join(OUT, f"{lump}.png"))
            index_out[lump] = {"sprite": name, "frame": letter, "kind": info["kind"],
                               "min": round(float(np.nanmin(d)), 2), "max": round(float(np.nanmax(d)), 2)}
            tiles.append((lump, d, mask, images[entry["image"]]["index"]))
    if tiles:
        sheet(name, tiles, palette)
    return len(tiles)


def sheet(name, tiles, palette, scale=3):
    """Per lump: the depth (bright = near) and the relief seen from the side."""
    cells = []
    for lump, d, mask, index in tiles:
        lo, hi = np.nanmin(d), np.nanmax(d)
        norm = np.where(mask, (np.nan_to_num(d) - lo) / max(hi - lo, 1e-6) * 200 + 55, 0).astype(np.uint8)
        dimg = np.stack([norm] * 3, -1).repeat(scale, 0).repeat(scale, 1)
        side = relief_preview(index, mask, d, palette, 40, scale)
        h = max(dimg.shape[0], side.shape[0])
        cell = np.zeros((h, dimg.shape[1] + side.shape[1] + 8, 3), np.uint8)
        cell[:dimg.shape[0], :dimg.shape[1]] = dimg
        cell[:side.shape[0], dimg.shape[1] + 8:] = side
        cells.append(cell)
    per_row = 4
    rows = [cells[i:i + per_row] for i in range(0, len(cells), per_row)]
    widths = [sum(c.shape[1] + 16 for c in row) for row in rows]
    heights = [max(c.shape[0] for c in row) + 16 for row in rows]
    out = np.full((sum(heights), max(widths), 3), 40, np.uint8)
    y = 0
    for row, h in zip(rows, heights):
        x = 0
        for c in row:
            out[y:y + c.shape[0], x:x + c.shape[1]] = c
            x += c.shape[1] + 16
        y += h
    os.makedirs(os.path.join(OUT, "preview"), exist_ok=True)
    Image.fromarray(out).save(os.path.join(OUT, "preview", f"{name}.png"))


def main():
    names = sys.argv[1:] or sorted(d for d in os.listdir(VOXELS) if os.path.isdir(os.path.join(VOXELS, d)))
    os.makedirs(OUT, exist_ok=True)
    palette = Wad(os.path.join(ROOT, "wads", "doom1.wad")).palette()
    index_path = os.path.join(OUT, "index.json")
    index = {}
    if os.path.exists(index_path) and sys.argv[1:]:
        with open(index_path) as f:
            index = json.load(f)
    t0 = time.time()
    total = 0
    for name in names:
        n = process(name, palette, index)
        if n:
            print(f"{name}: {n} lumps")
        total += n
    with open(index_path, "w") as f:
        json.dump(dict(sorted(index.items())), f, indent=1)
    print(f"{total} depth sprites in {time.time() - t0:.1f} s")


if __name__ == "__main__":
    main()
