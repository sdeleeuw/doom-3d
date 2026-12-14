# 01.6 — Demo regression tests

**Status:** done · **Size:** M · **Depends on:** 01.3, 01.4

## Goal
An automated test (`make test`) that shows the game logic still works exactly like the original
after changes. In addition, optional image comparison for the software renderer.

## Background
- DOOM is **deterministic**: a demo (`DEMO1..3` in the WAD, or a `.lmp`) contains only
  `ticcmd_t`s per tic. With the same engine it always plays back exactly the same. Any change in
  game logic, random order (`m_random.c`) or fixed-point arithmetic causes a **desync**: the player
  then walks into something.
- `-timedemo demo1` plays a demo as fast as possible and reports the time. `-playdemo` plays at
  normal speed.
- `G_CheckDemoStatus` is called at the end of a demo.
- Chocolate Doom (nixpkgs) plays the same demos identically to the original. Use it as an
  independent reference for the final state.

## Approach
1. Add `-statdump <file>` (also exists in Chocolate Doom). At the end of a demo it writes out
   the final state: per player position (`x,y,z`), `angle`, health, ammo, kills, items,
   secrets, level number and tic count, plus a hash over all mobj positions and states.
2. `make test`: play `demo1..3` headless (`-timedemo -nodraw` or an SDL dummy video driver), and
   compare the statdump with the files in `tests/expected/`.
3. Create the expected values once with the first working build (after 01.2), and check them
   against Chocolate Doom where possible (same final position and kills). Document in `tests/README.md` how they
   were created.
   - Those files contain only numbers, no WAD content, so they may go in git.
4. Optional, for epic 03: `-shotat <tic>` writes the 8-bit frame of that tic as PNG. A
   reference set in `cache/` (gitignored, because it is game content) enables pixel comparison of the
   software renderer.
5. Document in `AGENTS.md` that `make test` must pass after every change to `p_*`, `g_game.c`, `m_random.c`,
   `tables.c` or `info.c`.

## Files
- `linuxdoom-1.10/g_game.c` (statdump hook), `d_main.c` (option)
- new: `tests/run-demos.sh`, `tests/expected/demo{1,2,3}.txt`, `tests/README.md`

## Acceptance criteria
- [x] `make test` runs the three demos in < 30 s, without a window, and reports pass or a per-field
      difference.
- [x] A deliberately introduced change in `P_Random` makes the test fail.
- [ ] The final state of demo1 matches Chocolate Doom.

## Risks and notes
- The shareware demos were recorded with version 1.9. If the version byte doesn't match,
  `G_DoPlayDemo` refuses the demo ("Demo is from a different game version"). Check that `VERSION` in `doomdef.h`
  is 109 or that the check is correct.

## Result
- `-statdump <file>` (`src/statdump.c`, called from `G_CheckDemoStatus`), `tests/run-demos.sh`
  (`--update` to re-record), `make test`, `tests/expected/demo{1,2,3}.txt`, `tests/README.md`.
- All three demos run in about 2 s together. Identical over repeated runs and between the `-O2` build
  and the `-Og` sanitizer build. A one-character change in `P_Random` fails all three.
- `M_Random`'s index is left out of the dump: menus, sound and the screen wipe use it depending on
  real time, so it is not game state.
- Deviation: the Chocolate Doom comparison could not be automated. Its `-statdump` only records
  finished levels, and these demos end mid-level (all three with the player's death). A manual,
  visual comparison is described in `tests/README.md`; that criterion stays open until someone
  has done it.
- The `-shotat` option from the plan is covered by `DOOM3D_SCREENSHOT_FRAME` (01.4).
