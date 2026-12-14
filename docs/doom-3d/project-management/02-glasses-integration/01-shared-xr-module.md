# 02.1 — Shared XR module

**Status:** done · **Size:** M · **Depends on:** 01.4

## Goal
A standalone module `src/xr/` that contains everything about the glasses: IMU reading and sensor fusion,
stereo cameras and output. Both the software renderer (epic 03) and the GPU renderer (epic 04) use it.
It contains no DOOM knowledge.

## Background
- `.claude/skills/xbx-a01-plus/reference/` has working code, tested on these glasses (behaviour, keys and
  measurements in its `README.md`):
  - `imu.c/h`: MCU bootstrap, heartbeat thread, IMU stream (~990 Hz), Mahony fusion, continuous
    gyro bias estimation, recenter. API: `imu_open(axes)`, `imu_get_orientation(q)`,
    `imu_recenter`, `imu_ready`, `imu_close`;
  - `stereo.c/h`: SDL3 window and GLES context, glasses detection, off-axis projection per eye,
    keys for IPD and distance, `STEREO_SCREENSHOT`, `STEREO_STATS`;
  - `mat4.h`, `gl_util.c/h`.
- `stereo.c` is a framework with its own main loop (`stereo_run` with callbacks). DOOM has its own
  loop (`D_DoomLoop`), so that model doesn't fit. What's needed is a **library API** that DOOM calls.
- Protocol details: `.claude/skills/xbx-a01-plus/SKILL.md`.

## Approach
1. Copy `imu.c/h`, `mat4.h` and `gl_util.c/h` from the skill's `reference/` to `src/xr/` and leave
   the logic unchanged.
2. Rewrite `stereo.c` into `src/xr/xr.c` with an API without its own loop, for example:
   ```c
   bool xr_init(const XrConfig *cfg);         // window + GL + optional IMU
   void xr_poll(void);                        // SDL events -> callback to DOOM input
   void xr_begin_frame(XrFrame *f);           // head orientation + per-eye view/proj
   void xr_end_frame(void);                   // swap, stats, screenshot
   void xr_recenter(void);
   void xr_shutdown(void);
   ```
   `XrFrame` contains per eye: viewport, projection matrix, view matrix, eye position in meters, the
   head quaternion and also yaw/pitch/roll in radians. The software renderer needs those angles.
3. SDL events go through one place: `i_video_sdl.c` from 01.4 becomes a thin layer over `xr_*`.
   That way there is only one window and one event loop.
4. `XrConfig`: `ipd_m`, `screen_dist_m`, `fov_deg`, `mode` (flat / sbs / mono-on-glasses), `use_imu`,
   `imu_axes`, `msaa`, `display`. Values come from the command line and `default.cfg` (02.4).
5. The reference code's hotkeys (IPD, distance, recenter, tracking on/off) remain available,
   but on keys DOOM doesn't use (for example F9–F12, or with a Ctrl modifier). Record the choice
   in this file.

## Files
- new: `src/xr/xr.c`, `src/xr/xr.h`, `src/xr/imu.c`, `src/xr/imu.h`, `src/xr/mat4.h`,
  `src/xr/gl_util.c`, `src/xr/gl_util.h`
- `src/platform/i_video_sdl.c` (calls into xr)

## Acceptance criteria
- [x] `src/xr/` contains no `#include` of DOOM headers.
- [x] With `-noimu` DOOM starts normally without the glasses.
- [x] With the glasses connected the log reports "IMU ready" within 1 s, and the heartbeat thread stops
      cleanly on exit (no hanging process).
- [x] A small test program (`tools/xr_test.c`, colored planes only) shows stereo with tracking
      on the glasses. This makes the module testable without DOOM.

## Progress
- Implemented as planned, with two deviations from the API sketch above:
  - No `xr_poll` with a callback: the caller keeps its own SDL event loop and passes every event to
    `xr_handle_event`, which returns true for xr hotkeys. That keeps DOOM's input code in one place.
  - The DOOM frame is drawn by `xr_present_indexed` (`src/xr/present.c`): the 8-bit frame as an
    `R8UI` texture plus a palette texture; letterboxed to 4:3 in FLAT, and in SBS/MONO as a
    world-fixed quad at the screen distance (zero disparity, 90% of the view height). This is the
    start of 02.2.
- Hotkeys: Home recenter, End tracking on/off, PgUp/PgDn IPD ±1 mm, Shift+PgUp/PgDn screen distance
  ±0.25 m, Insert swap eyes, Shift+Insert mono. Chosen because vanilla DOOM binds none of these keys
  (F9–F12 are quickload, quit and gamma in DOOM).
- `-xr` = AUTO (SBS if a 3840x1080 display exists, else a window with a message), `-sbs`, `-mono`,
  `-noimu`, `-ipd <mm>`, `-dist <m>`, `-fov <deg>`, `-display <n>`. Flat is the default.
- `XrFrame` has yaw/pitch/roll extracted from the head quaternion as R = Ry(yaw)·Rx(pitch)·Rz(roll).
- Verified: clean build (also `make debug`), `make test` passes, windowed screenshot unchanged,
  `-sbs -display 0 -noimu` screenshot shows both eyes, `xr_test` screenshot shows crossed disparity
  for the 1 m square, none for 3 m and uncrossed for 8 m.
- 2026-12-14: the user ran `./build/xr_test` and `./build/doom3d -xr` on the glasses: both work.
- The "one process at a time" risk was real: a second instance bootstrapped the MCU again and, on
  exit, switched off the IMU stream of the first. `imu_open` now takes an exclusive `flock` on the
  MCU device; a second instance continues without tracking. The reference copy in the skill still
  lacks this (and the unplug fix from 02.2).

## Risks and notes
- The IMU can only be read by one process at a time. A second instance must simply continue without
  tracking, not crash.
- Once `src/xr/` exists it is authoritative; the skill's `reference/` stays as the tested baseline to
  compare against when something breaks.
