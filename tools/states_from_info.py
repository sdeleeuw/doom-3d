#!/usr/bin/env python3
"""Parse linuxdoom-1.10/info.c into cache/states.json (task 05.1).

The engine's tables, so the model generator knows which frames belong together:
  sprites  the sprite names in order (sprnames[], index = spritenum_t)
  states   per state: name, sprite, frame (letter), fullbright, tics, action, next state
  mobjs    per thing type: name, doomednum, the state fields (spawn, see, pain, melee, missile,
           death, xdeath, raise), flags
plus, per sprite, the frames used by any state and whether one of those states is full bright.

    python3 -I tools/states_from_info.py [info.c] [out.json]
"""

import json
import os
import re
import sys

FF_FULLBRIGHT = 0x8000
FF_FRAMEMASK = 0x7FFF

MOBJ_FIELDS = ["doomednum", "spawnstate", "spawnhealth", "seestate", "seesound", "reactiontime",
               "attacksound", "painstate", "painchance", "painsound", "meleestate", "missilestate",
               "deathstate", "xdeathstate", "deathsound", "speed", "radius", "height", "mass",
               "damage", "activesound", "flags", "raisestate"]
STATE_FIELDS = ["spawnstate", "seestate", "painstate", "meleestate", "missilestate", "deathstate",
                "xdeathstate", "raisestate"]


def parse(text):
    m = re.search(r"char\s*\*\s*sprnames\[[^]]*\]\s*=\s*\{(.*?)\};", text, re.S)
    sprites = re.findall(r'"(\w{4})"', m.group(1))

    m = re.search(r"state_t\s+states\[NUMSTATES\]\s*=\s*\{(.*?)\n\};", text, re.S)
    states = []
    for line in m.group(1).splitlines():
        s = re.match(r"\s*\{SPR_(\w+),(\d+),(-?\d+),\{(\w+)\},(\w+),[^}]*\},?\s*//\s*(\w+)", line)
        if not s:
            continue
        sprite, frame, tics, action, nxt, name = s.groups()
        frame = int(frame)
        states.append({
            "name": name,
            "sprite": sprite,
            "frame": chr(ord("A") + (frame & FF_FRAMEMASK)),
            "fullbright": bool(frame & FF_FULLBRIGHT),
            "tics": int(tics),
            "action": None if action == "NULL" else action,
            "next": nxt,
        })

    m = re.search(r"mobjinfo_t\s+mobjinfo\[NUMMOBJTYPES\]\s*=\s*\{(.*)\n\};", text, re.S)
    mobjs = []
    for block in re.finditer(r"\{\s*//\s*(MT_\w+)(.*?)\n\s*\}", m.group(1), re.S):
        name, body = block.groups()
        values = [v.strip() for v in re.findall(r"^\s*([^/\n]+?),?\s*//", body, re.M)]
        if len(values) != len(MOBJ_FIELDS):
            raise ValueError(f"{name}: {len(values)} fields")
        info = dict(zip(MOBJ_FIELDS, values))
        mobj = {"name": name, "doomednum": int(info["doomednum"]), "flags": info["flags"]}
        for field in STATE_FIELDS:
            mobj[field] = info[field]
        mobjs.append(mobj)

    frames = {}
    for st in states:
        f = frames.setdefault(st["sprite"], {}).setdefault(st["frame"], {"fullbright": False, "states": []})
        f["fullbright"] |= st["fullbright"]
        f["states"].append(st["name"])
    return {"sprites": sprites, "states": states, "mobjs": mobjs, "frames": frames}


def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    src = sys.argv[1] if len(sys.argv) > 1 else os.path.join(root, "linuxdoom-1.10", "info.c")
    out = sys.argv[2] if len(sys.argv) > 2 else os.path.join(root, "cache", "states.json")
    with open(src) as f:
        data = parse(f.read())
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with open(out, "w") as f:
        json.dump(data, f, indent=1)
    print(f"{out}: {len(data['sprites'])} sprites, {len(data['states'])} states, {len(data['mobjs'])} thing types")


if __name__ == "__main__":
    main()
