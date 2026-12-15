#!/usr/bin/env python3
"""Extract every sprite frame and rotation from a WAD into cache/sprites/ (task 05.1).

Per sprite NAME (4 letters) in cache/sprites/NAME/:
  <F><R>.png       the lump as RGBA through palette 0, for looking at
  <F><R>.idx.png   the lump as palette indices (L) with coverage (A), for the voxel generator
  sheet.png        a contact sheet: a row per frame, rotations 1-8 (or the single rotation 0),
                   aligned on the pivot and the origin, mirrored where the engine mirrors
and cache/sprites/NAME.json:
  images   per lump image: lump name, width, height, leftoffset, topoffset
  frames   per frame letter: rotate (false for rotation 0), rotations (8 entries, rotation 1 to 8
           = 0°, 45° ... clockwise seen from above, 1 facing the viewer: image + mirror flag),
           fullbright and the states using the frame (from cache/states.json)

Rotations as R_InstallSpriteLump: "NNNNFR" is rotation R of frame F; an optional "fr" pair is the
same image mirrored for frame f, rotation r; rotation 0 serves all 8. A mirrored image is drawn
mirrored within the same screen span as the original (R_ProjectSprite subtracts the same
leftoffset), so its pivot stays leftoffset columns from its left edge.

    python3 -I tools/extract_sprites.py [wad] [outdir]   defaults: wads/doom1.wad, cache/sprites
Run tools/states_from_info.py first for the full-bright flags and state names.
"""

import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import numpy as np  # noqa: E402
from PIL import Image, ImageDraw  # noqa: E402

from wad import Wad, decode_patch  # noqa: E402

SHEET_SCALE = 2
SHEET_BG = (48, 48, 56, 255)
LABEL_H = 12


def rgba(patch, palette):
    out = np.zeros((patch.height, patch.width, 4), np.uint8)
    out[..., :3] = palette[patch.index]
    out[..., 3] = np.where(patch.mask, 255, 0)
    return out


def install(frames, name, lump_image, frame, rotation, mirror):
    """R_InstallSpriteLump: frame letter, rotation digit, mirrored."""
    entry = frames.setdefault(frame, {"rotate": None, "rotations": [None] * 8})
    if rotation == 0:
        if entry["rotate"] is True:
            raise ValueError(f"{name}{frame}: rotation 0 and rotations 1-8")
        entry["rotate"] = False
        entry["rotations"] = [{"image": lump_image, "mirror": mirror} for _ in range(8)]
        return
    if entry["rotate"] is False:
        raise ValueError(f"{name}{frame}: rotations 1-8 and rotation 0")
    entry["rotate"] = True
    entry["rotations"][rotation - 1] = {"image": lump_image, "mirror": mirror}


def contact_sheet(name, frames, images, pixels):
    # A common frame for all cells: the pivot at the same column, the origin on the same row.
    left = max(images[i]["leftoffset"] for i in images)
    right = max(images[i]["width"] - images[i]["leftoffset"] for i in images)
    up = max(images[i]["topoffset"] for i in images)
    down = max(images[i]["height"] - images[i]["topoffset"] for i in images)
    cell_w, cell_h = max(left + right, 24) + 4, up + down + 4
    cols = max(8 if f["rotate"] else 1 for f in frames.values())
    letters = sorted(frames)
    sheet = Image.new("RGBA", (cols * cell_w * SHEET_SCALE, len(letters) * (cell_h * SHEET_SCALE + LABEL_H)),
                      SHEET_BG)
    draw = ImageDraw.Draw(sheet)
    for row, letter in enumerate(letters):
        frame = frames[letter]
        for col in range(8 if frame["rotate"] else 1):
            r = frame["rotations"][col]
            img = images[r["image"]]
            px = pixels[r["image"]]
            if r["mirror"]:
                px = px[:, ::-1]
            tile = Image.fromarray(px, "RGBA")
            x = col * cell_w + 2 + left - img["leftoffset"]
            y = 2 + up - img["topoffset"]
            ox, oy = col * cell_w * SHEET_SCALE, row * (cell_h * SHEET_SCALE + LABEL_H)
            sheet.alpha_composite(tile.resize((tile.width * SHEET_SCALE, tile.height * SHEET_SCALE), Image.NEAREST),
                                  (ox + (x - col * cell_w) * SHEET_SCALE, oy + LABEL_H + y * SHEET_SCALE))
            label = f"{letter}{col + 1 if frame['rotate'] else 0}" + (" m" if r["mirror"] else "")
            draw.text((ox + 2, oy), label, fill=(220, 220, 220, 255))
            # The pivot column and the origin row, faintly.
            cx = ox + (2 + left) * SHEET_SCALE
            cy = oy + LABEL_H + (2 + up) * SHEET_SCALE
            draw.line([(cx, oy + LABEL_H), (cx, oy + LABEL_H + cell_h * SHEET_SCALE - 1)], fill=(90, 90, 110, 255))
            draw.line([(ox, cy), (ox + cell_w * SHEET_SCALE - 1, cy)], fill=(90, 90, 110, 255))
    return sheet


