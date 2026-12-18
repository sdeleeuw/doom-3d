# DOOM 3D — Project Plan

Goal: make the original DOOM (id Software, `linuxdoom-1.10`) playable in **true stereoscopic 3D
with head tracking** on the XREAL XBX A01+ glasses.

This document is the overview. Each task has its own file:
`<nr>-<epic>/<nr>-<task>.md`. Hardware details of the glasses are in the skill
`.claude/skills/xbx-a01-plus/SKILL.md`. Conventions for anyone working on the code are in `AGENTS.md`.

## Starting point

- **Code**: id's release of 23 December 1997. It contains 45,000 lines of C, an X11 video layer, OSS
  sound via a separate `sndserv` process and a 320×200 software renderer with an 8-bit palette.
- **No longer builds.** A trial build with current GCC on 64-bit (in `/tmp`, not in the repo)
  stops on:
  - `errnos.h`, a header that no longer exists;
  - pointers stored in an `int` (`m_misc.c`, `r_data.c`, `r_draw.c`, `p_saveg.c`,
    `d_net.c`).
- **The glasses are fully figured out**: SBS output, off-axis stereo and the IMU protocol with the
  MCU heartbeat. Tested reference code, with GPU measurements on this laptop (Intel Iris Xe), is in
  `.claude/skills/xbx-a01-plus/reference/`.
- **Game data**: the shareware `DOOM1.WAD` 1.9 is legal and free, and Debian distributes it. Freedoom
  (BSD) is a free alternative and is in nixpkgs.

## Roadmap

| Epic | What | Milestone on completion |
|---|---|---|
| [01 Foundation](01-foundation/) | modern build, 64-bit, SDL3, sound, WAD, regression tests | **M1 — "Runs again"**: shareware playable in a window on the laptop |
| [02 Glasses integration](02-glasses-integration/) | XR module, SBS output, head tracking, settings | — (basis for 03 and 04) |
| [03 Stereo software renderer](03-stereo-software-renderer/) | original renderer per eye, high resolution, head motion, 60 Hz | **M2 — "DOOM on the glasses"**: first real 3D experience |
| [04 GPU renderer](04-gpu-renderer/) | level as real 3D geometry in OpenGL ES 3 | **M3 — "A real 3D world"**: look around freely, correct depth |
| [05 3D models from sprites](05-3d-models-from-sprites/) | convert sprites to voxel/mesh models | ~~M4 — "Monsters in 3D"~~ dropped: sprites stay flat (B7) |
| [06 Finishing](06-finishing/) | music, controls, comfort, documentation | **M5 — "Done"** (reached 2026-12-18) |

### Order and dependencies

```
01-foundation ──► 02-glasses-integration ──► 03-stereo-software-renderer   (M2)
      │                      │
      │                      └──────────► 04-gpu-renderer ──► 05-3d-models   (M3, M4)
      └──► 06-01 music (can run in parallel from M1)
```

- Epic 03 looks redundant next to epic 04, but it is a deliberate **quick intermediate step**. With
  relatively little work you get DOOM in stereo on the glasses. That lets you test early what is
  expensive to change later in epic 04: scale, eye separation, FOV, comfort and the coupling between
  head and player. Afterwards the software renderer remains the reference to compare the GPU renderer
  against. (2026-12-18: that reference is the original 320x200 renderer; the stereo version of epic 03
  was removed, the GPU renderer having replaced it.)
- Within an epic, tasks are listed in the order you carry them out. Exceptions are noted in the task
  file under "Depends on".

### Tasks

**01 Foundation**
1. [Build system and Nix environment](01-foundation/01-build-system-and-nix.md)
2. [64-bit and modern compiler](01-foundation/02-64-bit-and-modern-compiler.md)
3. [Fetching WAD files](01-foundation/03-wad-files.md)
4. [SDL3 platform layer: video, input, time](01-foundation/04-sdl3-platform-layer.md)
5. [Sound effects via SDL3](01-foundation/05-sound-effects.md)
6. [Demo regression tests](01-foundation/06-demo-regression-tests.md)

**02 Glasses integration**
1. [Shared XR module](02-glasses-integration/01-shared-xr-module.md)
2. [SBS output on the glasses](02-glasses-integration/02-sbs-output.md)
3. [Head tracking](02-glasses-integration/03-head-tracking.md)
4. [Settings and calibration](02-glasses-integration/04-settings-and-calibration.md)

**03 Stereo software renderer**
1. [Per-eye rendering](03-stereo-software-renderer/01-per-eye-rendering.md)
2. [Higher resolution and correct FOV](03-stereo-software-renderer/02-higher-resolution-and-fov.md)
3. [Head motion in the software renderer](03-stereo-software-renderer/03-head-motion.md)
4. [60 Hz and interpolation](03-stereo-software-renderer/04-60hz-and-interpolation.md)
5. [2D screens on a virtual screen](03-stereo-software-renderer/05-2d-screens-virtual-screen.md)

**04 GPU renderer**
1. [Walls](04-gpu-renderer/01-walls.md)
2. [Floors and ceilings](04-gpu-renderer/02-floors-and-ceilings.md)
3. [Textures, palette and light](04-gpu-renderer/03-textures-palette-and-light.md)
4. [Sky](04-gpu-renderer/04-sky.md)
5. [Moving sectors](04-gpu-renderer/05-moving-sectors.md)
6. [Sprites as billboards](04-gpu-renderer/06-sprites-as-billboards.md)
7. [Weapon and HUD in 3D](04-gpu-renderer/07-weapon-and-hud.md)
8. [Stereo camera and scale](04-gpu-renderer/08-stereo-camera-and-scale.md)
9. [Special effects](04-gpu-renderer/09-special-effects.md)
10. [Performance](04-gpu-renderer/10-performance.md)

