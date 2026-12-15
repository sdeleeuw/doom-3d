#!/usr/bin/env python3
"""Voxel models from sprite silhouettes (task 05.2).

For every frame with 8 rotations: space carving. A grid with one voxel per sprite pixel (one map
unit) around the thing's origin; each rotation is an orthographic view, and a voxel is carved away
when it falls outside the silhouette in at least `k` views (not just one: the photographed models
weren't perfectly consistent). Before carving, the views are registered: id set the offsets of
every photograph by hand and the model wasn't always at the same distance from the camera, so
each view gets the shift and scale that fit the model carved from the other seven best (the front
view, rotation 1, is the anchor). Surface voxels take the palette index of the view that sees them
and faces them best. Frames with only rotation 0 become a surface of revolution when their
silhouette is symmetric about the pivot (barrels, columns, lamps) and stay billboards otherwise.

Conventions (see R_ProjectSprite and R_InstallSpriteLump, task 05.1):
  thing space: x = the thing's facing direction, y = its left, z = up, origin at its feet; one
               unit = one sprite pixel = one map unit.
  rotation r (1..8) is seen from the direction phi = (r - 1) * 45 degrees counterclockwise from x;
  the viewer's right is (-sin phi, cos phi), so a point lands in displayed column
  leftoffset + scale * dot(p, right) and row topoffset - scale * z. A mirrored rotation shows the
  image flipped within the same span: displayed column c is image column width - 1 - c.

Output per sprite NAME in cache/voxels/NAME/:
  <F>.npz   index (uint8, palette indices) and solid (bool), arrays [x, y, z]; origin: the grid
            position of the thing's origin (feet, centre), in voxels
  NAME.json per frame: kind (carved, lathe, billboard), grid size, origin, the registration per
            rotation and the silhouette IoU per rotation (the model seen from that view against
            the sprite) with its mean

    python3 -I tools/voxelize.py [-k N] [SPRITE ...]    default: all sprites in cache/sprites
"""

import argparse
import json
import math
import os
import sys
import time
from typing import NamedTuple

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import numpy as np  # noqa: E402
from PIL import Image  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SPRITES = os.path.join(ROOT, "cache", "sprites")
VOXELS = os.path.join(ROOT, "cache", "voxels")

LATHE_SYMMETRY = 0.8  # IoU of a rotation-0 silhouette with its mirror image about the pivot
SCALES = (1.0,)  # a scale per view (0.85-1.2) was tried: +0.003 IoU, not worth 8x the time
MAX_DX, MAX_DZ = 6, 4


class View(NamedTuple):
    index: np.ndarray  # palette indices as displayed (mirrored if the rotation is)
    mask: np.ndarray
    lo: int            # pivot column
    to: int            # origin row
    scale: float = 1.0  # image pixels per map unit


def load_sprite(name):
    with open(os.path.join(SPRITES, f"{name}.json")) as f:
        meta = json.load(f)
    images = {}
    for key, info in meta["images"].items():
        la = np.asarray(Image.open(os.path.join(SPRITES, name, f"{key}.idx.png")))
        images[key] = dict(info, index=la[..., 0], mask=la[..., 1] > 0)
    return meta, images


def view(images, entry):
    """The image as displayed for a rotation entry."""
    img = images[entry["image"]]
    index, mask = img["index"], img["mask"]
    if entry["mirror"]:
        index, mask = index[:, ::-1], mask[:, ::-1]
    return View(index, mask, img["leftoffset"], img["topoffset"])


def axes(rotation):
    """Unit vectors toward the viewer and to the viewer's right, in the horizontal plane."""
    phi = (rotation - 1) * math.pi / 4
    return np.array([math.cos(phi), math.sin(phi), 0.0]), np.array([-math.sin(phi), math.cos(phi)])


class Grid:
    """Voxel centres around the origin, big enough for every view of a frame."""

    def __init__(self, views):
        self.r = max(int(max(v.lo, v.mask.shape[1] - v.lo) / v.scale) for v in views) + 2
        self.up = max(int(v.to / v.scale) for v in views) + 2
        self.down = max(int(max(v.mask.shape[0] - v.to, 0) / v.scale) for v in views) + 2
        n, h = 2 * self.r, self.up + self.down
        self.shape = (n, n, h)
        x = np.arange(n) + 0.5 - self.r
        z = np.arange(h) + 0.5 - self.down
        self.px, self.py, self.pz = np.meshgrid(x, x, z, indexing="ij")
        self.origin = [self.r, self.r, self.down]

    def project(self, v, rotation, sel=None):
        """Pixel (row, col) of voxel centres (all, or those selected by an index tuple) in a view,
        the in-image flag and the depth toward the viewer."""
        px, py, pz = (self.px, self.py, self.pz) if sel is None else (self.px[sel], self.py[sel], self.pz[sel])
        toward, right = axes(rotation)
        col = np.floor(v.lo + v.scale * (px * right[0] + py * right[1])).astype(int)
        row = np.floor(v.to - v.scale * pz).astype(int)
        inside = (col >= 0) & (col < v.mask.shape[1]) & (row >= 0) & (row < v.mask.shape[0])
        depth = px * toward[0] + py * toward[1]
        return row, col, inside, depth


