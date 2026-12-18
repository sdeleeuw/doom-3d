# AGENTS.md

This file provides guidance to AI coding agents (Claude Code, OpenCode, etc.) when working with code in this repository.

## Goal

Play DOOM in real stereoscopic 3D, with head tracking, on the user's **XREAL XBX A01+** AR glasses.

This is a fork of id Software's original DOOM source release (`linuxdoom-1.10`, December 1997, GPL 2).
It should stay as close to that game as possible: 3D on the glasses is the addition, modern extras are
not. It was built in these steps, all done:

1. **It runs again**: the 1997 code builds with a modern 64-bit toolchain, runs through SDL3 on
   Wayland, and plays the shareware episode with sound.
2. **DOOM on the glasses** (since replaced by milestone 3): the original software renderer draws once per eye, side by side, with head
   yaw/pitch from the glasses' IMU. Menus and the status bar sit on a virtual screen.
3. **A real 3D world**: a GPU renderer (OpenGL ES 3) draws the level as true geometry with full 3DoF
   head tracking and correct stereo.
4. **Monsters in 3D** (dropped): models and depth maps generated from the sprites were tried;
   the user preferred the original flat sprites.
5. **Finishing touches**: music, controls (keyboard and mouse, head aiming), comfort options and documentation.

Choices the user made after trying the alternatives on the glasses. Don't change them unasked:

- 90° field of view per eye (the optics show 42.2°), square pixels, the real eye distance (1× depth)
  and 32 map units per metre.
- Looking is aiming: turning the head turns the player, through `ticcmd_t`.
- Flat sprites, the weapon on the 2D panel, no crosshair, no gamepad.
- Comfort: interpolation to 60 fps, fades instead of the melt and softer flashes on the glasses, the
  3D view dimmed behind the menu, smoothly resampled sound effects.

The task files with the plan and everything learned along the way were removed when the project was
finished; commit `f754f8b` still has them in `docs/doom-3d/project-management/`.

## Hardware: the glasses

Use the **`xbx-a01-plus` skill** (`.claude/skills/xbx-a01-plus/SKILL.md`) before touching anything
that renders to the glasses or reads head tracking. In short:

- 3D mode is toggled **by hand on the glasses**. It then shows up as a 3840×1080 @ 60 Hz display named
  `Nreal 105"`. Each half is one eye at 1920×1080, with a 42.2° horizontal FOV per eye.
- The IMU (USB `3318:0442`, HID interface 1) only streams after an MCU bootstrap plus a heartbeat
  every 100 ms on interface 0. The details are in the skill.
- Only one process may drive the IMU at a time. If the user has a session running, test with head
  tracking disabled, or ask them to close it. Stop only processes you started yourself.

Tested reference code for the glasses (IMU fusion, display selection, per-eye off-axis projection)
and GPU measurements on this laptop are in `.claude/skills/xbx-a01-plus/reference/`. Port from it rather than reinventing.

## Repository layout

From id's release:

- `linuxdoom-1.10/`: the engine (game logic `p_*`, renderer `r_*`, platform layer `i_*`, WAD access
  `w_wad.c`, zone memory `z_zone.c`). Built by the top-level `Makefile`; its own `Makefile` targets
  1997 X11/OSS and is kept for reference only.
- `sndserv/`: the original separate sound server process. Replaced by `src/platform/`, not built.
- `ipx/`, `sersrc/`: DOS network drivers, historical only. Never build or modify them.

Added by this project:

- `Makefile`, `shell.nix`, `.gitignore`: the top-level build (`nix-shell --run make`), objects in `build/`.
- `src/platform/`: SDL3 replacements for `i_video.c`, `i_sound.c` and `i_system.c`.
- `src/xr/`: the glasses: display selection, stereo math and the IMU, ported from the skill's `reference/` code.
- `src/gl/`: the GPU renderer.
- `src/view3d.c`: one frame: the 3D view, and the 2D screen over it.
- `src/music/`: the OPL music player, with the chip emulator in `nuked-opl3/`: third-party code, kept
  unmodified, pinned to a commit, with its LICENSE and a line in `THIRD_PARTY.md`.
- `tools/`: scripts and small test programs (comparing the renderers, music to WAV, glasses test).
- `*.wad` in the root: game data. **Gitignored.** See "Game data" below.

## Commands

- Game data: the user supplies `doom1.wad` in the root, see "Game data" in `README.md`
- Build: `nix-shell --run make` (objects and binary in `build/`; `make -k` lists all errors)
- Build with AddressSanitizer and UBSan: `nix-shell --run 'make debug'` (into `build/debug/`); run
  it with `ASAN_OPTIONS=detect_leaks=0`, since vanilla frees nothing at exit
- Run: `./build/doom3d -iwad doom1.wad`. By default (`xr_mode "auto"`) that is the glasses
  when they are connected and in 3D mode, otherwise a window on the laptop screen (`-flat` forces
  the window; `-fullscreen`, `-1`..`-6` scale)
- Run without a window (tests, agents): add `-headless`
- Check the picture without looking at the screen: `DOOM3D_SCREENSHOT=out.png
  DOOM3D_SCREENSHOT_FRAME=400 ./build/doom3d -iwad doom1.wad -headless`, then view the PNG
  (`DOOM3D_SCREENSHOT_TIC=<n>` instead: at game tic n, the same game state at any frame rate)
- Check the GPU renderer without a window, in stereo: `SDL_VIDEO_DRIVER=offscreen ./build/doom3d -iwad
  doom1.wad -config /tmp/x.cfg -gpu -sbs -display 0 -noimu -nosound`, with `DOOM3D_SCREENSHOT`
  (1024×768, both eyes side by side). This can't reach the glasses, so it is always safe. Head
  tracking is the one thing it doesn't show
