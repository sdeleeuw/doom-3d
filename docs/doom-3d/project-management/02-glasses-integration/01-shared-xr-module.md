# 02.1 — Shared XR module

**Status:** open · **Size:** M · **Depends on:** 01.4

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
- [ ] `src/xr/` contains no `#include` of DOOM headers.
- [ ] With `-noimu` DOOM starts normally without the glasses.
- [ ] With the glasses connected the log reports "IMU ready" within 1 s, and the heartbeat thread stops
      cleanly on exit (no hanging process).
- [ ] A small test program (`tools/xr_test.c`, colored planes only) shows stereo with tracking
      on the glasses. This makes the module testable without DOOM.

## Risks and notes
- The IMU can only be read by one process at a time. A second instance must simply continue without
  tracking, not crash.
- Once `src/xr/` exists it is authoritative; the skill's `reference/` stays as the tested baseline to
  compare against when something breaks.
