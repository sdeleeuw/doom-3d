# 01.6 — Demo regression tests

**Status:** open · **Size:** M · **Depends on:** 01.3, 01.4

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
- [ ] `make test` runs the three demos in < 30 s, without a window, and reports pass or a per-field
      difference.
- [ ] A deliberately introduced change in `P_Random` makes the test fail.
- [ ] The final state of demo1 matches Chocolate Doom.

## Risks and notes
- The shareware demos were recorded with version 1.9. If the version byte doesn't match,
  `G_DoPlayDemo` refuses the demo ("Demo is from a different game version"). Check that `VERSION` in `doomdef.h`
  is 109 or that the check is correct.