- Play a demo as fast as possible: `-timedemo demo1` (ends with "timed N gametics", via I_Error)
- Use a throwaway config in tests so the user's `~/.doomrc` stays untouched: `-config /tmp/x.cfg`
- On the glasses (`-xr`, the default `auto`: SBS when the glasses are in 3D mode, otherwise a
  window). The `xr_*` lines in the config hold the defaults;
  options override them. Agents: never test with `-xr`, `-sbs` or `-mono` while the user may be
  wearing the glasses, and always use `-flat` with a throwaway `-config`. Force with `-sbs` / `-mono`; also `-noimu`, `-ipd <mm>`, `-dist <m>`,
  `-fov <deg>`, `-display <n>`, `-headaim` (turning your head turns the player), `-scale <units per m>`
  (world scale for stereo, default 32), `-flash <percent>` (strength of the red and yellow palette flashes on the
  glasses, default 50), `-msaa <samples>` (default 4 with the GPU renderer). Hotkeys (Home recenter, End tracking, PgUp/PgDn IPD) are listed in `src/xr/xr.h`. Without glasses, `-sbs -display 0 -noimu`
  shows the stereo layout on the laptop screen (fullscreen; combine with `DOOM3D_SCREENSHOT`)
- F12 while playing saves what the window shows (both eyes on the glasses) to
  `screenshots/doom3d-NNN.png` and prints the IPD, screen distance, FOV and world scale with it
- Frames are drawn at the display rate with interpolation between the 35 Hz tics; `-tics35` turns
  that off. `DOOM3D_INTERP_FRAC=<0..1>` forces the fraction (also in `-timedemo`, for tests)
- `DOOM3D_STATS=1` prints fps, the slowest frame and the head angles every 2 s.
  `DOOM3D_FAKE_HEAD_YAW=<deg/s>` simulates a head turning steadily as game input (implies `-headaim`)
- Test the glasses module without DOOM: `nix-shell --run 'make xr-test'`, then `./build/xr_test`
  (coloured squares at 1, 3 and 8 m; same options and screenshot variable)
- The 3D view comes from the GPU renderer (`xr_renderer "gpu"`, the default) or the
  original software renderer (`-software`, `xr_renderer "software"`), which is mono: on the glasses
  it shows the original picture on the virtual screen. `-headless` always means the software
  renderer; test the GPU renderer offscreen (above) or with `-flat -noimu`. In a flat window the GPU
  renderer draws as vanilla does (projection, light by depth, sprites parallel to the screen)
- Compare the two renderers: `nix-shell --run 'make all compare'`, then
  `tools/compare-renderers.sh [outdir] [maps...]` (opens a flat window per shot; percentages per
  map plus diff images)
- Regression check (deterministic demo playback): `nix-shell --run 'make test'`
- Music without the game: `nix-shell --run 'make mus-render'`, then
  `build/mus_render doom1.wad D_E1M1 /tmp/e1m1.wav 30` (WAV through the OPL player)

Keep these commands accurate when the build changes.

## Game data and licensing

- The code is **GPL 2** (`LICENSE.TXT`). The game data is **not**.
- Development uses the shareware `DOOM1.WAD` v1.9 (4,196,020 bytes,
  MD5 `f0cefca49926d00903cf57551d901abe`, SHA-1 `5b2e249b9c5133ec987b3ea77596381dc0d6bc1d`). It is
  not in the repository; the user supplies it (for example from Debian's `doom-wad-shareware`
  package). The shareware license allows redistributing the **unmodified** file only.
- **Never commit** WAD files, or anything derived from them: extracted sprites, textures, sounds,
  screenshots of game content. Generated assets go to gitignored
  directories (`build/`, `cache/`).
- Freedoom (`freedoom` in nixpkgs, BSD-licensed) is the license-clean alternative. Use it for
  anything that will be published, for example example images in docs.

## Git workflow

- All work happens on **one branch, `doom-3d`**, in the user's fork. `master` stays equal to id's
  original release.
- Commit **directly to `doom-3d`**. Make a commit each time a coherent step is done and builds.
- Do **not** create feature branches, worktrees or pull requests. One agent works on the branch at a
  time, so there is nothing to merge.
- Before you start, check that `doom-3d` is checked out and the working tree is clean. If it is not
  clean, find out why before you commit anything.
- Never commit WAD files or anything derived from them (see "Game data and licensing").
- Push to `origin doom-3d` only when the user asks.

## Conventions

- **Language**: everything in the repository is in English, so others can contribute: code, code
  comments, commit messages, `AGENTS.md`, skills and docs. The user may chat
  in Dutch; answer in the user's language, but write files in English.
- **Vanilla files**: change `linuxdoom-1.10/*` as little as needed and keep id's formatting style in
  those files. Put new subsystems in new files under `src/` instead of growing the vanilla files.
  When a vanilla function must change behaviour, prefer a small hook (a function pointer or a call
  into `src/`) over rewriting it inline.
- **Determinism**: game logic (`p_*`, `g_game.c`, `m_random.c`) must stay deterministic and
  tic-based (35 Hz). Head tracking, interpolation and stereo belong to the render side and must never
  change game state, except through `ticcmd_t`. After
  touching game logic, run the demo regression test.
- **Rendering at 60 Hz**: the display runs at 60 Hz, the game at 35 tics/s. Head orientation is
  sampled per rendered frame, never per tic.
- **Comments**: compact. Explain why something is done, not what the code does.
- **Commit messages**: focus on why.
- **Verification**: when you cannot see the glasses, render a frame to PNG (screenshot env var or
  option) and inspect it. Report honestly what was and was not tested on the real glasses.
- Do not run `nixos-rebuild switch`. System changes belong in `~/Projects/nixos-config`, and the user
  applies them.
