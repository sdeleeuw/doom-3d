# 05.1 — Sprite extraction

**Status:** done · **Size:** M · **Depends on:** 01.3

> **Removed on 2026-12-18.** The sprites stay flat (decision B7), so the code and tools described here
> are no longer in the repository. Commit `98069d6` is the last one that has them.

## Goal
A Python tool that reads the WAD and writes every sprite frame and rotation as images plus metadata
into `cache/`. This is the input for the voxel generator. Nothing generated goes into git.

## Background
- WAD format: header (`IWAD`, number of lumps, directory offset), directory of 16-byte entries
  (offset, size, 8-character name). See `w_wad.c`.
- Sprites are the lumps between `S_START` and `S_END`. A lump name is `NNNNFR` or `NNNNFRfr`:
  4-character sprite name, frame letter `F`, rotation `R` (0 = same image for all angles, 1–8 = the
  angle in 45° steps, 1 = facing the viewer). The optional second pair `fr` means: the same image,
  mirrored, for frame `f` rotation `r` (for example `TROOA2A8`). See `r_things.c:R_InstallSpriteLump`.
- Patch format: width, height, `leftoffset`, `topoffset`, a column offset table, then per column a
  list of posts (`topdelta`, length, pixels), ended by 0xFF. Pixels are palette indices.
- `info.c` links sprites to mobj types and states (`states[]`: sprite, frame,
  `FF_FULLBRIGHT`, duration, next state). This gives the animation sequences per monster.
- The shareware WAD only contains the sprites used in episode 1. Code must handle missing sprites.

## Approach
1. `tools/wad.py`: a small reader (directory, lump by name, markers, `PLAYPAL`, patch decoding to a
   numpy array of indices plus a mask). No external WAD libraries.
2. `tools/extract_sprites.py`:
   - per sprite and frame: an 8-entry rotation table (image + mirrored flag), or one image for
     rotation 0;
   - write `cache/sprites/<NAME>/<F><R>.png` (RGBA via PLAYPAL, for looking at),
     `<F><R>.idx.png` (indices + alpha) and `<NAME>.json` (sizes, offsets, rotation table, mirror flags,
     full-bright frames taken from `info.c`);
   - a contact sheet per sprite (`cache/sprites/<NAME>/sheet.png`) with all frames and rotations.
3. `tools/states_from_info.py`: parse `info.c` (`states[]` and `mobjinfo[]` initializers) into
   `cache/states.json`, so the generator knows which frames belong together.
4. Use `python3 -I` with numpy and Pillow from `shell.nix`.

## Files
- new: `tools/wad.py`, `tools/extract_sprites.py`, `tools/states_from_info.py`

## Acceptance criteria
- [x] All sprites of `DOOM1.WAD` are extracted; the count matches the number of lumps between
      `S_START` and `S_END`.
- [x] Contact sheets of `TROO` (imp) and `POSS` (zombieman) show 8 consistent rotations per walking
      frame, mirrored pairs correct.
- [x] Offsets in the JSON match the values the engine uses (check a few with a debug print in
      `R_InitSpriteDefs`).
- [x] `git status` stays clean after running the tool.

## Risks and notes
- The tool also works with Freedoom WADs. Use that for anything that needs to be published, such as
  example images in the README.

## Progress
- 2026-12-15, done:
  - `shell.nix` gained Python 3 with numpy and Pillow. The tools add their own directory to
    `sys.path`, since `python3 -I` leaves it out.
  - `tools/wad.py`: directory, lump by name (the last one, like `W_GetNumForName`), the lumps
    between two markers, `PLAYPAL`, patch decoding to indices plus mask.
  - `tools/states_from_info.py` → `cache/states.json`: 138 sprite names, 967 states, 137 thing types
    (the same counts as the enums in `info.h`), plus per sprite and frame the states that use it and
    whether one of them is full bright.
  - `tools/extract_sprites.py` → `cache/sprites/`: for `doom1.wad` 483 lumps between `S_START` and
    `S_END`, 483 images, 61 sprites (77 names of `info.c` are registered-only). Per image `.png`
    (RGBA) and `.idx.png` (L = palette index, A = coverage); per sprite `NAME.json` and
    `sheet.png`. The sheets align every image on the pivot column and the origin row. Takes
    3 seconds.
  - Rotation tables as `R_InstallSpriteLump`: rotation 1 faces the viewer, then 45° steps; a
    mirrored entry is the image drawn mirrored within the same span, so its pivot stays
    `leftoffset` columns from its left edge (`R_ProjectSprite` subtracts the same offset either
    way). The voxel generator has to use the same convention.
  - Checked: the `TROO` and `POSS` sheets show 8 consistent rotations per walking frame, the
    mirrored 6–8 matching 4–2. Offsets of POSSA1, TROOA2A8, BAR1A0 and PLAYN0 equal those printed
    by a temporary debug line in `R_InitSpriteLumps` (18/50, 17/50, 10/28, 27/9). Full bright
    follows `info.c`: PLAY F is, POSS F (the zombieman firing) is not, as in vanilla.
