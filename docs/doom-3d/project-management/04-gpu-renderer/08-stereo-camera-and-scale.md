# 04.8 — Stereo camera and scale

**Status:** done · **Size:** S · **Depends on:** 02.1, 02.3

## Goal
A camera that converts the player's position and the head orientation into correct per-eye view and
projection matrices, at a world scale that feels natural. Build this first in epic 04: walls and
floors need it to be visible at all.

## Background
- DOOM coordinates: `x` east, `y` north, `z` up, in map units; angles counter-clockwise from +x.
- OpenGL (and `src/xr`): X right, Y up, Z toward the viewer (looking down −Z).
- Decision B5: 1 m = 32 units; the player is 56 units tall and the eyes are at `viewheight`
  41 units (`VIEWHEIGHT` in `p_local.h`), so about 1.28 m — a seated eye height.
- `src/xr` (02.1) already produces per-eye view and projection matrices for a head in an arbitrary
  world (off-axis, `view = translate(−eye) · R_headᵀ`).

## Approach
1. Conversion DOOM → GL: `gl = (x, z, −y) / scale`, with `scale = xr_world_scale` (32). Apply it as a
   model matrix, so the vertex buffers keep map units.
2. Camera = player body + head: position `(mo->x, mo->y, viewz)` interpolated (03.4); body
   rotation = yaw of `mo->angle` (rotation about GL +Y by `angle − 90°`, so DOOM's east-facing 0°
   becomes −Z forward); head = IMU quaternion (02.3). Variant A of B4: the body yaw already contains
   the head yaw, so remove the head yaw from the quaternion to avoid counting it twice.
3. Per eye: `xr_begin_frame` gives eye offsets and projection; combine with the body transform.
4. Near and far planes: 0.05 m and 1000 m, 24-bit depth (GLES3 has no reversed Z without extensions).
   Check for z-fighting on distant walls.
5. Optional `r_aspect_correct` (03.2): scale world z by 1.2.
6. Tuning: test the scale on the glasses with a few values (28, 32, 36 units/m) and record the
   choice. View bob off by default for comfort (06.2).

## Files
- new: `src/gl/camera.c`, `src/gl/camera.h`

## Acceptance criteria
- [x] A test scene (a few coloured map-aligned boxes) appears in the expected direction: north is
      in front at angle 90°.
- [x] Turning the head moves the world in the opposite direction; with tracking off, the view equals
      vanilla's at a 42.2° FOV.
- [x] Doors (128 units wide) and corridors feel plausible on the glasses; scale choice documented.

## Risks and notes
- DOOM's world is not to scale: a player is 32 units wide and doors are often huge. A single scale
  is a compromise; that's why it is a setting.

## Progress
- 2026-12-15: camera in `src/gl/level.c` (not a separate `camera.c`; it is a few lines next to the
  capture). `GL_CaptureView` runs where the software renderer would render (interpolated state,
  task 03.4) and copies the eye point `(mo->x, mo->y, viewz)` and the direction the head looked:
  the player's angle plus the head yaw not yet in it (`I_HeadView`, variant A of B4), together with
  the head yaw at that moment. `GL_DrawWorld` then turns the map so that this direction lies at that
  head yaw in tracking space: model = `Ry(90° − angle + head_yaw) · T(−eye) · S(1/scale)`, map
  `(x, y, z)` → GL `(x, z, −y)` in the vertex shader. Between captures only the head moves, so the
  world stays fixed at the display rate, including pitch and roll (no overscan or shearing needed).
- The world is drawn by the presenter per eye (`XrLayers.world`), before the 2D panel, which is
  head-locked; the panel's key colour lets the world through, also in flat mode.
- Checked in a flat window at the E1M1 start: the walls appear where the software renderer shows
  them, north ahead at angle 90°.
- 2026-12-15, closed: instead of a separate test scene the level itself was the check (the flat
  window matches the software renderer, so north and the axes are right); head motion and scale
  feel right on the glasses.