def silhouette_hit(v, row, col, inside):
    hit = np.zeros(row.shape, bool)
    hit[inside] = v.mask[row[inside], col[inside]]
    return hit


def carve(views, k):
    grid = Grid(views)
    misses = np.zeros(grid.shape, np.int8)
    for rot, v in enumerate(views, start=1):
        row, col, inside, _ = grid.project(v, rot)
        misses += ~silhouette_hit(v, row, col, inside)
    return grid, misses < k


def render_mask(grid, solid, v, rotation):
    """The model's silhouette in a view, on the view's image raster."""
    row, col, inside, _ = grid.project(v, rotation, np.nonzero(solid))
    out = np.zeros(v.mask.shape, bool)
    out[row[inside], col[inside]] = True
    return out


def iou(a, b):
    union = (a | b).sum()
    return float((a & b).sum() / union) if union else 1.0


def shifted(mask, dx, dz):
    """The mask moved dx columns right and dz rows up, same size."""
    out = np.zeros_like(mask)
    h, w = mask.shape
    xs, xd = (0, dx) if dx >= 0 else (-dx, 0)
    zs, zd = (dz, 0) if dz >= 0 else (0, -dz)
    cw, ch = w - abs(dx), h - abs(dz)
    if cw > 0 and ch > 0:
        out[zd:zd + ch, xd:xd + cw] = mask[zs:zs + ch, xs:xs + cw]
    return out


def align(views, k, rounds=3):
    """Registers views 2-8 against the model carved from the others: per view the scale (about
    the origin) and the shift of its offsets that fit best. Rotation 1 stays as it is."""
    views = list(views)
    for _ in range(rounds):
        moved = False
        for i in range(1, len(views)):
            v = views[i]
            others = [w if j != i else w._replace(mask=np.ones_like(w.mask)) for j, w in enumerate(views)]
            grid, solid = carve(others, k)
            best, best_iou = (v.scale, 0, 0), -1.0
            for s in SCALES:
                model = render_mask(grid, solid, v._replace(scale=s), i + 1)
                for dz in range(-MAX_DZ, MAX_DZ + 1):
                    for dx in range(-MAX_DX, MAX_DX + 1):
                        # Moving the offsets by (dx, dz) moves the model's projection the same way.
                        score = iou(shifted(model, dx, dz), v.mask)
                        if score > best_iou + 1e-9:
                            best, best_iou = (s, dx, dz), score
            s, dx, dz = best
            if (s, dx, dz) != (v.scale, 0, 0):
                views[i] = v._replace(scale=s, lo=v.lo + dx, to=v.to - dz)
                moved = True
        if not moved:
            break
    return views


def surface(solid):
    """Solid voxels with at least one empty face neighbour."""
    p = np.pad(solid, 1)
    inner = p[2:, 1:-1, 1:-1] & p[:-2, 1:-1, 1:-1] & p[1:-1, 2:, 1:-1] & p[1:-1, :-2, 1:-1] \
        & p[1:-1, 1:-1, 2:] & p[1:-1, 1:-1, :-2]
    return solid & ~inner


def normals(solid):
    """Outward normals from the gradient of a blurred occupancy."""
    f = solid.astype(np.float32)
    for axis in range(3):  # box blur 5 along each axis
        f = sum(np.roll(f, s, axis) for s in range(-2, 3)) / 5.0
    n = -np.stack(np.gradient(f), axis=-1)
    return n / np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-6)


def colour(grid, solid, views):
    """Palette index per solid voxel: from the views that see it, the one facing it best; voxels
    no view sees (between the legs, under the arms, the inside) take the nearest coloured one."""
    index = np.zeros(grid.shape, np.uint8)
    have = np.zeros(grid.shape, bool)
    sel = np.nonzero(surface(solid))
    norm = normals(solid)[sel]
    best = np.full(len(sel[0]), -2.0)
    got = np.zeros(len(sel[0]), np.uint8)
    seen = np.zeros(len(sel[0]), bool)
    for rot, v in enumerate(views, start=1):
        row, col, inside, depth = grid.project(v, rot, sel)
        # Depth buffer over the surface voxels: visible when within a voxel of the nearest.
        zbuf = np.full(v.mask.shape, -1e9)
        np.maximum.at(zbuf, (row[inside], col[inside]), depth[inside])
        visible = silhouette_hit(v, row, col, inside)
        visible[inside] &= depth[inside] >= zbuf[row[inside], col[inside]] - 1.0
        facing = norm @ axes(rot)[0]
        take = visible & (facing > best)
        best[take] = facing[take]
        got[take] = v.index[row[take], col[take]]
        seen |= take
    index[sel] = got
    have[sel] = seen
    while True:
        todo = solid & ~have
        if not todo.any():
            break
        grown = False
        for axis in range(3):
            for s in (-1, 1):
                fill = todo & np.roll(have, s, axis) & ~have
                if fill.any():
                    index[fill] = np.roll(index, s, axis)[fill]
                    have |= fill
                    grown = True
        if not grown:
            break
    return index


