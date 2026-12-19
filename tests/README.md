# Tests

## Demo regression test (`make test`)

DOOM is deterministic: a demo only stores the player's inputs per tic, and the same engine always
turns them into exactly the same game. `tests/run-demos.sh` plays `demo1`–`demo3` from the
shareware `DOOM1.WAD` with `-timedemo` and `-headless`, and writes the final game state with
`-statdump` (see `src/statdump.c`):

- game tic, episode, map, skill, level time, the game RNG index (`prndindex`);
- per player: position, angle, health, armour, ammo, weapons, kills, items, secrets;
- a hash over all map objects (position, momentum, angle, type, health, flags, state, tics) and one
  over all sectors (floor, ceiling, light, special).

The result must match `tests/expected/demoN.txt` exactly. Run it after every change to game logic
(`p_*.c`, `g_game.c`, `m_random.c`, `tables.c`, `info.c`, `m_fixed.c`) and after compiler or flag
changes. It takes a few seconds.

```sh
make test                                              # release build
ASAN_OPTIONS=detect_leaks=0 tests/run-demos.sh build/debug/doom-3d   # with sanitizers
tests/run-demos.sh --update                            # only after an intended change; explain it
```

The expected files contain only numbers and hashes, no game data, so they may be committed.

### Interpolation keeps the game unchanged (`demo3 (interpolated)`)

demo3 is played with every frame rendered halfway between two tics
(`DOOM3D_INTERP_FRAC=0.5`) and must end in the same state as `tests/expected/demo3.txt`. That proves
the interpolation only changes positions while rendering and puts the real ones back.

### The GPU renderer keeps the game unchanged (`demo3 (GPU renderer, stereo)`)

The tests above use `-headless`, which always means the original software renderer. This one plays
demo3 with the GPU renderer, side by side and interpolated, as on the glasses. SDL's offscreen video
driver (`SDL_VIDEO_DRIVER=offscreen`) provides OpenGL ES without opening a window, and can't reach
the glasses. Where that isn't available the test says SKIP.

### Head tracking through the ticcmd (`headtrack`)

The last check in `make test` records a short E1M1 demo (`-record`) while a simulated head turns at
40°/s (`DOOM3D_FAKE_HEAD_YAW=40`, which also enables head aim), then plays it back without one. The
two state dumps must be identical and the player must have turned. That proves head tracking only
enters the game through `ticcmd.angleturn`. This part runs in real time (about 4 s) and
has no expected file, because what gets recorded depends on wall-clock timing.

### Saving and loading (`savegame`)

A small made-up demo walks a few steps in E1M1 and saves; the savegame must load in a new process with
the same player, map and number of objects. The same file with a changed map number must be refused:
savegames from another WAD used to crash the game.

## How the expected values were made

Recorded on 2026-12-14 with the first 64-bit build that ran, GCC 16.2, `-O2`.
Evidence that they reflect the original game:

- three consecutive runs give identical output;
- the `-Og` build with AddressSanitizer and UBSan gives the same output as the `-O2` build, so no
  result depends on undefined behaviour or the optimizer;
- deliberately changing `P_Random` makes all three demos fail;
- the demos play through with plausible outcomes. All three end with the player dead: demo1 on
  E1M5 after 61 of 91 kills, demo2 on E1M3 after 41 of 74, demo3 on E1M7 after 20 of 84.

An automatic comparison with Chocolate Doom was not possible: its `-statdump` only records levels
that are finished, and these demos end mid-level. To compare by eye, play the same demo in both
and check that they end the same way (the player dies at the end, at the same spot):

```sh
./build/doom-3d -iwad doom1.wad -playdemo demo1
chocolate-doom -iwad doom1.wad -playdemo demo1
```