**05 3D models from sprites**
1. [Sprite extraction](05-3d-models-from-sprites/01-sprite-extraction.md)
2. [Voxels from silhouettes](05-3d-models-from-sprites/02-voxels-from-silhouettes.md)
3. [Meshes and GLB export](05-3d-models-from-sprites/03-meshes-and-glb-export.md)
4. [Depth sprites in the renderer](05-3d-models-from-sprites/04-models-in-the-renderer.md)
5. [Quality and manual overrides](05-3d-models-from-sprites/05-quality-and-overrides.md)

**06 Finishing**
1. [Music](06-finishing/01-music.md)
2. [Controls and comfort](06-finishing/02-controls-and-comfort.md)
3. [Documentation and licenses](06-finishing/03-documentation-and-licenses.md)

## Decisions

These are working assumptions. A decision marked **(open)** still needs to be confirmed by the user.
Until then, the plan assumes the recommendation.

| # | Decision | Choice | Why |
|---|---|---|---|
| B1 | Codebase | **modernize id's `linuxdoom-1.10` ourselves**, rather than using Chocolate Doom as the base | Fits the fork and the goal of learning how it works from the source. The modernization steps are known and manageable. Chocolate Doom (GPL 2) may serve as a **reference** for tricky cases. |
| B2 | Game data | shareware `DOOM1.WAD` for development, Freedoom for anything published; WAD and all derived assets **never in git** | License (see [06-03](06-finishing/03-documentation-and-licenses.md)). |
| B3 | FOV on the glasses | **90° per eye** (classic DOOM), shown in the glasses' 42.2° optics; configurable (`xr_fov_tenths`, `-fov`) | 2026-12-14 the user went back and forth: 90° first (at 42.2° rooms looked small and close, walking felt slow), then 42.2° after head motion ("much more immersive"), and finally 90° again together with depth 1× (B5b). Square pixels (the 1.2 stretch of 03.3 was reverted). 42.2° is orthoscopic (angles, head motion and depth match the real world); at 90° the picture is minified and partly turns along with your head. |
| B4 | Head and player | **Look = aim**: turning your head steers the player via `ticcmd.angleturn`. You turn your body with keys or the mouse. | Feels natural when seated. Going through the ticcmd keeps demos and networking deterministic. Alternative: head decoupled from the player (look only). |
| B5 | Scale | **1 m = 32 map units**, configurable | The player is 56 units tall, so 1.75 m. Validated in epic 03. |
| B5b | Stereo strength | **1× the real IPD** | At the real IPD DOOM's large rooms show little depth, so a multiplier was added. On the glasses (2026-12-14) the user tried 1× to 8×: 1× felt best, 8× made them squint (task 03.3). The setting (`-depth`) was removed on 2026-12-18. |
| B6 | GPU renderer lighting | **authentic via COLORMAP in the shader** (8-bit look with light bands), with an option for smooth lighting | Preserves the atmosphere of the original. |
| B7 | Sprites in 3D | **billboards** first, then **depth sprites**: the original sprite images with a depth per pixel taken from automatically generated voxel models (task 05.4) | Billboards are quick to do. 2026-12-15 the voxel models themselves (05.2, 05.3) were tried in the engine; the user found them ugly ("ziet er niet heel mooi uit"): carving from 8 small silhouettes gives a bulky shape and scrambled colours. Depth sprites keep the pixel art exactly and still show real depth on the glasses, with far fewer triangles. On the glasses that was "not a very good improvement" either, so the user chose **flat sprites** and to move on to epic 06; the code, tools and generated data were removed on 2026-12-18; commit `98069d6` is the last one that has them. |
| B8 | Languages | everything in English: code, comments, commit messages and docs | So others can contribute. See `AGENTS.md`. |
| B9 | Graphics API | **OpenGL ES 3** via SDL3 (as in the reference code) | Proven on this hardware; code is reusable. |

## Biggest risks

| Risk | Consequence | Mitigation |
|---|---|---|
| Hidden 64-bit and undefined-behavior bugs in the 1997 code | crashes, demo desyncs | compile with `-fwrapv -fno-strict-aliasing` and sanitizers; demo regression test ([01-06](01-foundation/06-demo-regression-tests.md)) |
| Nausea (artificial motion, wrong FOV/scale, latency) | unplayable on the glasses | B3 and B5, view bobbing off, decouple 60 Hz from 35 Hz, comfort options ([06-02](06-finishing/02-controls-and-comfort.md)) |
| Floor polygons from the BSP have gaps or overlap | visible cracks in floors | robust clipping with tolerance; if that fails, GL nodes from a node builder ([04-02](04-gpu-renderer/02-floors-and-ceilings.md)) |
| GPU budget (Iris Xe, 3840×1080) | below 60 fps → stuttering image | measure with `STEREO_STATS`; configurable MSAA; batching ([04-10](04-gpu-renderer/10-performance.md)) |
| Quality of automatic voxel models | weird or ugly monsters (it happened: see B7) | allow manual overrides; billboard as fallback per sprite ([05-05](05-3d-models-from-sprites/05-quality-and-overrides.md)) |
| The IMU has only one owner | tests disturb a running session | test with `--no-imu`; see the skill |

## Task file template

```markdown
# <epic>.<nr> — <title>

**Status:** open | in progress | done · **Size:** S (≤ ½ day) | M (1–2 days) | L (3–5 days) | XL (> 1 week) · **Depends on:** <tasks>

## Goal
## Background           (how the original works, with references to file:function)
## Approach             (numbered steps)
## Files
## Acceptance criteria  (checkboxes, testable)
## Risks and notes
```

Update the **Status** when you start or finish a task. If the implementation deviates from the
plan, explain why in the task file.