def lathe(v):
    """A surface of revolution from a rotation-0 silhouette: per row, the voxels whose distance from
    the axis is covered on either side of the pivot. Colour as projected from the front (the image
    column at the voxel's y), so front and back both show the sprite; where that column is
    transparent in the row, the column at the voxel's radius."""
    grid = Grid([v])
    radius = np.hypot(grid.px, grid.py)
    row = np.floor(v.to - grid.pz).astype(int)
    h, w = v.mask.shape
    row_ok = (row >= 0) & (row < h)
    rr = np.clip(row, 0, h - 1)
    solid = np.zeros(grid.shape, bool)
    for sign in (1, -1):
        col = np.floor(v.lo + sign * radius).astype(int)
        ok = row_ok & (col >= 0) & (col < w)
        solid |= ok & v.mask[rr, np.clip(col, 0, w - 1)]
    index = np.zeros(grid.shape, np.uint8)
    front = np.floor(v.lo + grid.py).astype(int)
    ok = solid & (front >= 0) & (front < w)
    fc = np.clip(front, 0, w - 1)
    ok &= v.mask[rr, fc]
    index[ok] = v.index[rr[ok], fc[ok]]
    side = np.floor(v.lo + np.where(grid.py >= 0, radius, -radius)).astype(int)
    sc = np.clip(side, 0, w - 1)
    rest = solid & ~ok & v.mask[rr, sc]
    index[rest] = v.index[rr[rest], sc[rest]]
    return grid, solid, index


def symmetry(mask, lo):
    """IoU of a silhouette with its mirror image about the pivot column."""
    w = mask.shape[1]
    mirrored = 2 * lo - 1 - np.arange(w)
    m = np.zeros_like(mask)
    ok = (mirrored >= 0) & (mirrored < w)
    m[:, ok] = mask[:, mirrored[ok]]
    return iou(mask, m)


def voxelize_sprite(name, k, out_dir):
    meta, images = load_sprite(name)
    result = {"name": name, "k": k, "frames": {}}
    d = os.path.join(out_dir, name)
    os.makedirs(d, exist_ok=True)
    for letter, frame in meta["frames"].items():
        views = [view(images, e) for e in frame["rotations"]]
        info = {"fullbright": frame.get("fullbright", False)}
        if frame["rotate"]:
            views = align(views, k)
            grid, solid = carve(views, k)
            index = colour(grid, solid, views)
            ious = [iou(render_mask(grid, solid, v, r), v.mask) for r, v in enumerate(views, start=1)]
            info.update(kind="carved",
                        registration=[{"scale": v.scale, "leftoffset": v.lo, "topoffset": v.to} for v in views],
                        iou=[round(x, 3) for x in ious], iou_mean=round(sum(ious) / 8, 3))
        else:
            v = views[0]
            sym = symmetry(v.mask, v.lo)
            info["symmetry"] = round(sym, 3)
            if sym < LATHE_SYMMETRY:
                info["kind"] = "billboard"
                result["frames"][letter] = info
                continue
            grid, solid, index = lathe(v)
            score = iou(render_mask(grid, solid, v, 1), v.mask)
            info.update(kind="lathe", iou=[round(score, 3)], iou_mean=round(score, 3))
        np.savez_compressed(os.path.join(d, f"{letter}.npz"), index=index * solid, solid=solid,
                            origin=np.array(grid.origin))
        info.update(shape=list(grid.shape), origin=grid.origin, voxels=int(solid.sum()))
        result["frames"][letter] = info
    with open(os.path.join(d, f"{name}.json"), "w") as f:
        json.dump(result, f, indent=1)
    return result


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("-k", type=int, default=2, help="carve a voxel when outside in at least k views")
    ap.add_argument("-o", default=VOXELS, help="output directory")
    ap.add_argument("sprites", nargs="*")
    args = ap.parse_args()
    names = args.sprites or sorted(f[:-5] for f in os.listdir(SPRITES) if f.endswith(".json"))
    t0 = time.time()
    for name in names:
        t = time.time()
        r = voxelize_sprite(name, args.k, args.o)
        kinds = {}
        for f in r["frames"].values():
            kinds[f["kind"]] = kinds.get(f["kind"], 0) + 1
        carved = [f["iou_mean"] for f in r["frames"].values() if f["kind"] == "carved"]
        extra = f", carved IoU {sum(carved) / len(carved):.3f}" if carved else ""
        print(f"{name}: {', '.join(f'{n} {k}' for k, n in sorted(kinds.items()))}{extra} ({time.time() - t:.1f} s)")
    print(f"{len(names)} sprites in {time.time() - t0:.0f} s")


if __name__ == "__main__":
    main()
