"""Minimal WAD reader for the model tools (epic 05). No external WAD libraries.

    w = Wad("wads/doom1.wad")
    w.lump("PLAYPAL")                 # bytes of the last lump with that name, like W_GetNumForName
    w.between("S_START", "S_END")     # [(index, name), ...] strictly between the markers
    w.palette()                       # (256, 3) uint8, palette 0
    decode_patch(w.data(i))           # Patch: width, height, offsets, indices and mask

Formats as in w_wad.c (header, 16-byte directory entries) and r_data.c / r_defs.h (patch_t and
its column posts).
"""

import struct
from dataclasses import dataclass

import numpy as np


@dataclass
class Patch:
    width: int
    height: int
    leftoffset: int  # columns from the patch's left edge to the thing's centre
    topoffset: int   # rows from the patch's top edge to the thing's origin (its feet for things)
    index: np.ndarray  # (height, width) uint8 palette indices, 0 where transparent
    mask: np.ndarray   # (height, width) bool, True where a post covers the pixel


class Wad:
    def __init__(self, path):
        with open(path, "rb") as f:
            self.bytes = f.read()
        ident, count, offset = struct.unpack_from("<4sii", self.bytes, 0)
        if ident not in (b"IWAD", b"PWAD"):
            raise ValueError(f"{path}: not a WAD ({ident!r})")
        self.lumps = []  # (name, file offset, size)
        for i in range(count):
            pos, size, name = struct.unpack_from("<ii8s", self.bytes, offset + 16 * i)
            self.lumps.append((name.split(b"\0", 1)[0].decode("ascii").upper(), pos, size))

    def index(self, name):
        """Index of the last lump called `name` (later lumps override earlier ones)."""
        name = name.upper()
        for i in range(len(self.lumps) - 1, -1, -1):
            if self.lumps[i][0] == name:
                return i
        raise KeyError(name)

    def data(self, i):
        _, pos, size = self.lumps[i]
        return self.bytes[pos:pos + size]

    def lump(self, name):
        return self.data(self.index(name))

    def between(self, start, end):
        """The lumps strictly between two markers, as R_InitSpriteLumps counts them."""
        first, last = self.index(start) + 1, self.index(end)
        return [(i, self.lumps[i][0]) for i in range(first, last)]

    def palette(self, n=0):
        raw = self.lump("PLAYPAL")
        return np.frombuffer(raw, np.uint8, 768, 768 * n).reshape(256, 3).copy()


def decode_patch(raw):
    width, height, left, top = struct.unpack_from("<hhhh", raw, 0)
    index = np.zeros((height, width), np.uint8)
    mask = np.zeros((height, width), bool)
    for x in range(width):
        (pos,) = struct.unpack_from("<i", raw, 8 + 4 * x)
        while raw[pos] != 0xFF:
            topdelta, length = raw[pos], raw[pos + 1]
            pixels = np.frombuffer(raw, np.uint8, length, pos + 3)
            y0, y1 = topdelta, min(topdelta + length, height)
            index[y0:y1, x] = pixels[:y1 - y0]
            mask[y0:y1, x] = True
            pos += length + 4
    return Patch(width, height, left, top, index, mask)
