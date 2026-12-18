# AGENTS.md

This file provides guidance to AI coding agents (Claude Code, OpenCode, etc.) when working with code in this repository.

## Goal

Play DOOM in real stereoscopic 3D, with head tracking, on the user's **XREAL XBX A01+** AR glasses.

This is a fork of id Software's original DOOM source release (`linuxdoom-1.10`, December 1997, GPL 2).
Milestones, in order:

1. **It runs again**: the 1997 code builds with a modern 64-bit toolchain, runs through SDL3 on
   Wayland, and plays the shareware episode with sound.
2. **DOOM on the glasses**: the original software renderer draws once per eye, side by side, with head
   yaw/pitch from the glasses' IMU. Menus and the status bar sit on a virtual screen.
3. **A real 3D world**: a GPU renderer (OpenGL ES 3) draws the level as true geometry with full 3DoF
   head tracking and correct stereo.
4. **Monsters in 3D** (dropped): models and depth maps generated from the sprites were tried (epic 05);
   the user preferred the original flat sprites.
5. **Finishing touches**: music, controls (keyboard and mouse, head aiming), comfort options and documentation.

The detailed plan, one file per task, lives in `docs/doom-3d/project-management/` (see its
`README.md` for the roadmap, decisions and the task file template). Read the relevant task file before
starting work, and keep its status up to date.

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
- `src/music/`: the OPL music player.
- `tools/`: offline tools (WAD extraction, sprite → voxel → GLB). These are Python with numpy.
- `third_party/`: vendored single-header libraries, pinned to a release tag or commit, each with its LICENSE and a line in
  `THIRD_PARTY.md`.
- `wads/`: game data. **Gitignored.** See "Game data" below.

## Commands

- Fetch game data (once): `nix-shell --run tools/fetch-wads.sh` (add `--freedoom` for the Freedoom IWADs)
- Build: `nix-shell --run make` (objects and binary in `build/`; `make -k` lists all errors)
- Build with AddressSanitizer and UBSan: `nix-shell --run 'make debug'` (into `build/debug/`); run
  it with `ASAN_OPTIONS=detect_leaks=0`, since vanilla frees nothing at exit
- Run: `./build/doom3d -iwad wads/doom1.wad`. By default (`xr_mode "auto"`) that is the glasses
  when they are connected and in 3D mode, otherwise a window on the laptop screen (`-flat` forces
  the window; `-fullscreen`, `-1`..`-6` scale)
- Run without a window (tests, agents): add `-headless`
- Check the picture without looking at the screen: `DOOM3D_SCREENSHOT=out.png
  DOOM3D_SCREENSHOT_FRAME=400 ./build/doom3d -iwad wads/doom1.wad -headless`, then view the PNG
  (`DOOM3D_SCREENSHOT_TIC=<n>` instead: at game tic n, the same game state at any frame rate)
- Check stereo without the glasses: add `-sbs` to a `-headless` screenshot run; the PNG then shows
  both eyes' 3D views side by side (960×540 each, 90° (`xr_fov_tenths`), without the 2D layer). `-eyewidth <px>`
  sets the eye resolution, `-fov <deg>` the field of view, `-eyesep <units>` exaggerates the eye
  separation (default 2 units = 63 mm)
- Play a demo as fast as possible: `-timedemo demo1` (ends with "timed N gametics", via I_Error)
- Use a throwaway config in tests so the user's `~/.doomrc` stays untouched: `-config /tmp/x.cfg`
- On the glasses (`-xr`, the default `auto`: SBS when the glasses are in 3D mode, otherwise a
  window). The `xr_*` lines in the config hold the defaults (see task 02.4);
  options override them. Agents: never test with `-xr`, `-sbs` or `-mono` while the user may be
  wearing the glasses, and always use `-flat` with a throwaway `-config`. Force with `-sbs` / `-mono`; also `-noimu`, `-ipd <mm>`, `-dist <m>`,
  `-fov <deg>`, `-display <n>`, `-headaim` (turning your head turns the player), `-scale <units per m>`
  (world scale for stereo, default 32), `-depth <factor>` (stereo strength: eyes rendered that many
  IPDs apart, default 1), `-flash <percent>` (strength of the red and yellow palette flashes on the
  glasses, default 50), `-msaa <samples>` (default 4 with the GPU renderer), `-nocrosshair` / `-crosshair`
  (aiming dot of the GPU renderer, `xr_crosshair`, default on), `-tallpixels` (stereo views
  stretched 1.2× in height, like 320x200 on a 4:3 CRT; default square pixels). Hotkeys (Home recenter, End tracking, PgUp/PgDn IPD, Insert swap eyes, Shift+Insert mono) are listed in `src/xr/xr.h`. Without glasses, `-sbs -display 0 -noimu`
  shows the stereo layout on the laptop screen (fullscreen; combine with `DOOM3D_SCREENSHOT`)
- F12 while playing saves what the window shows (both eyes on the glasses) to
  `screenshots/doom3d-NNN.png` and prints the IPD, screen distance, FOV and world scale with it
- Frames are drawn at the display rate with interpolation between the 35 Hz tics; `-tics35` turns
  that off. `DOOM3D_INTERP_FRAC=<0..1>` forces the fraction (also in `-timedemo`, for tests)