def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    wad_path = sys.argv[1] if len(sys.argv) > 1 else os.path.join(root, "wads", "doom1.wad")
    out = sys.argv[2] if len(sys.argv) > 2 else os.path.join(root, "cache", "sprites")
    states_path = os.path.join(root, "cache", "states.json")
    states = None
    if os.path.exists(states_path):
        with open(states_path) as f:
            states = json.load(f)
    else:
        print(f"note: {states_path} missing (run tools/states_from_info.py): no full-bright flags")

    wad = Wad(wad_path)
    palette = wad.palette()
    lumps = wad.between("S_START", "S_END")
    sprites = {}  # name -> {"images": {...}, "frames": {...}, "pixels": {...}}
    for i, lump in lumps:
        if len(lump) < 6:
            continue
        name = lump[:4]
        sp = sprites.setdefault(name, {"images": {}, "frames": {}, "pixels": {}})
        patch = decode_patch(wad.data(i))
        image = lump[4:6]
        sp["images"][image] = {"lump": lump, "width": patch.width, "height": patch.height,
                               "leftoffset": patch.leftoffset, "topoffset": patch.topoffset}
        sp["pixels"][image] = (patch, rgba(patch, palette))
        install(sp["frames"], name, image, lump[4], int(lump[5]), False)
        if len(lump) >= 8:
            install(sp["frames"], name, image, lump[6], int(lump[7]), True)

    os.makedirs(out, exist_ok=True)
    written = 0
    for name, sp in sorted(sprites.items()):
        for letter, frame in sp["frames"].items():
            missing = [r + 1 for r, e in enumerate(frame["rotations"]) if e is None]
            if missing:
                raise ValueError(f"{name}{letter}: rotations {missing} missing")
            info = (states or {}).get("frames", {}).get(name, {}).get(letter)
            frame["fullbright"] = bool(info and info["fullbright"])
            frame["states"] = info["states"] if info else []
        d = os.path.join(out, name)
        os.makedirs(d, exist_ok=True)
        for image, (patch, px) in sp["pixels"].items():
            Image.fromarray(px, "RGBA").save(os.path.join(d, f"{image}.png"))
            la = np.stack([patch.index, np.where(patch.mask, 255, 0).astype(np.uint8)], axis=-1)
            Image.fromarray(la, "LA").save(os.path.join(d, f"{image}.idx.png"))
            written += 1
        contact_sheet(name, sp["frames"], sp["images"], {k: v[1] for k, v in sp["pixels"].items()}).save(
            os.path.join(d, "sheet.png"))
        meta = {"name": name,
                "number": states["sprites"].index(name) if states and name in states["sprites"] else None,
                "images": sp["images"],
                "frames": {k: sp["frames"][k] for k in sorted(sp["frames"])}}
        with open(os.path.join(out, f"{name}.json"), "w") as f:
            json.dump(meta, f, indent=1)

    missing = [s for s in (states or {}).get("sprites", []) if s not in sprites]
    print(f"{wad_path}: {len(lumps)} lumps between S_START and S_END, {written} images written, "
          f"{len(sprites)} sprites")
    if missing:
        print(f"{len(missing)} sprites of info.c not in this WAD: {' '.join(missing)}")
    if written != len(lumps):
        sys.exit(f"error: {len(lumps) - written} lumps not extracted")


if __name__ == "__main__":
    main()