- `DOOM3D_STATS=1` prints fps, the slowest frame and the head angles every 2 s.
  `DOOM3D_FAKE_HEAD_YAW=<deg/s>` simulates a head turning steadily, `DOOM3D_FAKE_HEAD_PITCH=<deg>` and
  `DOOM3D_FAKE_HEAD_ROLL=<deg>` a head held at an angle (each implies `-headaim`; works headless, so
  `-headless -sbs` screenshots show y-shearing and overscan)
- Test the glasses module without DOOM: `nix-shell --run 'make xr-test'`, then `./build/xr_test`
  (coloured squares at 1, 3 and 8 m; same options and screenshot variable)
- The 3D view comes from the GPU renderer (epic 04, `xr_renderer "gpu"`, the default) or the
  original software renderer (`-software`, `xr_renderer "software"`). The GPU renderer needs a
  window, so test it with `-flat -noimu` and `DOOM3D_SCREENSHOT` (without `-headless`);
  `-headless`, and so the tests, always use the software renderer. In a flat window the GPU
  renderer draws as vanilla does (projection, light by depth, sprites parallel to the screen)
- Compare the two renderers: `nix-shell --run 'make all compare'`, then
  `tools/compare-renderers.sh [outdir] [maps...]` (opens a flat window per shot; percentages per
  map plus diff images, see task 04.3)
- Regression check (deterministic demo playback): `nix-shell --run 'make test'`
- Music without the game (task 06.1): `nix-shell --run 'make mus-render'`, then
  `build/mus_render wads/doom1.wad D_E1M1 /tmp/e1m1.wav 30` (WAV through the OPL player)
- Model tools (epic 05, Python with numpy and Pillow from `shell.nix`, output in `cache/`, never
  committed): `nix-shell --run 'python3 -I tools/states_from_info.py && python3 -I
  tools/extract_sprites.py'` writes `cache/states.json` and `cache/sprites/` (images, JSON and a
  contact sheet per sprite); then `python3 -I tools/voxelize.py [SPRITE ...]` and
  `python3 -I tools/voxel_preview.py [SPRITE ...]` write `cache/voxels/` (models and preview sheets);
  `python3 -I tools/mesh_voxels.py [SPRITE ...]` writes `cache/models/` (GLB per frame). Check the
  models with `nix-shell --run 'make glb-check' && build/glb_check cache/models/*/*.glb`.
  `python3 -I tools/depth_sprites.py [SPRITE ...]` writes `cache/depth_sprites/` (a depth image per
  sprite lump, from the voxels), which the GPU renderer can draw as sprites with depth (task 05.4;
  off by default since the user preferred flat sprites: `-depthsprites` or Delete to compare)

Keep these commands accurate when the build changes.

## Game data and licensing

- The code is **GPL 2** (`LICENSE.TXT`). The game data is **not**.
- Development uses the shareware `DOOM1.WAD` v1.9 (4,196,020 bytes,
  MD5 `f0cefca49926d00903cf57551d901abe`, SHA-1 `5b2e249b9c5133ec987b3ea77596381dc0d6bc1d`). It is
  fetched by a script from Debian's `doom-wad-shareware` package. The shareware license allows
  redistributing the **unmodified** file only.
- **Never commit** WAD files, or anything derived from them: extracted sprites, textures, sounds,
  generated voxel or GLB models, screenshots of game content. Generated assets go to gitignored
  directories (`wads/`, `build/`, `cache/`).
- Freedoom (`freedoom` in nixpkgs, BSD-licensed) is the license-clean alternative. Use it for
  anything that will be published, for example example images in docs.

## Git workflow

- All work happens on **one branch, `doom-3d`**, in the user's fork. `master` stays equal to id's
  original release.
- Commit **directly to `doom-3d`**. Make a commit each time a coherent step is done and builds; a task
  from `docs/doom-3d/project-management/` usually takes several commits. Update the task's
  **Status** in the same commit.
- Do **not** create feature branches, worktrees or pull requests. One agent works on the branch at a
  time, so there is nothing to merge.
- Before you start, check that `doom-3d` is checked out and the working tree is clean. If it is not
  clean, find out why before you commit anything.
- Never commit WAD files or anything derived from them (see "Game data and licensing").
- Push to `origin doom-3d` only when the user asks.

## Conventions

- **Language**: everything in the repository is in English, so others can contribute: code, code
  comments, commit messages, `AGENTS.md`, skills and the docs in `docs/doom-3d/`. The user may chat
  in Dutch; answer in the user's language, but write files in English.
- **Vanilla files**: change `linuxdoom-1.10/*` as little as needed and keep id's formatting style in
  those files. Put new subsystems in new files under `src/` instead of growing the vanilla files.
  When a vanilla function must change behaviour, prefer a small hook (a function pointer or a call
  into `src/`) over rewriting it inline.
- **Determinism**: game logic (`p_*`, `g_game.c`, `m_random.c`) must stay deterministic and
  tic-based (35 Hz). Head tracking, interpolation and stereo belong to the render side and must never
  change game state, except through `ticcmd_t` (see the head-aiming decision in the PM README). After
  touching game logic, run the demo regression test.
- **Rendering at 60 Hz**: the display runs at 60 Hz, the game at 35 tics/s. Head orientation is
  sampled per rendered frame, never per tic.
- **Comments**: compact. Explain why something is done, not what the code does.
- **Commit messages**: focus on why.
- **Verification**: when you cannot see the glasses, render a frame to PNG (screenshot env var or
  option) and inspect it. Report honestly what was and was not tested on the real glasses.
- Do not run `nixos-rebuild switch`. System changes belong in `~/Projects/nixos-config`, and the user
  applies them.
